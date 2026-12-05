/*=============================================================================
	CTVE_Dialog.cpp: The lines of dialogue a level has, and speaking them.
=============================================================================*/

#include "EnginePrivate.h"
#include <ctype.h>

// Core's UnMisc.cpp.
CORE_API UBOOL ParseTabDelimitedToken( const TCHAR*& Str, TCHAR* Result, INT MaxLen, UBOOL UseEscape );

IMPLEMENT_CLASS(ACTVE_Dialog);

// Traces the dialogue; compiled out, arguments and all. The original's
// `(void)` still evaluated them, and InitDialog's reads Lines(0) when there
// are no lines: VC6 dropped that read as unused, newer compilers don't.
#define debugDialog(...)

// What a sound that could not be loaded counts for, in seconds.
#define DEFAULT_LINE_DURATION 3.5f

/*-----------------------------------------------------------------------------
	ACTVE_Dialog.
-----------------------------------------------------------------------------*/

//
// Obey one line of a conversation in a file of the int directory.
//
void ACTVE_Dialog::execPlayDialogLine( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ACTVE_Dialog::execPlayDialogLine);
	P_GET_STR(Section);
	P_GET_INT(LineNum);
	P_FINISH;

	FString File;
	if( FileName==TEXT("") )
		File = TEXT("DS9_Conversations.int");
	else
		File = FileName;
	FString BaseName( StripExtension(*File) );
	TCHAR   Path[64] = TEXT("..\\int\\");
	appStrcat( Path, *BaseName );
	appStrcat( Path, TEXT(".int") );

	TCHAR Text[32767];
	if( GConfig->GetSection( *Section, Text, ARRAY_COUNT(Text), Path ) )
	{
		TCHAR* Line = Text;
		while( *Line )
		{
			if( --LineNum == 0 )
			{
				DialogLine( Line );
				break;
			}
			Line += appStrlen(Line) + 1;
		}
		if( !*Line )
			eventDialogCompleted();
	}
	else
	{
		debugf( TEXT("ERROR: ACTVE_Dialog::DialogSection() - Failed to find section.") );
		XLevel->DestroyActor( this );
	}
	unguardexecSlow;
}

//
// Obey the commands of a line.
//
void ACTVE_Dialog::DialogLine( const TCHAR* Text )
{
	guard(ACTVE_Dialog::DialogLine);
	if( Text )
	{
		debugDialog( TEXT("DIALOG - %s: '%s'"), this, Text );
		const TCHAR* Str = Text;
		FString Temp;
		if( ParseCommand( &Str, TEXT("CHECKIF") ) )
		{
			FString ClassName;
			FString Item;
			FLOAT   Amount;
			SWORD   Result = INDEX_NONE;
			if( Parse( Str, TEXT("TIMEPASSED="), Amount ) )
				Result = eventTimePassed(Amount)!=0;
			if( Parse( Str, TEXT("TOUCHINGCLASS="), ClassName ) )
				Result = eventTouchingClass(*ClassName)!=0;
			if( Parse( Str, TEXT("HASAMMO="), Amount ) )
			{
				if( Parse( Str, TEXT("ITEM="), Item ) )
				{
					if( eventHasAmmo( Amount, *Item ) )
						Result = 1;
					else
						Result = 0;
				}
			}
			else if( Parse( Str, TEXT("ITEM="), Item ) )
			{
				if( eventHasItem(*Item) )
					Result = 1;
				else
					Result = 0;
			}
			debugDialog( TEXT("DIALOG - %s: check '%s' is %i"), this, Text, Result );
			if( Result==1 )
			{
				if( Parse( Str, TEXT("GOTO="), Temp ) )
					eventSwitchSection( *Temp );
			}
			else if( Result==0 && Parse( Str, TEXT("ELSE="), Temp ) )
				eventSwitchSection( *Temp );
			return;
		}
		if( Parse( Str, TEXT("GOTO="), Temp ) )
			eventSwitchSection( *Temp );
		if( Parse( Str, TEXT("BEAMIN="), Temp ) )
			eventBeamDown( *Temp );
		if( Parse( Str, TEXT("SPEAKER="), Temp ) )
			eventSetSpeaker( *Temp );
		if( ParseCommand( &Str, TEXT("PLAYER") ) )
		{
			eventSetSpeaker( TEXT("PLAYER") );
			eventDisplayText( Str+1 );
		}
		if( ParseCommand( &Str, TEXT("SISKO") ) )
		{
			eventSetSpeaker( TEXT("SISKO") );
			eventDisplayText( Str+1 );
		}
		if( ParseCommand( &Str, TEXT("KIRA") ) )
		{
			eventSetSpeaker( TEXT("KIRA") );
			eventDisplayText( Str+1 );
		}
		if( ParseCommand( &Str, TEXT("WORF") ) )
		{
			eventSetSpeaker( TEXT("WORF") );
			eventDisplayText( Str+1 );
		}
		if( ParseCommand( &Str, TEXT("OBRIEN") ) )
		{
			eventSetSpeaker( TEXT("OBRIEN") );
			eventDisplayText( Str+1 );
		}
		if( ParseCommand( &Str, TEXT("BASHIR") ) )
		{
			eventSetSpeaker( TEXT("BASHIR") );
			eventDisplayText( Str+1 );
		}
		debugDialog( TEXT("DIALOG - %s: speaker is %s"), this, Speaker );
		FLOAT Seconds = 0.f;
		if( Parse( Str, TEXT("PAUSE="), Seconds ) )
			eventPause( Seconds );
		if( Parse( Str, TEXT("WAITAFTERSPEAKING="), Seconds ) )
			eventSetPauseDelay( Seconds );
		FString EventName;
		if( Parse( Str, TEXT("EVENT="), EventName ) )
			eventSendEvent( *EventName );
		if( ParseCommand( &Str, TEXT("PRINT") ) )
			eventDisplayText( Str+1 );
		FString SoundFile;
		if( Parse( Str, TEXT("PLAYNODELAY="), SoundFile ) )
			eventTalkSound( SoundFile, 0 );
		else if( Parse( Str, TEXT("PLAY="), SoundFile ) )
			eventTalkSound( SoundFile, 1 );
	}
	else debugf( TEXT("ERROR: ACTVE_Dialog::DialogLine() - Empty Line.") );
	unguard;
}

/*-----------------------------------------------------------------------------
	Speaking.
-----------------------------------------------------------------------------*/

//
// Find the line that fits, and have it spoken. A hail is opened by the player.
// Returns the thread it starts, or 0.
//
INT FDialogEngine::PlayDialog( AActor* Speaker, FString& Type, FName FilterTag, FName ListenerTag, FName SpeakerTag, FString LineID )
{
	guard(FDialogEngine::PlayDialog);
	if( Lines.Num()==0 )
		return 0;
	if( Type.Len()!=3 )
	{
		debugf( TEXT("ERROR: DIALOG ENGINE - Invalid 'Type' specified ['%s'] when actor '%s' trying to play dialog"), *Type, Speaker ? Speaker->GetName() : TEXT("NULL") );
		return 0;
	}
	if( !appStricmp( *Type, TEXT("HAL") ) && FilterTag==NAME_None )
	{
		if( appStrlen(*ListenerTag)!=3 )
		{
			debugf( TEXT("ERROR: DIALOG ENGINE - No listener specified when actor '%s' trying to play hailing dialog"), Speaker ? Speaker->GetName() : TEXT("NULL") );
			return 0;
		}
		Type = TEXT("HOP");
		Speaker = Level->GetLevelInfo()->Player;
	}
	FString Field;
	if( MakeField( Field, Speaker, Type, ListenerTag, SpeakerTag, LineID )<4 && FilterTag==NAME_None )
	{
		debugf( TEXT("ERROR: DIALOG ENGINE - Actor %s could not play dialog, could not determine enough information to query database. ['%s']"), Speaker ? Speaker->GetName() : TEXT("NULL"), *Field );
		return 0;
	}
	return PlayDialogLine( Speaker, Field, FilterTag, 1, INDEX_NONE );
	unguard;
}

//
// Nothing is being said that the level's actors should know of.
//
void ClearCurrentLine( ULevel* Level )
{
	Level->GetLevelInfo()->Talker           = NULL;
	Level->GetLevelInfo()->Listener         = NULL;
	Level->GetLevelInfo()->CurrentLineType  = NAME_None;
	Level->GetLevelInfo()->CurrentLineIndex = INDEX_NONE;
	Level->GetLevelInfo()->CurrentLineFlags = 0;
}

//
// Forget an actor that is going away.
//
void FDialogEngine::NoteActorDestroyed( AActor* Actor )
{
	guard(FDialogEngine::NoteActorDestroyed);
	INT i;
	for( i=0; i<Playing.Num(); i++ )
	{
		if( Playing(i).Speaker==Actor )
		{
			if( Playing(i).Line==Level->GetLevelInfo()->CurrentLineIndex )
				ClearCurrentLine( Level );
			Playing(i).Speaker = NULL;
			break;
		}
	}
	for( i=0; i<Queued.Num(); i++ )
		if( Queued(i).Speaker==Actor )
			{
				Queued.Remove( i );
				i--;
			}
	unguard;
}

//
// End a line that is being spoken. Its sound goes, unless another line has it too.
//
void FDialogEngine::StopLine( INT PlayIndex )
{
	guardSlow(FDialogEngine::StopLine);
	if( Playing(PlayIndex).Speaker && Playing(PlayIndex).Line==Level->GetLevelInfo()->CurrentLineIndex )
		ClearCurrentLine( Level );
	if( Playing(PlayIndex).Sound )
	{
		for( INT i=0; i<Playing.Num(); i++ )
			if( i!=PlayIndex && Playing(i).Sound==Playing(PlayIndex).Sound )
				return;
		Playing(PlayIndex).Sound->Destroy();
	}
	unguardSlow;
}

//
// See which lines have ended, go on with the ones after them, and start those
// that waited for their speaker.
//
void FDialogEngine::TickDialog( FLOAT DeltaSeconds )
{
	guard(FDialogEngine::TickDialog);
	if( Lines.Num() )
	{
		guard(CheckPlaying);
		for( INT i=0; i<Playing.Num(); i++ )
		{
			FTime Time = appStrncmp(*Lines(Playing(i).Line).Field,TEXT("HUD"),3)==0 ? Level->AnimTime : Level->TimeSeconds;
			if( Playing(i).EndTime < Time )
			{
				StopLine( i );
				if( Lines(Playing(i).Line).Events.Len()>0 )
					ProcessEvent( *Lines(Playing(i).Line).Events );
				if( Playing(i).Speaker )
				{
					INT bStarted = 0;
					Playing(i).Speaker = NULL;
					if( Lines(Playing(i).Line).NextLine!=INDEX_NONE )
						bStarted = StartLine( Playing(i).Speaker, Lines(Playing(i).Line).NextLine, i, 0 );
					else if( Lines(Playing(i).Line).NextField.Len()>0 )
						bStarted = PlayDialogLine( Playing(i).Speaker, Lines(Playing(i).Line).NextField, NAME_None, 1, i );
					else if( Playing(i).ReturnTo!=INDEX_NONE )
					{
						// A hail is closed by whoever opened it.
						INT ReturnTo = Playing(i).ReturnTo;
						Playing(i).ReturnTo = INDEX_NONE;
						const TCHAR* Field = NULL;
						if( Lines(ReturnTo).ReturnLine!=INDEX_NONE )
							Field = *Lines(Lines(ReturnTo).ReturnLine).Field;
						else if( Lines(ReturnTo).ReturnField.Len()>0 )
							Field = *Lines(ReturnTo).ReturnField;
						if( (Field && appStrncmp(Field,TEXT("HCL"),3)) || appStrncmp(*Lines(Playing(i).Line).Field,TEXT("HCL"),3) )
						{
							if( Lines(ReturnTo).ReturnLine!=INDEX_NONE )
								bStarted = StartLine( Playing(i).Speaker, Lines(ReturnTo).ReturnLine, i, 0 );
							else if( Lines(ReturnTo).ReturnField.Len()>0 )
								bStarted = PlayDialogLine( Playing(i).Speaker, Lines(ReturnTo).ReturnField, NAME_None, 1, i );
						}
					}
					if( bStarted && Playing(i).Speaker )
						continue;
				}
				Playing.Remove( i );
				i--;
			}
		}
		unguard;

		guard(CheckQueued);
		for( INT i=0; i<Queued.Num(); i++ )
		{
			INT j;
			for( j=0; j<Playing.Num(); j++ )
				if( Queued(i).Speaker==Playing(j).Speaker )
					break;
			if( j==Playing.Num() )
			{
				StartLine( Queued(i).Speaker, Queued(i).Line, INDEX_NONE, Queued(i).Thread );
				Queued.Remove( i );
				i--;
			}
		}
		unguard;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Finding lines.
-----------------------------------------------------------------------------*/

//
// Make the field to find a line by, of as much as is known of it. Returns its length.
//
INT FDialogEngine::MakeField( FString& Field, AActor* Speaker, const FString& Type, FName ListenerTag, FName SpeakerTag, FString LineID )
{
	guardSlow(FDialogEngine::MakeField);
	if( SpeakerTag==NAME_None && Speaker )
		SpeakerTag = Speaker->Speaker_Tag;
	FString SpeakerName( SpeakerTag==NAME_None ? TEXT("") : *SpeakerTag );
	Field = Type.Caps() + SpeakerName.Caps();
	if( ListenerTag!=NAME_None )
	{
		if( Field.Len()==3 )
			Field += TEXT("???");
		Field += *FString(*ListenerTag).Caps();
	}
	if( LineID.Len()==3 )
	{
		INT Len = Field.Len();
		if( Len==3 )
			Field += TEXT("??????");
		else if( Len==6 )
			Field += TEXT("???");
		Field += *LineID;
	}
	debugDialog( TEXT("DIALOG ENGINE - Field '%s'"), *Field );
	return Field.Len();
	unguardSlow;
}

//
// Of all the lines that match, find the one to speak: those for this actor come
// first, then those with a condition that holds. Returns how many match.
//
INT FDialogEngine::FindBestDialogLine( INT& LineNum, AActor* Speaker, const FString& Field, FName Tag, INT Exclude )
{
	guard(FDialogEngine::FindBestDialogLine);
	TArray<FDialogLine*> Matches;
	LineNum = FindMatchingLines( Field, Matches, Exclude );
	if( Matches.Num()>1 )
	{
		INT BestScore = -9999999;
		INT BestLine  = INDEX_NONE;
		for( INT i=0; i<Matches.Num(); i++ )
		{
			INT Score = 0;
			if( Tag!=NAME_None )
			{
				if( Matches(i)->Tag!=Tag )
					continue;
			}
			else if( Matches(i)->Tag!=NAME_None )
			{
				if( !Speaker || Speaker->Dialogue_Tag!=Matches(i)->Tag )
					continue;
				Score = 100000;
			}
			if( CheckMissionType( Matches(i)->Index, 0 )<0 )
				continue;
			if( Matches(i)->Condition.Len()>0 )
			{
				if( Conditional( Speaker, *Matches(i)->Condition )<=0 )
					continue;
				Score += 1000000;
			}
			Score += (appAtoi(*Matches(i)->Field.Mid(9,3))/-100)*10000;
			if( appStrncmp( *Lines(Matches(i)->Index).Field, TEXT("PAN"), 3 )==0 )
				Score -= appRand() % 15;
			else
				Score -= Matches(i)->TimesPlayed;
			if( Score>=BestScore )
			{
				BestScore = Score;
				BestLine  = Matches(i)->Index;
			}
		}
		debugDialog( TEXT("DIALOG ENGINE - '%s': the first line is '%s'"), *Field, *Matches(0)->Field );
		LineNum = BestLine;
	}
	return Matches.Num();
	unguard;
}

//
// Tells if anything of a thread is being said, or will be.
//
UBOOL FDialogEngine::IsThreadPlaying( INT Thread )
{
	guard(FDialogEngine::IsThreadPlaying);
	INT i;
	for( i=0; i<Playing.Num(); i++ )
		if( Playing(i).Thread==Thread )
			return 1;
	for( i=0; i<Queued.Num(); i++ )
		if( Queued(i).Thread==Thread )
			return 1;
	return 0;
	unguard;
}

//
// Tells if a line of a type is being spoken.
//
UBOOL FDialogEngine::IsTypePlaying( const TCHAR* Type )
{
	guard(FDialogEngine::IsTypePlaying);
	for( INT i=0; i<Playing.Num(); i++ )
		if( appStrncmp( *Lines(Playing(i).Line).Field, Type, 3 )==0 )
			return 1;
	return 0;
	unguard;
}

//
// Tells if a line has not been spoken yet, is one of the first 800 of its kind, and
// is for a certain actor (by a tag that is not just a speaker's) or has a condition.
//
UBOOL FDialogEngine::IsShortLine( INT LineNum )
{
	guardSlow(FDialogEngine::IsShortLine);
	if
	(	LineNum>=0
	&&	Lines(LineNum).TimesPlayed==0
	&&	appAtoi(*Lines(LineNum).Field.Mid(9,3))<800
	&&	((Lines(LineNum).Tag!=NAME_None && appStrlen(*Lines(LineNum).Tag)!=3) || Lines(LineNum).Condition.Len()>0) )
	{
		debugDialog( TEXT("DIALOG ENGINE - Short line '%s' ('%s'): %s"), *Lines(LineNum).Field, *Lines(LineNum).Condition, *Lines(LineNum).Text );
		return 1;
	}
	return 0;
	unguardSlow;
}

//
// Find the best line for a field, and have it spoken. The answer to a hail may
// have to be opened first.
//
INT FDialogEngine::PlayDialogLine( AActor* Speaker, const FString& Field, FName Tag, INT Exclude, INT PlayIndex )
{
	guard(FDialogEngine::PlayDialogLine);
	INT LineNum;
	if( FindBestDialogLine( LineNum, Speaker, Field, Tag, Exclude )==0 )
	{
		debugf( TEXT("ERROR: DIALOG ENGINE - Could not find any matching dialog lines ['%s']"), *Field );
		return 0;
	}
	if( LineNum==INDEX_NONE )
	{
		if( appStrncmp(*Field,TEXT("HAL"),3)==0 && Field.Len()>6 && Field.Mid(6,3)!=TEXT("___") )
		{
			FString HailField = FString(TEXT("HOP")) + Field.Mid(3,6);
			INT Thread = PlayDialogLine( Speaker, HailField, NAME_None, Exclude, INDEX_NONE );
			if( Thread )
				return Thread;
		}
		debugf( TEXT("ERROR: DIALOG ENGINE - Matching lines found ['%s'] but could not match conditionals or specific tag ['%s']"), *Field, *Tag );
		return 0;
	}
	return StartLine( Speaker, LineNum, PlayIndex, 0 );
	unguard;
}

// A declaration that sets the numbering of StartLine's locals (which decides
// the order of two of its register reloads).
class FStartLineCount0;

//
// Speak a line, as the next one of a line that is playing or by itself. An actor
// who is already speaking has to finish a line of the same importance first.
// Returns the thread, or 0.
//
INT FDialogEngine::StartLine( AActor* Speaker, INT LineNum, INT PlayIndex, INT Thread )
{
	guard(FDialogEngine::StartLine);
	checkSlow(LineNum>=0);
	checkSlow(LineNum<Lines.Num());
	checkSlow(PlayIndex<Playing.Num());
	checkSlow(Thread>=0);
	debugDialog( TEXT("DIALOG ENGINE - Line %i: '%s' (%s), said as '%s' when '%s' (%s, %s)"), LineNum, *Lines(LineNum).Field, *Lines(LineNum).Text, *Lines(LineNum).SoundName, *Lines(LineNum).Condition, *Lines(LineNum).NextField, *Lines(LineNum).ReturnField );
	debugDialog( TEXT("DIALOG ENGINE - %s is to speak line %i after %i, thread %i"), Speaker, LineNum, PlayIndex, Thread );
	UBOOL bOnScreen =
		(Lines(LineNum).Camera!=INDEX_NONE && (Cameras(Lines(LineNum).Camera).Flags & CAMF_Viewer))
	||	(Lines(LineNum).Camera!=INDEX_NONE && (Cameras(Lines(LineNum).Camera).Flags & CAMF_Hud));
	if( bOnScreen || !Speaker || Lines(LineNum).Field.Mid(3,3)!=*Speaker->Speaker_Tag )
	{
		debugDialog( TEXT("DIALOG ENGINE - Looking for speaker '%s'"), *Lines(LineNum).Field.Mid(3,3) );
		Speaker = Level->GetLevelInfo()->Player->eventGetSpeakerActor( *Lines(LineNum).Field.Mid(3,3), Lines(LineNum).Tag, bOnScreen );
	}

	// Only one hail at a time.
	debugDialog( TEXT("DIALOG ENGINE - %s: line %i in thread %i"), Speaker, LineNum, Thread );
	if( PlayIndex==INDEX_NONE && **Lines(LineNum).Field=='H' )
	{
		for( INT i=0; i<Playing.Num(); i++ )
		{
			if( **Lines(Playing(i).Line).Field=='H' )
			{
				StopLine( i );
				Playing.Remove( i );
				break;
			}
		}
	}

	// See what the speaker is saying now.
	INT i;
	for( i=0; i<Playing.Num(); i++ )
	{
		if( Playing(i).Speaker==Speaker )
		{
			INT Delta = Lines(Playing(i).Line).Priority - Lines(LineNum).Priority;
			if( Delta<0 )
				return 0;
			if( Delta<=0 && appStrncmp(*Lines(Playing(i).Line).Field,*Lines(LineNum).Field,3)!=0 && appStrncmp(*Lines(Playing(i).Line).Field,TEXT("HUD"),3)!=0 )
			{
				INT QueueIndex = Queued.AddZeroed();
				INT NewThread;
				if( PlayIndex!=INDEX_NONE )
					NewThread = Playing(PlayIndex).Thread;
				else
					NewThread = Thread ? Thread : NextThread++;
				Queued(QueueIndex).Thread  = NewThread;
				Queued(QueueIndex).Speaker = Speaker;
				Queued(QueueIndex).Line    = LineNum;
				debugDialog( TEXT("DIALOG ENGINE - %s has line %i wait, %i in thread %i"), Speaker, LineNum, QueueIndex, NewThread );
				return NewThread;
			}
			StopLine( i );
			Playing.Remove( i );
			break;
		}
	}
	for( i=0; i<Queued.Num(); i++ )
		if( Queued(i).Speaker==Speaker && Lines(Queued(i).Line).Priority>Lines(LineNum).Priority )
			{
				Queued.Remove( i );
				i--;
			}

	INT Line = CheckMissionType( LineNum, 1 );
	if( Line<0 )
	{
		debugf( TEXT("ERROR: DIALOG ENGINE - Could not find a line to play for this specific player character that matches: %s"), *Lines(LineNum).Field );
		return 0;
	}

	debugDialog( TEXT("DIALOG ENGINE - %s: line %i is line %i for this player character"), Speaker, LineNum, Line );

	// Where to keep it.
	debugDialog( TEXT("DIALOG ENGINE - Looking for a thread") );
	INT Index, NewThread;
	if( PlayIndex!=INDEX_NONE )
	{
		Index     = PlayIndex;
		NewThread = Playing(PlayIndex).Thread;
	}
	else
	{
		Index     = Playing.AddZeroed();
		NewThread = Thread ? Thread : NextThread++;
	}

	// Load the sound.
	FLOAT   Duration = DEFAULT_LINE_DURATION;
	FString SoundName;
	if( Lines(Line).Flags & DLF_Generic )
		SoundName = TEXT("GEN_Dialogue.");
	else if( Level->GetLevelInfo()->DialogFile.Len()>0 )
		SoundName = Level->GetLevelInfo()->DialogFile + TEXT(".");
	else
		SoundName = Level->GetLevelInfo()->LevelName.Left(3).Caps() + TEXT("_Dialogue.");
	SoundName += Lines(Line).SoundName;
	DOUBLE LoadTime = appSeconds();
	USound* Sound = LoadObject<USound>( NULL, *SoundName, NULL, LOAD_NoWarn | LOAD_Quiet, NULL );
	LoadTime = appSeconds() - LoadTime;
	if( !Sound )
		debugf( TEXT("ERROR: DIALOG ENGINE - Could not load dialog sound file: %s"), *SoundName );
	else
		Duration = Sound->Duration;
	Duration += Lines(Line).Delay;

	// Remember it.
	Playing(Index).Thread = NewThread;
	FTime Time = appStrncmp(*Lines(Line).Field,TEXT("HUD"),3)==0 ? Level->AnimTime : Level->TimeSeconds;
	Playing(Index).EndTime = Time + Duration + Level->GetLevelInfo()->DeltaTime + LoadTime + 0.25;
	Playing(Index).Line    = Line;
	Playing(Index).Speaker = Speaker;
	Playing(Index).Sound   = Sound;
	if( PlayIndex==INDEX_NONE || Playing(Index).ReturnTo==INDEX_NONE )
		Playing(Index).ReturnTo = (Lines(Line).ReturnLine!=INDEX_NONE || Lines(Line).ReturnField.Len()>0) ? Line : INDEX_NONE;

	debugDialog( TEXT("DIALOG ENGINE - Line %i: takes %f seconds, loaded in %f, ends at %f"), Line, Duration, LoadTime, Playing(Index).EndTime );

	// Play it.
	FLOAT Volume = 0.65f;
	if
	(	appStrncmp(*Lines(Line).Field,TEXT("DIE"),3)==0
	||	appStrncmp(*Lines(Line).Field,TEXT("PAN"),3)==0
	||	appStrncmp(*Lines(Line).Field,TEXT("FSE"),3)==0
	||	appStrncmp(*Lines(Line).Field,TEXT("BAT"),3)==0 )
		Volume = 1.4f;
	else if( appStrncmp(*Lines(Line).Field,TEXT("EXG"),3)==0 )
		Volume = 0.3f;
	if( Sound )
		Speaker->eventPlaySpeech( Sound, Volume, appStrncmp(*Lines(Line).Field,TEXT("HUD"),3)==0, bOnScreen && !(Lines(Line).Camera!=INDEX_NONE && (Cameras(Lines(Line).Camera).Flags & CAMF_Hud)) );

	APawn* Pawn     = Cast<APawn>( Speaker );
	APawn* Listener = NULL;
	if( Pawn )
	{
		// Find whom it is said to: the pawn with the tag, or whoever is near. A hail
		// or a line on the hud comes from elsewhere.
		if( **Lines(Line).Field!='H' )
		{
			UBOOL bLetterBox = Level->GetLevelInfo()->Player->myHUD->eventIsLetterBoxOn();
			FName ListenerTag( *Lines(Line).Field.Mid(6,3) );
			FLOAT BestDist = 800.f;
			for( APawn* P=Level->GetLevelInfo()->PawnList; P; P=P->nextPawn )
			{
				if( P!=Pawn && !P->bHidden )
				{
					FLOAT Dist = (P->Location - Pawn->Location).Size();
					if( P->bIsPlayer )
						Dist *= 0.2;
					if( (!bLetterBox && Dist<BestDist) || P->Speaker_Tag==ListenerTag )
					{
						if( !Listener || Listener->Speaker_Tag!=ListenerTag || (Dist<=BestDist && P->Speaker_Tag==ListenerTag) )
						{
							if( P->Speaker_Tag==ListenerTag )
								Dist *= 0.01;
							BestDist = Dist;
							Listener = P;
							debugDialog( TEXT("DIALOG ENGINE - %s may listen to %s, %f away"), P, Pawn, Dist );
						}
					}
				}
			}
		}

		// Show the text, unless something more important is shown, or is nearer.
		if( Lines(Line).Text.Left(1)!=TEXT("[") )
		{
			if
			(	Level->GetLevelInfo()->CurrentLineIndex==INDEX_NONE
			||	!Level->GetLevelInfo()->Talker
			||	Lines(Line).Priority<Lines(Level->GetLevelInfo()->CurrentLineIndex).Priority
			||	(	Lines(Line).Priority==Lines(Level->GetLevelInfo()->CurrentLineIndex).Priority
				&&	(Level->GetLevelInfo()->Player->Camera->Location - Pawn->Location).Size()
				<	(Level->GetLevelInfo()->Player->Camera->Location - Level->GetLevelInfo()->Talker->Location).Size() ) )
			{
				debugDialog( TEXT("DIALOG ENGINE - %s talks to %s: line %i, %f seconds"), Pawn, Listener, Line, Duration );
				Level->GetLevelInfo()->Talker           = Pawn;
				Level->GetLevelInfo()->Listener         = Listener;
				Level->GetLevelInfo()->CurrentLineType  = FName(*Lines(Line).Field.Left(3));
				Level->GetLevelInfo()->CurrentLineIndex = Line;
				Level->GetLevelInfo()->CurrentLineFlags = Lines(Line).Camera!=INDEX_NONE ? Cameras(Lines(Line).Camera).Flags : 0;
				Level->GetLevelInfo()->Player->myHUD->eventHudText( Lines(Line).Text, Duration, FName(*Lines(Line).Field.Mid(3,3)), Speaker );
			}
		}

		// What the two look like.
		if( Pawn )
		{
			if( Lines(Line).SpeakerFace!=NAME_None )
			{
				Pawn->FacialExpression = IsValidName( TEXT("Faces"), 0, *Lines(Line).SpeakerFace, Faces ) - 1;
				Pawn->FacialTimer      = Playing(Index).EndTime + 0.5f;
			}
			if( Lines(Line).SpeakerAnim!=NAME_None && Pawn->GetStateName()==FName(TEXT("Frozen")) )
				Pawn->eventPlayDialogAnim( Lines(Line).SpeakerAnim, 1.f, 0.3f );
		}
		if( Listener )
		{
			if( Lines(Line).ListenerFace!=NAME_None )
			{
				Listener->FacialExpression = IsValidName( TEXT("Faces"), 0, *Lines(Line).ListenerFace, Faces ) - 1;
				Listener->FacialTimer      = Playing(Index).EndTime + 0.5f;
			}
			if( Lines(Line).ListenerAnim!=NAME_None && Listener->GetStateName()==FName(TEXT("Frozen")) )
				Listener->eventPlayDialogAnim( Lines(Line).ListenerAnim, 1.f, 0.3f );
		}
	}
	debugDialog
	(
		TEXT("DIALOG ENGINE - Talker %s, listener %s, type %s, line %i"),
		Level->GetLevelInfo()->Talker   ? Level->GetLevelInfo()->Talker->GetName()   : TEXT("NULL"),
		Level->GetLevelInfo()->Listener ? Level->GetLevelInfo()->Listener->GetName() : TEXT("NULL"),
		*Level->GetLevelInfo()->CurrentLineType,
		Level->GetLevelInfo()->CurrentLineIndex
	);
	Lines(Line).TimesPlayed++;
	debugDialog( TEXT("DIALOG ENGINE - Time %f"), appStrncmp(*Lines(Line).Field,TEXT("HUD"),3)==0 ? Level->AnimTime : Level->TimeSeconds );
	return NewThread;
	unguard;
}

//
// A line may only be for some of the player's characters (the first letter of the
// mission). Returns the line that is for the one being played, or -1.
//
INT FDialogEngine::CheckMissionType( INT LineNum, UBOOL bSwitch )
{
	guard(FDialogEngine::CheckMissionType);
	if( Level->GetLevelInfo()->Player && Lines(LineNum).Field.Left(3)!=TEXT("CIN") )
	{
		TCHAR Mission = appToUpper( (*Lines(LineNum).Field)[12] );
		if( Mission!='G' )
		{
			TCHAR Player = appToUpper( **Level->GetLevelInfo()->Player->Speaker_Tag );
			if( Mission!=Player )
			{
				FString Field( Lines(LineNum).Field );
				TArray<FDialogLine*> Matches;
				debugDialog( TEXT("DIALOG ENGINE - Looking for a line like '%s' for this player character"), *Field );
				switch( Player )
				{
					case 'S':
						if( Mission!='M' )
						{
							if( !bSwitch )
								return INDEX_NONE;
							((TCHAR*)*Field)[12] = 'S';
							LineNum = FindMatchingLines( Field, Matches, 0 );
							if( LineNum<0 )
							{
								((TCHAR*)*Field)[12] = 'M';
								LineNum = FindMatchingLines( Field, Matches, 0 );
							}
						}
						break;
					case 'W':
						if( Mission!='M' )
						{
							if( !bSwitch )
								return INDEX_NONE;
							((TCHAR*)*Field)[12] = 'W';
							LineNum = FindMatchingLines( Field, Matches, 0 );
							if( LineNum<0 )
							{
								((TCHAR*)*Field)[12] = 'M';
								LineNum = FindMatchingLines( Field, Matches, 0 );
							}
						}
						break;
					case 'K':
						if( Mission!='K' )
						{
							if( !bSwitch )
								return INDEX_NONE;
							((TCHAR*)*Field)[12] = 'K';
							LineNum = FindMatchingLines( Field, Matches, 0 );
						}
						break;
					default:
						debugf( TEXT("ERROR: DIALOG ENGINE - Invalid speaker_tag '%s' defined for player character '%s'"), *Level->GetLevelInfo()->Player->Speaker_Tag, Level->GetLevelInfo()->Player->GetName() );
						break;
				}
			}
		}
	}
	return LineNum;
	unguard;
}

/*-----------------------------------------------------------------------------
	Cameras.
-----------------------------------------------------------------------------*/

//
// Where the line being spoken wants the camera. Returns what kind of view it is.
//
UBOOL FDialogEngine::GetCameraData( FVector& Location, FRotator& Rotation, FLOAT& FOV, FLOAT& Dist )
{
	guard(FDialogEngine::GetCameraData);
	FVector Focus = Location;
	for( INT i=0; i<Playing.Num(); i++ )
	{
		if( Lines(Playing(i).Line).Camera!=INDEX_NONE && Playing(i).Speaker )
		{
			FCameraDirection& Camera = Cameras(Lines(Playing(i).Line).Camera);
			FOV = Camera.FOV;
			if( Camera.Flags & CAMF_Distance )
			{
				Dist = Camera.Location.X;
				return 0;
			}
			if( Camera.Flags & (CAMF_Absolute | CAMF_Relative) )
			{
				Location = Camera.Location;
				Rotation = FRotator( Camera.Degrees.X*(65536.f/360.f), Camera.Degrees.Y*(65536.f/360.f), Camera.Degrees.Z*(65536.f/360.f) );
				if( Camera.Flags & CAMF_Relative )
				{
					Location  = Playing(i).Speaker->Location + Location.TransformVectorBy( GMath.UnitCoords * Playing(i).Speaker->Rotation );
					Rotation += Playing(i).Speaker->Rotation;
				}
			}
			if( Camera.Flags & CAMF_Moving )
			{
				FLOAT Duration = Playing(i).Sound ? Playing(i).Sound->Duration : DEFAULT_LINE_DURATION;
				FTime Time     = appStrncmp(*Lines(Playing(i).Line).Field,TEXT("HUD"),3)==0 ? Level->AnimTime : Level->TimeSeconds;
				FLOAT Seconds  = Time - (Playing(i).EndTime - (Duration + 0.25f));
				FVector Dir = Location - Focus;
				if( Dir.IsNearlyZero() )
					Dir = -(GMath.UnitCoords / Rotation).XAxis;
				if( Camera.DollyRate!=0.f )
				{
					FLOAT  Size    = Dir.Size();
					DOUBLE NewSize = Max( 0.f, Size - Seconds*Camera.DollyRate );
					Dir = Dir/Size * NewSize;
				}
				if( !Camera.TumbleRate.IsNearlyZero() )
				{
					Rotation.Roll += (INT)(Seconds*Camera.TumbleRate.Z*(65536.f/360.f));
					Dir = Dir.TransformVectorBy( GMath.UnitCoords * FRotator( Seconds*Camera.TumbleRate.X*(65536.f/360.f), Seconds*Camera.TumbleRate.Y*(65536.f/360.f), 0 ) );
				}
				if( Camera.ZoomRate!=0.f )
					FOV = Clamp( Seconds*Camera.ZoomRate + FOV, 0.f, 180.f );
				Location = Focus + Dir;
				FRotator View = (-Dir).Rotation();
				Rotation.Pitch = View.Pitch;
				Rotation.Yaw   = View.Yaw;
			}
			return Camera.Flags & (CAMF_Absolute | CAMF_Relative | CAMF_Moving);
		}
	}
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Matching.
-----------------------------------------------------------------------------*/

//
// How far a field matches a line's. In the first ? stands for anything, as _ does
// in the second.
//
INT MatchField( const TCHAR* Field, const TCHAR* LineField, INT Len )
{
	INT i;
	for( i=0 ; i<Len; i++ )
		if( Field[i]!='?' && LineField[i]!='_' && Field[i]!=LineField[i] )
			break;
	return i;
}

//
// Find all lines that match a field. Returns the last of them, or -1.
//
INT FDialogEngine::FindMatchingLines( const FString& Field, TArray<FDialogLine*>& Matches, _WORD Exclude )
{
	guard(FDialogEngine::FindMatchingLines);
	INT i      = 0;
	INT Result = INDEX_NONE;
	INT Len    = Field.Len();
	INT Known  = Field.InStr( TEXT("?") );
	if( Known>=0 )
	{
		if( Known>=6 )
			Known = 6;
	}
	else
	{
		if( Len>=6 )
			Known = 6;
		else
			Known = Len;
	}

	// The lines are sorted: find the first that starts alike.
	if( Known>0 && Lines.Num()>1 )
	{
		INT First = 0;
		INT Low   = 0;
		INT High  = Lines.Num()-1;
		while( Low<=High )
		{
			INT Mid   = Low + (High-Low)/2;
			INT Order = appStrncmp( *Field, *Lines(Mid).Field, Known );
			if( Order==0 )
			{
				First = Mid;
				High  = Mid-1;
			}
			else if( Order<0 )
				High = Mid-1;
			else
				Low = Mid+1;
		}
		i = First;
	}
	for( ; i<Lines.Num(); i++ )
	{
		INT Matching = MatchField( *Field, *Lines(i).Field, Len );
		if( Matching==Len )
		{
			if( !(Lines(i).Flags & Exclude) )
			{
				Matches.AddItem( &Lines(i) );
				Result = i;
			}
		}
		else if( Matching<Known )
			break;
	}
	return Result;
	unguard;
}

//
// Read a list of names. A number gives the number of the names after it.
//
void FDialogEngine::FillOutValidNames( const TCHAR* ListName, TArray<FDialogName>& Names, const TCHAR* Str, INT Len )
{
	guard(FDialogEngine::FillOutValidNames);
	INT   Value  = 1;
	UBOOL bGiven = 0;
	TCHAR Token[256];
	while( ParseToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
	{
		if( appAtoi(Token)>0 )
		{
			Value  = appAtoi(Token);
			bGiven = 1;
		}
		else if( Len && appStrlen(Token)!=Len )
			debugf( TEXT("ERROR: DIALOG ENGINE - Invalid field name ['%s'] specified in '%s' list"), Token, ListName );
		else
		{
			INT i = Names.AddZeroed();
			Names(i).Index = bGiven ? Value : Value++;
			Names(i).Name  = FString( appStrupr(Token) );
			debugDialog( TEXT("DIALOG ENGINE - Name %i: %s"), Names(i).Index, *Names(i).Name );
		}
	}
	unguard;
}

//
// The number of a name in a list, or 0.
//
INT FDialogEngine::IsValidName( const TCHAR* ListName, INT FileLine, const TCHAR* Name, TArray<FDialogName>& Names )
{
	guard(FDialogEngine::IsValidName);
	for( INT i=0; i<Names.Num(); i++ )
		if( appStricmp( Name, *Names(i).Name )==0 )
			return Names(i).Index;
	debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : Unrecognized '%s' specifier ['%s']"), FileLine, ListName, Name );
	return 0;
	unguard;
}

//
// If only one line can match a field, look it up beforehand. Tells if any can.
//
UBOOL FDialogEngine::PreDetermineFollowingLine( const FString& Field, SWORD& LineNum, _WORD Exclude )
{
	guard(FDialogEngine::PreDetermineFollowingLine);
	TArray<FDialogLine*> Matches;
	INT Match = FindMatchingLines( Field, Matches, Exclude );
	if( Matches.Num()==1 )
		LineNum = Match;
	return Matches.Num()!=0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Files.
-----------------------------------------------------------------------------*/

//
// Make the lines that were read ready for use.
//
void FDialogEngine::InitDialog( ULevel* InLevel )
{
	guard(FDialogEngine::InitDialog);
	Level      = InLevel;
	NextThread = 1;
	if( bInitialized )
	{
		debugf( TEXT("Dialog Engine - Reinitialized") );
		return;
	}
	bInitialized = 1;
	debugf( TEXT("Dialog Engine - Initialized") );

	// Lines of one type with running numbers are spoken one after another.
	INT i;
	for( i=0; i<Lines.Num()-1; i++ )
	{
		if( appStrncmp(*Lines(i).Field,*Lines(i+1).Field,3)==0 && appAtoi(*Lines(i).Field.Mid(9,3))+1==appAtoi(*Lines(i+1).Field.Mid(9,3)) )
		{
			Lines(i).NextLine   = i+1;
			Lines(i+1).Flags   |= DLF_Continued;
		}
	}

	// Sort by field, and go through once more to find duplicates.
	UBOOL bReport = 0;
	while( 1 )
	{
		UBOOL bSwapped = 0;
		for( i=0; i<Lines.Num()-1; i++ )
		{
			FDialogLine& A = Lines(Lines(i).Index);
			FDialogLine& B = Lines(Lines(i+1).Index);
			INT Order = appStrncmp( *A.Field, *B.Field, 15 );
			if( Order>=0 )
			{
				if( Order==0 )
				{
					if( bReport )
						debugf( TEXT("ERROR: DIALOG ENGINE - Line %d ID is a duplicate of line %d ID (%s)"), A.FileLine, B.FileLine, *A.Field );
				}
				else
				{
					Exchange( Lines(i).Index, Lines(i+1).Index );
					bSwapped = 1;
				}
			}
		}
		if( !bSwapped )
		{
			if( bReport )
				break;
			bReport = 1;
		}
	}

	// Put the lines in that order.
	INT Num = Lines.Num();
	debugDialog( TEXT("DIALOG ENGINE - %s: %i lines, next thread %i, reported %i"), Level, Num, NextThread, bReport );
	Lines.InsertZeroed( 0, Num );
	for( i=0; i<Num; i++ )
		Lines(i) = Lines(Lines(Num+i).Index+Num);
	for( i=0; i<Num; i++ )
		Lines(Lines(Num+i).Index).Index = i;
	Lines.Remove( Num, Num );

	// Find the lines that come after others.
	for( i=0; i<Lines.Num(); i++ )
	{
		FDialogLine& Line = Lines(i);
		if( Line.ReturnField.Len()>0 && !PreDetermineFollowingLine( Line.ReturnField, Line.ReturnLine, 0 ) )
			debugf( TEXT("WARN: DIALOG ENGINE - Line %d: Could not find a match for 'ReturnLine' ['%s']"), Line.FileLine, *Line.ReturnField );
		if( Line.NextLine!=INDEX_NONE )
			Line.NextLine = Lines(Line.NextLine).Index;
		else if( Line.NextField.Len()>0 )
		{
			if( !PreDetermineFollowingLine( Line.NextField, Line.NextLine, 0 ) )
				debugf( TEXT("WARN: DIALOG ENGINE - Line %d: Could not find a match for 'NextLine' ['%s']"), Line.FileLine, *Line.NextField );
		}
		else if( appStrncmp(*Line.Field,TEXT("HOP"),3)==0 )
		{
			if( Line.Field.Mid(6,3)==TEXT("___") )
				debugf( TEXT("WARN: DIALOG ENGINE - Line %d: No listener specified in 'Hail Opening Line' (HOP)"), Line.FileLine );
			else
			{
				Line.NextField = FString(TEXT("HBO")) + Line.Field.Mid(6,3) + Line.Field.Mid(3,3);
				if( !PreDetermineFollowingLine( Line.NextField, Line.NextLine, 0 ) )
				{
					debugf( TEXT("WARN: DIALOG ENGINE - Line %d: Could not find a matching HBO (Hail Body Line) ['%s'] for HOP (Hail Opening Line) ['%s']"), Line.FileLine, *Line.NextField, *Line.Field );
					Line.NextField.Empty();
				}
				if( Line.ReturnField.Len()==0 )
				{
					Line.ReturnField = FString(TEXT("HCL")) + Line.Field.Mid(3,3) + Line.Field.Mid(6,3);
					if( !PreDetermineFollowingLine( Line.ReturnField, Line.ReturnLine, 0 ) )
						Line.ReturnField.Empty();
				}
			}
		}
		else if( appStrncmp(*Line.Field,TEXT("HBO"),3)==0 )
		{
			if( Line.Field.Mid(6,3)!=TEXT("___") )
			{
				Line.NextField = FString(TEXT("HCL")) + Line.Field.Mid(6,3) + Line.Field.Mid(3,3);
				if( !PreDetermineFollowingLine( Line.NextField, Line.NextLine, 0 ) )
					Line.NextField.Empty();
			}
		}
		debugDialog( TEXT("DIALOG ENGINE - Line %i ('%s'): next is %i, returns with %i"), Line.FileLine, *Line.Field, Line.NextLine, Line.ReturnLine );
		if( Line.NextLine!=INDEX_NONE )
			Line.NextField.Empty();
		if( Line.ReturnLine!=INDEX_NONE )
			Line.ReturnField.Empty();
		if( Line.Condition.Len()>0 && Conditional( NULL, *Line.Condition )<0 )
		{
			debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : Conditional '%s' is not valid"), Line.FileLine, *Line.Condition );
			Line.Condition.Empty();
		}
	}
	Lines.Shrink();
	for( i=0; i<Lines.Num(); i++ )
		Lines(i).Index = i;
	debugDialog( TEXT("DIALOG ENGINE - First line '%s', said as '%s' when '%s': %s"), *Lines(0).Field, *Lines(0).SoundName, *Lines(0).Condition, *Lines(0).Text );

	// Open the sound packages, by loading a sound of each.
	FString SoundName;
	UBOOL   bGeneric = 0;
	UBOOL   bLevel   = 0;
	for( i=0; i<Lines.Num(); i++ )
	{
		UBOOL bLoad = 0;
		if( Lines(i).Flags & DLF_Generic )
		{
			if( !bGeneric )
			{
				SoundName = TEXT("GEN_Dialogue.");
				bGeneric  = 1;
				bLoad     = 1;
			}
		}
		else if( !bLevel )
		{
			if( Level->GetLevelInfo()->DialogFile.Len()>0 )
				SoundName = Level->GetLevelInfo()->DialogFile + TEXT(".");
			else
				SoundName = Level->GetLevelInfo()->LevelName.Left(3).Caps() + TEXT("_Dialogue.");
			bLevel = 1;
			bLoad  = 1;
		}
		if( bLoad )
		{
			SoundName += Lines(i).SoundName;
			debugf( TEXT("DIALOGUE ENGINE: Fingering '%s'"), *SoundName );
			UObject* Sound = UObject::StaticLoadObject( USound::StaticClass(), NULL, *SoundName, NULL, LOAD_NoWarn | LOAD_Quiet, NULL );
			if( Sound )
				delete Sound;
		}
		if( bLevel && bGeneric )
			break;
	}
	unguard;
}

//
// A line's field as it is written in a file, put in the order it is kept in.
//
FString ParseFieldName( FString Str );
// A string's text for a message; cheap enough to be expanded wherever it is used.
inline const TCHAR* DialogText( FString& S ) { return S ? &S.GetCharArray()(0) : TEXT(""); }
//
// Read a dialogue file. Each of its lines has the parts of a line of dialogue,
// with tabs between them.
//
void FDialogEngine::ParseDialogFile( FString File )
{
	guard(FDialogEngine::ParseDialogFile);
	UTextBuffer* Buffer = ImportObject<UTextBuffer>( UObject::GetTransientPackage(), NAME_None, 0, *(FString(TEXT("..\\int\\"))+File) );
	if( !Buffer )
	{
		debugf( TEXT("ERROR: DIALOG ENGINE - Could not load text dialog file '%s'"), *File );
		return;
	}
	debugf( TEXT("*** DIALOG ENGINE - Processing %s"), *File );
	_WORD Flags = File.Left(3)==TEXT("GEN") ? DLF_Generic : 0;

	debugDialog( TEXT("DIALOG ENGINE - Reading '%s'"), *File );
	FString Mission, Type, Number, Speaker, Listener;
	const TCHAR* Data = *Buffer->Text;
	INT   FileLine = 0;
	TCHAR LineText[1024];
	TCHAR Token[512];
	while( ParseLine( &Data, LineText, ARRAY_COUNT(LineText) ) )
	{
		FileLine++;
		const TCHAR* Str = LineText;
		if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
		{
			if( appStrcmp(TEXT("Missions"),Token)==0 )
				FillOutValidNames( Token, Missions, Str, 3 );
			else if( appStrcmp(TEXT("Types"),Token)==0 )
				FillOutValidNames( Token, Types, Str, 3 );
			else if( appStrcmp(TEXT("Speakers"),Token)==0 )
				FillOutValidNames( Token, Speakers, Str, 3 );
			else if( appStrcmp(TEXT("Faces"),Token)==0 )
				FillOutValidNames( Token, Faces, Str, 0 );
			else if( appStrlen(Token)==3 )
			{
				INT LineNum = Lines.AddZeroed();
				FDialogLine& Line = Lines(LineNum);

				// The recording.
				Line.SoundName = FString(Token);
				if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && appStrlen(Token)==3 )
				{
					Line.SoundName += Token;

					// What the field is made of.
					if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && IsValidName( TEXT("Mission"), FileLine, Token, Missions ) )
					{
						Mission = FString(Token);
						if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && (Line.Priority = IsValidName( TEXT("Type"), FileLine, Token, Types ))!=0 )
						{
							Type = FString(Token);
							if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && IsValidName( TEXT("Speaker"), FileLine, Token, Speakers ) )
							{
								Speaker = FString(Token);
								if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
								{
									if( appStrlen(Token) && !IsValidName( TEXT("Listener"), 3, Token, Speakers ) )
										goto NotALine;
									Listener = FString(appStrupr(Token));
								}
								else Listener = TEXT("___");
								if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && isdigit(Token[0]) && isdigit(Token[1]) && isdigit(Token[2]) && !Token[3] )
								{
									Number = FString(Token);

									// What is said, and what comes after it.
									if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && appStrlen(Token) )
									{
										Line.Text = FString(Token);
										ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 );
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.Delay = appAtof(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.NextField = ParseFieldName( FString(appStrupr(Token)) );
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.ReturnField = ParseFieldName( FString(appStrupr(Token)) );

										// When, and what else happens. Parentheses comment a part out.
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && Token[0]!='(' )
											Line.Tag = FName(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && Token[0]!='(' )
											Line.Events = FString(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) && Token[0]!='(' )
											Line.Condition = FString(Token);
										Line.Camera = INDEX_NONE;
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
										{
											if( appStrncmp(Token,TEXT("CAM("),4)==0 )
											{
												Line.Camera = AddCameraDirection( Token );
												if( Line.Camera==INDEX_NONE )
													debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : Camera direction '%s' is not valid"), FileLine, Token );
											}
											else Line.CameraTag = FName(Token);
										}
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.SpeakerAnim = FName(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.ListenerAnim = FName(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.SpeakerFace = FName(Token);
										if( ParseTabDelimitedToken( Str, Token, ARRAY_COUNT(Token), 0 ) )
											Line.ListenerFace = FName(Token);

										Line.Index      = Lines.Num()-1;
										Line.FileLine   = FileLine;
										Line.Flags      = Flags;
										Line.ReturnLine = INDEX_NONE;
										Line.NextLine   = INDEX_NONE;
										Line.Field      = Type.Caps() + Speaker.Caps() + Listener.Caps() + Number.Caps() + Mission.Caps();
										debugDialog( TEXT("DIALOG ENGINE - %s %s %s %s %s %s %s"), *Line.SoundName, *Line.Field, *Line.Text, *Line.NextField, *Line.ReturnField, *Line.Events, *Line.Condition );
										continue;
									}
									else debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : 'Text' string is zero length."), FileLine );
								}
								else debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : Unrecognized 'ID' specifier ['%s']"), FileLine, Token );
							}
						}
					}
				}
				else debugf( TEXT("ERROR: DIALOG ENGINE - Line %d : Recording ID is invalid ['%s:%s']"), FileLine, DialogText( Line.SoundName ), Token );

			NotALine:
				Lines.Remove( LineNum );
			}
		}
	}
	unguard;
}

FString ParseFieldName( FString Str )
{
	return Str.Mid(3,6) + TEXT("???") + Str.Mid(9,3) + Str.Left(3);
}

inline UBOOL FCameraDirection::operator==( const FCameraDirection& Other ) const
{
	return appMemcmp( this, &Other, sizeof(FCameraDirection) )==0;
}

//
// Find a camera direction, or add it. Returns its number, or -1 if it isn't one.
//
INT FDialogEngine::AddCameraDirection( const TCHAR* Text )
{
	guardSlow(FDialogEngine::AddCameraDirection);
	INT Index = INDEX_NONE;
	FCameraDirection Direction = FCameraDirection(Text);
	if( Direction.Flags && !Cameras.FindItem( Direction, Index ) )
	{
		Index = Cameras.AddZeroed();
		Cameras(Index) = Direction;
	}
	return Index;
	unguardSlow;
}

//
// Read a number and what separates it from the next.
//
INT ParseNumber( const TCHAR*& Str )
{
	TCHAR  Buffer[32];
	TCHAR* Dest = Buffer;
	while( *Str=='-' || (*Str>='0' && *Str<='9') )
		*Dest++ = *Str++;
	Str++;
	*Dest = 0;
	return appAtoi( Buffer );
}

//
// Read a camera direction: letters with a colon, and the numbers they take.
//
FCameraDirection::FCameraDirection( const TCHAR* Text )
{
	Flags      = 0;
	FOV        = 90.f;
	TumbleRate = FVector(0.f,0.f,0.f);
	DollyRate  = 0.f;
	ZoomRate   = 0.f;
	while( 1 )
	{
		Text = appStrchr( Text, ':' );
		if( !Text )
			break;
		Text++;
		switch( Text[-2] )
		{
			case 'A':
				Flags |= CAMF_Absolute;
				Location.X = ParseNumber( Text );
				Location.Y = ParseNumber( Text );
				Location.Z = ParseNumber( Text );
				Degrees.X  = ParseNumber( Text );
				Degrees.Y  = ParseNumber( Text );
				Degrees.Z  = ParseNumber( Text );
				break;
			case 'R':
				Flags |= CAMF_Relative;
				Location.X = ParseNumber( Text );
				Location.Y = ParseNumber( Text );
				Location.Z = ParseNumber( Text );
				Degrees.X  = ParseNumber( Text );
				Degrees.Y  = ParseNumber( Text );
				Degrees.Z  = ParseNumber( Text );
				break;
			case 'F':
				FOV = ParseNumber( Text );
				break;
			case 'C':
				Flags |= CAMF_Distance;
				Location.X = ParseNumber( Text );
				break;
			case 'Z':
				ZoomRate = ParseNumber( Text );
				break;
			case 'D':
				Flags |= CAMF_Moving;
				DollyRate = ParseNumber( Text );
				break;
			case 'T':
				Flags |= CAMF_Moving;
				TumbleRate.X = ParseNumber( Text );
				TumbleRate.Y = ParseNumber( Text );
				TumbleRate.Z = ParseNumber( Text );
				break;
			case 'V':
				if( ParseNumber( Text ) )
					Flags |= CAMF_Viewer;
				break;
			case 'H':
				if( ParseNumber( Text ) )
					Flags |= CAMF_Hud;
				break;
		}
		debugDialog( TEXT("DIALOG ENGINE - Camera '%s': flags %i, at %f %f %f, facing %f %f %f"), Text, Flags, Location.X, Location.Y, Location.Z, Degrees.X, Degrees.Y, Degrees.Z );
	}
	debugDialog( TEXT("DIALOG ENGINE - Camera: flags %i, at %f %f %f, facing %f %f %f, FOV %f, zoom %f, dolly %f, tumble %f %f %f"), Flags, Location.X, Location.Y, Location.Z, Degrees.X, Degrees.Y, Degrees.Z, FOV, ZoomRate, DollyRate, TumbleRate.X, TumbleRate.Y, TumbleRate.Z );
}

/*-----------------------------------------------------------------------------
	Events and conditions.
-----------------------------------------------------------------------------*/

//
// The level's actor that knows the answers.
//
ACTVE_DialogInput* GetDialogInput( ULevel* Level )
{
	if( Level && Level->GetLevelInfo() )
		return Level->GetLevelInfo()->DialogInput;
	else
		return NULL;
}

//
// Have the events of a line happen. Those with a minus are special.
//
void FDialogEngine::ProcessEvent( const TCHAR* Events )
{
	guard(FDialogEngine::ProcessEvent);
	const TCHAR* Str = Events;
	if( !GetDialogInput(Level) )
	{
		debugf( TEXT("FDialogEngine::EventConditional() failed to find Dialog Input Engine.") );
		return;
	}
	TCHAR Token[256];
	while( ParseToken( Str, Token, ARRAY_COUNT(Token), 1 ) )
	{
		if( Token[0]=='-' )
		{
			TCHAR Special[256];
			const TCHAR* TokenStr = Token;
			Token[0] = ' ';
			ParseToken( TokenStr, Special, ARRAY_COUNT(Special), 1 );
			GetDialogInput(Level)->eventDoSpecialEvent( Special );
		}
		else GetDialogInput(Level)->eventDoEvent( Token );
	}
	unguard;
}

//
// Tells if a condition holds: 1 if so, 0 if not, -1 if it makes no sense.
//
INT FDialogEngine::Conditional( AActor* Speaker, const TCHAR* Condition )
{
	guard(FDialogEngine::Conditional);
	enum {OP_None, OP_And, OP_Or};
	INT    Operator = OP_None;
	INT    Result   = INDEX_NONE;
	const TCHAR* Str = Condition;
	for( INT i=0; Str[i]; i++ )
	{
		if( Str[i]=='(' )
			((TCHAR*)Str)[i] = ' ';
		if( Str[i]==')' )
			((TCHAR*)Str)[i] = ' ';
		if( Str[i]==',' )
			((TCHAR*)Str)[i] = ' ';
	}
	bool bDone = false;
	while( !bDone )
	{
		TCHAR Term[256] = TEXT("");
		TCHAR Token[256];
		bDone = true;
		while( ParseToken( Str, Token, ARRAY_COUNT(Token), 1 ) )
		{
			if( appStricmp(Token,TEXT("AND"))==0 )
			{
				Operator = OP_And;
				bDone = false;
				break;
			}
			else if( appStricmp(Token,TEXT("OR"))==0 )
			{
				Operator = OP_Or;
				bDone = false;
				break;
			}
			appStrcat( Term, Token );
			appStrcat( Term, TEXT(" ") );
		}
		INT TermResult;
		if( appStrfind( Term, TEXT(".") ) )
			TermResult = VariableConditional( Speaker, Term );
		else
			TermResult = EventConditional( Speaker, Term );
		if( TermResult==INDEX_NONE )
			return INDEX_NONE;
		switch( Operator )
		{
			case OP_None:
				Result = TermResult;
				break;
			case OP_And:
				if( TermResult==0 )
					return TermResult;
				Result = TermResult;
				break;
			case OP_Or:
				if( TermResult==1 )
					return TermResult;
				Result = TermResult;
				break;
		}
	}
	return Result;
	unguard;
}

//
// A condition on a variable of the speaker.
//
INT FDialogEngine::VariableConditional( AActor* Speaker, const TCHAR* Condition )
{
	guard(FDialogEngine::VariableConditional);
	const TCHAR* Str = Condition;
	if( !Speaker )
		return 0;
	TCHAR ClassName[256];
	if( ParseToken( Str, ClassName, ARRAY_COUNT(ClassName), 1 ) )
	{
		UClass* Class = FindObject<UClass>( ANY_PACKAGE, ClassName );
		if( Class )
		{
			TCHAR PropertyName[256];
			if( ParseToken( Str, PropertyName, ARRAY_COUNT(PropertyName), 1 ) )
			{
				UProperty* Property = FindField<UProperty>( Class, PropertyName );
				if( Property )
				{
					TCHAR Value[256] = TEXT("");
					if( !Speaker->IsA(Class) )
					{
						debugf( TEXT("CTVE_DialogInput: Actor Does Not Match Class.") );
						return INDEX_NONE;
					}
					if( Class->Defaults.Num() )
						Property->ExportText( 0, Value, (BYTE*)Speaker, (BYTE*)Speaker, 1 );
					TCHAR Operator[256];
					TCHAR Operand[256];
					if( ParseToken( Str, Operator, ARRAY_COUNT(Operator), 1 ) && ParseToken( Str, Operand, ARRAY_COUNT(Operand), 1 ) )
					{
						if( !Property->IsA(UFloatProperty::StaticClass()) && (appStricmp(Operator,TEXT("=="))==0 || appStricmp(Operator,TEXT("="))==0) )
							return appStricmp(Operand,Value)==0;
						if( appStricmp(Operator,TEXT("!="))==0 )
							return appStricmp(Operand,Value)!=0;
						FLOAT A = appAtof(Value);
						FLOAT B = appAtof(Operand);
						INT Result;
						if( appStricmp(Operator,TEXT("<"))==0 )
							Result = A<B;
						else if( appStricmp(Operator,TEXT("<="))==0 )
							Result = A<=B;
						else if( appStricmp(Operator,TEXT(">"))==0 )
							Result = A>B;
						else if( appStricmp(Operator,TEXT(">="))==0 )
							Result = A>=B;
						else if( appStricmp(Operator,TEXT("="))==0 )
						{
							// A copy, or the compiler would join this to the next.
							FLOAT Left = A;
							Result = Left==B;
						}
						else if( appStricmp(Operator,TEXT("=="))==0 )
							Result = A==B;
						else if( appStricmp(Operator,TEXT("!="))==0 )
							Result = A!=B;
						else
							return INDEX_NONE;
						return Result;
					}
				}
			}
		}
	}
	return INDEX_NONE;
	unguard;
}

//
// A condition the level's dialogue input answers.
//
INT FDialogEngine::EventConditional( AActor* Speaker, const TCHAR* Condition )
{
	guard(FDialogEngine::EventConditional);
	const TCHAR* Str = Condition;
	bool bNot = false;
	for( INT i=0; Str[i]; i++ )
	{
		if( Str[i]=='!' )
		{
			((TCHAR*)Str)[i] = ' ';
			bNot = true;
		}
	}
	INT Result = INDEX_NONE;
	debugDialog( TEXT("DIALOG ENGINE - %s: '%s', not %i"), Speaker, Str, bNot );
	if( !GetDialogInput(Level) )
	{
		debugf( TEXT("FDialogEngine::EventConditional() failed to find Dialog Input Engine.") );
		return 0;
	}
	TCHAR Token[256], Parm[256], Parm2[256];
	if( !ParseToken( Str, Token, ARRAY_COUNT(Token), 1 ) )
		return INDEX_NONE;
	if( appStricmp(Token,TEXT("OBJECTIVECOMPLETED"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		INT Id = appAtoi(Parm);
		if( Id<1 || Id>9 )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventObjectiveCompleted(Id) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("PLAYERFACEENEMY"))==0 )
	{
		APawn* Pawn = Cast<APawn>( Speaker );
		if( !Pawn || !Pawn->Enemy || Pawn->Enemy->bIsPlayer )
			return 0;
		if( GetDialogInput(Level)->eventPlayerFaceEnemy(Speaker) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("ENEMYISA"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( Speaker && GetDialogInput(Level)->eventEnemyIsA( Speaker, Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("ENEMYISINTELLIGENT"))==0 )
	{
		if( Speaker && GetDialogInput(Level)->eventEnemyIsIntelligent( Speaker ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("FRIENDCLOSE"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		FLOAT Range = appAtof(Parm);
		if( Speaker && GetDialogInput(Level)->eventFriendClose( Speaker, Range ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("ALARMTRIGGERED"))==0 )
	{
		if( GetDialogInput(Level)->eventAlarmTriggered() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("TURRETTRIGGERED"))==0 )
	{
		if( GetDialogInput(Level)->eventTurretTriggered() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("TAGEXISTS"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventTagExists( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("PLAYERIS"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventIsPlayer( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("LOWAMMO"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		FLOAT Amount = appAtof(Parm);
		if( Amount==0.f )
		{
			if( !ParseToken( Str, Parm2, ARRAY_COUNT(Parm2), 1 ) )
				return INDEX_NONE;
			Amount = appAtoi(Parm2);
			if( GetDialogInput(Level)->eventLowAmmo( Parm, Amount ) )
				Result = 1;
			else
				Result = 0;
		}
		else Result = GetDialogInput(Level)->eventLowAmmo( TEXT(""), Amount )!=0;
	}
	else if( appStricmp(Token,TEXT("DS9PHASE"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( !ParseToken( Str, Parm2, ARRAY_COUNT(Parm2), 1 ) )
		{
			INT Phase = appAtoi(Parm);
			if( GetDialogInput(Level)->eventOpsLevel( TEXT(""), Phase ) )
				Result = 1;
			else
				Result = 0;
		}
		else
		{
			INT Phase = appAtoi(Parm2);
			if( GetDialogInput(Level)->eventOpsLevel( Parm, Phase ) )
				Result = 1;
			else
				Result = 0;
		}
	}
	else if( appStricmp(Token,TEXT("LOWSHIELD"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		INT Amount = appAtoi(Parm);
		if( GetDialogInput(Level)->eventLowShield( Amount ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("POISONED"))==0 )
	{
		if( GetDialogInput(Level)->eventPoisoned() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("LOWHEALTH"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		INT Amount = appAtoi(Parm);
		if( GetDialogInput(Level)->eventLowHealth( Amount ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("RESCUEDMORETHAN"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		INT Amount = appAtoi(Parm);
		if( GetDialogInput(Level)->eventRescuedMoreThan( Amount ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("SPECIALCONDITION"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventSpecialCondition( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("INPLACE"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventPlayerInPlace( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("COMMUNICATIONBLOCKED"))==0 )
	{
		if( GetDialogInput(Level)->eventCommunicationBlocked() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("CLOSETOBAJORANSURVIVOR"))==0 )
	{
		if( GetDialogInput(Level)->eventCloseToBajoranSurvivor() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("HASITEM"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventHasItem( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("ITEMREADY"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventItemReady( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("USINGITEM"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		if( GetDialogInput(Level)->eventUsingItem( Parm ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("INBEAMDOWNZONE"))==0 )
	{
		if( GetDialogInput(Level)->eventInBeamDownZone() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("TIMEPASSED"))==0 )
	{
		if( !ParseToken( Str, Parm, ARRAY_COUNT(Parm), 1 ) )
			return INDEX_NONE;
		INT Start = appAtoi(Parm);
		if( !ParseToken( Str, Parm2, ARRAY_COUNT(Parm2), 1 ) )
			return INDEX_NONE;
		INT Finish = appAtoi(Parm2);
		if( GetDialogInput(Level)->eventTimePassed( Start, Finish ) )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("CANBEAMDOWNITEMS"))==0 )
	{
		if( GetDialogInput(Level)->eventCanBeamDownItems() )
			Result = 1;
		else
			Result = 0;
	}
	else if( appStricmp(Token,TEXT("PLAYERHOLDINGWEAPON"))==0 )
	{
		if( GetDialogInput(Level)->eventPlayerHoldingWeapon() )
			Result = 1;
		else
			Result = 0;
	}
	if( bNot )
	{
		if( Result==1 )
			Result = 0;
		else if( Result==0 )
			Result = 1;
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	FAudioTracker.
-----------------------------------------------------------------------------*/

//
// Remember a sound that was started.
//
void FAudioTracker::AddAudio( AActor* Actor, INT Id, FString Sound, FLOAT Volume, FLOAT Radius, FLOAT Pitch, FLOAT StartTime )
{
	guardSlow(FAudioTracker::AddAudio);
	new(Playing)FPlayingAudio( Actor, Id, Sound, Volume, Radius, Pitch, StartTime );
	unguardSlow;
}

//
// Forget a sound that has ended.
//
void FAudioTracker::RemoveAudio( INT Id )
{
	guardSlow(FAudioTracker::RemoveAudio);
	for( INT i=0; i<Playing.Num(); i++ )
	{
		if( Playing(i).Id==Id )
		{
			Playing.Remove( i );
			return;
		}
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
