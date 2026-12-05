/*=============================================================================
	UnMiles.cpp: Unreal audio through RAD's Miles Sound System.
	Copyright 1999 Epic Games, Inc. All Rights Reserved.

	The Collective's UMilesAudioSubsystem, built on Epic's generic audio
	subsystem (UT 432's AudioSubsystem.cpp).
=============================================================================*/

#include "MilesPrivate.h"
#include "FRiffChunk.h"

// Compares Count bytes of A with B, ignoring case, as Windows' _memicmp:
// the chunk names of RIFF files.
static INT MemICmp( const void* A, const char* B, INT Count )
{
	return appStrnicmp( (const TCHAR*)A, B, Count );
}

/*-----------------------------------------------------------------------------
	Sample.
-----------------------------------------------------------------------------*/

inline Sample::Sample( UMilesAudioSubsystem* InOwner )
:	Owner		( InOwner )
,	Sound		( NULL )
,	PlayData	( NULL )
,	Data		( NULL )
,	IsMusic		( 0 )
,	IsDialog	( 0 )
{
	Owner->Handles( Owner->Handles.Add() ) = (FAudioHandle*)this;
}

inline Sample::~Sample()
{
	INT Index = Owner->Handles.FindItemIndex( (FAudioHandle*)this );
	check(Index!=INDEX_NONE);
	Owner->Handles.Remove( Index );
}

/*-----------------------------------------------------------------------------
	Loop points of wave files.
-----------------------------------------------------------------------------*/

//
// Finds the loop of a wave file's sampler chunk. Without one, the loop is
// the whole sound and the result false.
//
bool AIL_looping( BYTE* Data, INT* LoopStart, INT* LoopEnd )
{
	guard(::AIL_looping);
	if( MemICmp( Data, "RIFF", 4 )!=0 || MemICmp( Data+8, "WAVE", 4 )!=0 )
		return false;
	FRiffChunkOld* Chunk = (FRiffChunkOld*)(Data + sizeof(FRiffWaveHeader));
	INT Left = ((FRiffWaveHeader*)Data)->ChunkLen - sizeof(FRiffWaveHeader);
	while( Left>0 && (DWORD)Left>sizeof(FRiffChunkOld) )
	{
		Left -= Chunk->ChunkLen + sizeof(FRiffChunkOld);
		if( MemICmp( Chunk, "smpl", 4 )==0 )
		{
			// One sampler chunk with exactly one loop.
			if( Chunk->ChunkLen==sizeof(FSampleChunk)+sizeof(FSampleLoop) )
			{
				FSampleLoop* Loop = (FSampleLoop*)((BYTE*)(Chunk+1) + sizeof(FSampleChunk));
				*LoopStart = Loop->dwStart;
				*LoopEnd   = Loop->dwEnd - 1;
				return true;
			}
			break;
		}
		Chunk = (FRiffChunkOld*)((BYTE*)Chunk + Chunk->ChunkLen + sizeof(FRiffChunkOld));
	}
	*LoopStart = 0;
	*LoopEnd   = -1;
	return false;
	unguard;
}

//
// Whether a wave file ends in a "loop" marker.
//
bool AIL_looping( BYTE* Data )
{
	guard(::AIL_looping);
	if( MemICmp( Data, "RIFF", 4 )==0 && MemICmp( Data+8, "WAVE", 4 )==0 )
	{
		BYTE* Chunk = Data + sizeof(FRiffWaveHeader);
		INT   Left  = ((FRiffWaveHeader*)Data)->ChunkLen - sizeof(FRiffWaveHeader);
		return MemICmp( Chunk + Left, "loop", 4 ) ? false : true;
	}
	return false;
	unguard;
}

/*-----------------------------------------------------------------------------
	Lip synchronisation.
-----------------------------------------------------------------------------*/

//
// Finds the "phnm" chunk of a wave file: the spoken line and its words'
// phonemes. Result is NULL if there is none.
//
void FindPhonemeChunk( BYTE* Data, BYTE** Result )
{
	char ID[5];
	ID[4] = 0;
	BYTE* P  = Data + 4;
	INT  Size = *(INT*)P;
	P += 8;
	INT  Len;
	do
	{
		ID[0] = *P;
		P++;
		ID[1] = *P;
		P++;
		ID[2] = *P;
		P++;
		ID[3] = *P;
		P++;
		Len   = *(INT*)P;
		P    += Len + 4;
	}
	while( strcmp( ID, "phnm" )!=0 && P<Data+Size+8 );
	if( strcmp( ID, "phnm" )==0 )
		*Result = P - Len;
	else
		*Result = NULL;
}

//
// Reads a sound's spoken line, words and phonemes from its "phnm" chunk.
//
void LoadSpeech( USound* Sound )
{
	if( Sound->Data.Num()>=10 )
	{
		BYTE* P = NULL;
		FindPhonemeChunk( &Sound->Data(0), &P );
		if( P )
		{
			// The line.
			INT Len = *(INT*)P;
			P += 4;
			Sound->Speech.Text.Empty();
			INT i;
			for( i=0; i<Len; i++ )
				Sound->Speech.Text.AddChar( (char*)P++ );

			// Its words.
			INT NumWords = *(INT*)P;
			P += 4;
			Sound->Speech.Words.Init( 10, NumWords );
			for( i=0; i<NumWords; i++ )
			{
				Sound->Speech.Words[i].Text.Empty();
				INT j;
				for( j=0; j<32; j++ )
					Sound->Speech.Words[i].Text.AddChar( (char*)P++ );
				P += 8;
				Sound->Speech.Words[i].Start = *(FLOAT*)P;
				P += 4;
				Sound->Speech.Words[i].End = *(FLOAT*)P;
				P += 4;
				INT NumPhonemes = *(INT*)P;
				P += 4;
				Sound->Speech.Words[i].Phonemes.Init( 6, NumPhonemes );
				for( j=0; j<NumPhonemes; j++ )
				{
					Sound->Speech.Words[i].Phonemes[j].Name.Empty();
					for( INT k=0; k<4; k++ )
						Sound->Speech.Words[i].Phonemes[j].Name.AddChar( (char*)P++ );
					Sound->Speech.Words[i].Phonemes[j].Code = *(_WORD*)P;
					P += 6;
					Sound->Speech.Words[i].Phonemes[j].Time = *(FLOAT*)P;
					P += 4;
				}
			}
		}
	}
}

//
// In the editor, where script doesn't run, shows a mouth shape directly:
// as a frame of the mesh's "phonemes" animation, played in a group of its
// own ("skm") that is added when missing.
//
void EditorSpeechEvent( AActor* Actor, INT MouthShape, FLOAT Weight )
{
	FLOAT Frame = MouthShape * 0.033f;
	C3DSTRING AnimName( "phonemes" );
	if( Actor->C3DOurMeshState && Actor->Mesh && Actor->Mesh->C3DMesh )
	{
		INT i;
		for( i=Actor->Mesh->C3DMesh->Groups.Num; i<Actor->C3DOurMeshState->Groups.Num; i++ )
			if( Actor->C3DOurMeshState->Groups[i].GroupName==C3DSTRING("skm") )
				break;
		if( i>=Actor->C3DOurMeshState->Groups.Num )
		{
			i = Actor->C3DOurMeshState->Groups.Add();
			Actor->C3DOurMeshState->Groups[i].GroupName = C3DSTRING("skm");
			Actor->PrePivot.Z -= 40.0;
		}
		C3DANIMGROUPSTATE& Group = Actor->C3DOurMeshState->Groups[i];
		INT Anim = Actor->Mesh->C3DMesh->FindAnimNoCase( AnimName );
		if( Anim!=-1 )
		{
			Group.Name			= Actor->Mesh->C3DMesh->AnimInfos[Anim].Name;
			Group.Anim			= Anim;
			Group.Unknown30		= Group.Frame;
			Group.Unknown2C		= Group.Unknown28;
			Group.Frame			= Frame;
			Group.Type			= 4;
			Group.Unknown28		= 1.f;
			Group.BlendEnd		= 0.1f;
			Group.Mode			= 5;
			Group.BlendFrame	= 0.f;
		}
	}
}

//
// Closes the mouth of a sound's speaker.
//
void EndSpeech( FPlayingSound* Playing )
{
	AActor* Actor = Playing->Actor;
	if( Actor && !Actor->bDeleteMe && Playing->Sound && Playing->Sound->Speech.Words.Num>0 )
	{
		if( GIsEditor )
			EditorSpeechEvent( Actor, 0, 0.f );
		else
			Actor->eventC3DSpeechEvent( 0, 0.f );
	}
}

//
// Tells a speaker which mouth shape the phoneme heard since the last
// update needs.
//
void UpdateSpeech( UMilesAudioSubsystem* Audio, FPlayingSound* Playing )
{
	FLOAT Last  = Audio->LastTime - Playing->StartTime;
	INT   Code  = -1;
	FLOAT Now   = Audio->Viewport->Actor->Level->TimeSeconds - Playing->StartTime;

	// Find the phoneme.
	for( INT i=0; Code==-1 && i<Playing->Sound->Speech.Words.Num; i++ )
	{
		C3DWORD& Word = Playing->Sound->Speech.Words[i];
		FLOAT Start = Word.Start;
		FLOAT End   = Word.End;
		if( End>=Last && End<Now )
		{
			// The word ended: a pause, unless the next one follows at once.
			Code = ' ';
			if( i+1<Playing->Sound->Speech.Words.Num && Playing->Sound->Speech.Words[i+1].Phonemes.Num>0 && Playing->Sound->Speech.Words[i+1].Phonemes[0].Time==End )
				Code = -1;
		}
		if( (Code==-1 && Last>=Start && Last<End) || (Now>=Start && Now<End) )
			for( INT j=0; Code==-1 && j<Word.Phonemes.Num; j++ )
			{
				FLOAT Time = Word.Phonemes[j].Time;
				if( Time>=Last && Time<Now )
					Code = Word.Phonemes[j].Code;
			}
	}

	if( Code==-1 )
		return;

	// Map it to a mouth shape.
	INT   MouthShape;
	FLOAT Weight;
	switch( Code )
	{
		case ' ':
			MouthShape = 0;
			Weight = 1.f;
			break;
		case 'o':
			MouthShape = 7;
			Weight = 1.f;
			break;
		case 'f': case 'v':
			MouthShape = 4;
			Weight = 1.f;
			break;
		case 'b': case 'm': case 'p':
			MouthShape = 3;
			Weight = 1.f;
			break;
		case 'i': case 0x26a:
			MouthShape = 1;
			Weight = 0.2f;
			break;
		case 'e': case 0x25a: case 0x25b:
			MouthShape = 1;
			Weight = 1.f;
			break;
		case 'u': case 'w': case 0x28a:
			MouthShape = 2;
			Weight = 1.f;
			break;
		// Tongue and teeth: several cases of their own, as the search tree the
		// switch compiles to shows (one case would join 'g' 'h' and 'j' 'k' 'l').
		case 'd': case 't': case 'k': case 'g':
			MouthShape = 6;
			Weight = 1.f;
			break;
		case 'n': case 0x14b:
			MouthShape = 6;
			Weight = 1.f;
			break;
		case 'l': case 0x26b:
			MouthShape = 6;
			Weight = 1.f;
			break;
		case 'j': case 'h': case 0x279: case 0x27e:
			MouthShape = 6;
			Weight = 1.f;
			break;
		case 0xe6: case 0x251: case 0x254: case 0x259: case 0x28c:
			MouthShape = 1;
			Weight = 0.8f;
			break;
		// Fricatives: again cases of their own.
		case 's': case 'z':
			MouthShape = 5;
			Weight = 1.f;
			break;
		case 0xf0: case 0x3b8:
			MouthShape = 5;
			Weight = 1.f;
			break;
		case 0x283: case 0x292: case 0x2a4: case 0x2a7:
			MouthShape = 5;
			Weight = 1.f;
			break;
		default:
			return;
	}
	AActor* Actor = Playing->Actor;
	if( Actor && !Actor->bDeleteMe )
	{
		if( GIsEditor )
			EditorSpeechEvent( Actor, MouthShape, Weight );
		else
			Actor->eventC3DSpeechEvent( MouthShape, Weight );
	}
}

/*-----------------------------------------------------------------------------
	Class and package.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UMilesAudioSubsystem);

IMPLEMENT_PACKAGE(Miles);

/*-----------------------------------------------------------------------------
	UMilesAudioSubsystem.
-----------------------------------------------------------------------------*/

UMilesAudioSubsystem::UMilesAudioSubsystem()
{
	guard(UMilesAudioSubsystem::UMilesAudioSubsystem);
	LastTime		= appSeconds();
	Channels		= MAX_EFFECTS_CHANNELS;
	NumSamples		= 0;
	NumProviders	= 0;
	CurrentProvider	= 0;
	Paused			= 0;
	unguard;
}

void UMilesAudioSubsystem::StaticConstructor()
{
	guard(UMilesAudioSubsystem::StaticConstructor);

	UEnum* OutputRates = new( GetClass(), TEXT("OutputRates") )UEnum( NULL );
		new( OutputRates->Names )FName( TEXT("11025Hz") );
		new( OutputRates->Names )FName( TEXT("22050Hz") );
	ThreeDAudioProviders = new( GetClass(), TEXT("ThreeDAudioProviders") )UEnum( NULL );

	// CenterAudioAroundPlayer lives in UAudioSubsystem's MaxSoundMem.
	new(GetClass(),TEXT("CenterAudioAroundPlayer"),	RF_Public)UBoolProperty  (CPP_PROPERTY(MaxSoundMem    ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("UseReverb"),				RF_Public)UBoolProperty  (CPP_PROPERTY(UseReverb      ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("UseADPCM"),				RF_Public)UBoolProperty  (CPP_PROPERTY(UseADPCM       ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("UseFilter"),				RF_Public)UBoolProperty  (CPP_PROPERTY(UseFilter      ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("UseSurround"),				RF_Public)UBoolProperty  (CPP_PROPERTY(UseSurround    ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("UseStereo"),				RF_Public)UBoolProperty  (CPP_PROPERTY(UseStereo      ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("ReverseStereo"),			RF_Public)UBoolProperty  (CPP_PROPERTY(ReverseStereo  ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("LowSoundQuality"),			RF_Public)UBoolProperty  (CPP_PROPERTY(LowSoundQuality), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("Latency"),					RF_Public)UIntProperty   (CPP_PROPERTY(Latency        ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("OutputRate"),				RF_Public)UByteProperty  (CPP_PROPERTY(OutputRate     ), TEXT("Audio"), CPF_Config, OutputRates );
	new(GetClass(),TEXT("Channels"),				RF_Public)UIntProperty   (CPP_PROPERTY(Channels       ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("MasterVolume"),			RF_Public)UByteProperty  (CPP_PROPERTY(MasterVolume   ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("SFXVolume"),				RF_Public)UByteProperty  (CPP_PROPERTY(SFXVolume      ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("MusicVolume"),				RF_Public)UByteProperty  (CPP_PROPERTY(MusicVolume    ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("SpeechVolume"),			RF_Public)UByteProperty  (CPP_PROPERTY(SpeechVolume   ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("AmbientFactor"),			RF_Public)UFloatProperty (CPP_PROPERTY(AmbientFactor  ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("DopplerSpeed"),			RF_Public)UFloatProperty (CPP_PROPERTY(DopplerSpeed   ), TEXT("Audio"), CPF_Config );
	new(GetClass(),TEXT("Use3DHardware"),			RF_Public)UBoolProperty  (CPP_PROPERTY(Use3DHardware  ), TEXT("Audio"), CPF_Config );

	unguard;
}

//
// The name a 3D provider has in ThreeDAudioProviders: letters, digits and
// spaces only, spaces made underscores.
//
void ProviderEnumName( const char* Name, char* Result )
{
	while( *Name )
	{
		if( isalnum(*Name) || *Name==' ' )
		{
			if( *Name==' ' )
				*Result = '_';
			else
				*Result = *Name;
			Result++;
		}
		Name++;
	}
	*Result = 0;
}

//
// Lists the 3D providers for the configuration, and finds the one
// AudioProvider names.
//
void UMilesAudioSubsystem::InitProviderConfig()
{
	FString Provider;
	GConfig->GetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("AudioProvider"), Provider );
	for( INT i=0; i<NumProviders; i++ )
	{
		char Name[256];
		ProviderEnumName( Providers[i].Name, Name );
		if( appStrcmp( *Provider, Name )==0 )
			ConfigProvider = i;
		new( ThreeDAudioProviders->Names )FName( Name, FNAME_Add );
	}
}

void UMilesAudioSubsystem::LastMilesError()
{
	char Error[256];
	char* Src  = AIL_last_error();
	char* Dest = Error;
	while( *Src )
		*Dest++ = *Src++;
	*Dest = 0;
	debugf( TEXT("Miles: AIL_last_error '%s'"), Error );
}

void UMilesAudioSubsystem::StopCDAudio()
{
}

void UMilesAudioSubsystem::StartCDAudio( INT Track )
{
}

UBOOL UMilesAudioSubsystem::SetCDAudioVolume( INT Volume )
{
	return 1;
}

void UMilesAudioSubsystem::SetVolumes()
{
	guard(UMilesAudioSubsystem::SetVolumes);
	VolumeSum = MasterVolume + SFXVolume + SpeechVolume + MusicVolume;
	SetMasterVolume( MasterVolume * 127 / 255.0 );
	unguard;
}

UBOOL UMilesAudioSubsystem::SetMasterVolume( FLOAT Volume )
{
	guard(UMilesAudioSubsystem::SetMasterVolume);
	Volume = Clamp( Volume, 0.f, 127.f );
	AIL_set_digital_master_volume( DigitalDriver, (INT)Volume );
	return 1;
	unguard;
}

UBOOL UMilesAudioSubsystem::AudioPauseOutput()
{
	guard(UMilesAudioSubsystem::AudioPauseOutput);
	for( INT i=0; i<MAX_EFFECTS_CHANNELS; i++ )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( Playing.Channel )
			PauseSample( Playing.Channel );
	}
	return 1;
	unguard;
}

UBOOL UMilesAudioSubsystem::AudioResumeOutput()
{
	guard(UMilesAudioSubsystem::AudioResumeOutput);
	for( INT i=0; i<MAX_EFFECTS_CHANNELS; i++ )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( Playing.Channel )
			ResumeSample( Playing.Channel );
	}
	return 1;
	unguard;
}

void UMilesAudioSubsystem::AudioStopOutput()
{
	guard(UMilesAudioSubsystem::AudioStopOutput);
	INT i;
	for( i=0; i<MAX_EFFECTS_CHANNELS; i++ )
		StopSound( i );
	for( i=0; i<Handles.Num(); i++ )
		if( ((Sample*)Handles(i))->PlayData )
			UnCacheSample( (Sample*)Handles(i) );
	unguard;
}

void UMilesAudioSubsystem::StopSound( INT Index )
{
	guard(UMilesAudioSubsystem::StopSound);
	FPlayingSound& Playing = PlayingSounds[Index];

	// Sound tracing (debug flag 0x80 of the level).
	if( Viewport && Viewport->Actor && (Viewport->Actor->Level->UnHideFlag & 0x80) )
		debugf( TEXT("STOP SOUND: Slot:%d ID:%d Name:%s Channel:%8X"), Index, Playing.Id, (Playing.Sound && Playing.Sound!=(USound*)-1) ? Playing.Sound->GetName() : TEXT("NULL"), Playing.Channel );

	if( GIsRunning && !GIsRequestingExit )
		EndSpeech( &Playing );

	if( Playing.Channel )
	{
		if( Viewport && Viewport->Actor )
		{
			// Forget it in the level's list of playing sounds (ambient
			// sounds aren't kept there).
			if( (Playing.Id & 14)!=SLOT_Ambient*2 && !GIsEditor && Playing.Actor )
				Viewport->Actor->GetLevel()->AudioTracker.RemoveAudio( Playing.Id );
			ACTVE_PlayerPawn* Player = Viewport->Actor->Level->Player;
			if( Player && Playing.Sound==Player->CurrentMusic )
				Player->CurrentMusic = NULL;
		}
		StopSample( Playing.Channel, &Playing );
	}
	PlayingSounds[Index] = FPlayingSound();
	unguard;
}

//
// Finds Miles' low-pass and high-pass filters.
//
void UMilesAudioSubsystem::SetupLowPass()
{
	guard(UMilesAudioSubsystem::SetupLowPass);
	MSSENUM Next = 0;
	LowPassFilter  = 0;
	HighPassFilter = 0;
	MSSPROVIDER Filter;
	char* Name;
	while( AIL_enumerate_filters( &Next, &Filter, &Name ) )
	{
		if( strcmp( Name, "LowPass Filter" )==0 )
		{
			LowPassFilter = Filter;
			if( !AIL_open_filter( Filter, DigitalDriver ) )
			{
				debugf( TEXT("Miles: fail to initialize LowPass") );
				LowPassFilter = 0;
			}
		}
		if( strcmp( Name, "HighPass Filter" )==0 )
		{
			HighPassFilter = Filter;
			if( !AIL_open_filter( Filter, DigitalDriver ) )
			{
				debugf( TEXT("Miles: fail to initialize HighPass") );
				HighPassFilter = 0;
			}
		}
	}
	unguard;
}

//
// Starts Miles' digital output, lists the 3D providers and opens the one
// the configuration asks for (or the first that works).
//
UBOOL UMilesAudioSubsystem::AudioInit( INT Rate, INT Flags, INT Unused )
{
	guard(UMilesAudioSubsystem::AudioInit);
	try
	{
		INT Bits		= (Flags & AUDIO_16BIT)  ? 16 : 8;
		INT NumChannels	= (Flags & AUDIO_STEREO) ? 2 : 1;
		AIL_set_redist_directory( "..\\redist\\WIN32" );
		debugf( TEXT("Miles: Startup - Hz:%i - Bits:%i - Channels:%i - Voices:%i"), Rate, Bits, NumChannels, Channels );
		if( !AIL_quick_startup( 1, 0, Rate, Bits, NumChannels ) )
		{
			LastMilesError();
			debugf( TEXT("Miles: Couldn't open a digital output device.") );
			return 0;
		}
		AIL_quick_handles( &DigitalDriver, NULL, NULL );

		// List the 3D providers; the first entry stands for none.
		Providers[0].Provider	= 0;
		Providers[0].Name		= (char*)"Not Using 3D Hardware Provider";
		debugf( TEXT("Miles: **** Available 3D Providers ****") );
		INT i = 1;
		MSSENUM Next = 0;
		while( AIL_enumerate_3D_providers( &Next, &Providers[i].Provider, &Providers[i].Name ) && i<MAX_3D_PROVIDERS )
		{
			debugf( TEXT("Miles: %d - ID:%d - NAME:%s"), i, Providers[i].Provider, Providers[i].Name );
			i++;
		}
		NumProviders = i;
		debugf( TEXT("Miles: ********************************") );
		InitProviderConfig();

		// Open a 3D provider: the configured one, two known ones, or any.
		if( Use3DHardware )
		{
			if( !ConfigProvider || !Init3DProvider( Providers[ConfigProvider].Provider ) )
				if( !Init3DProvider( 0x13 ) )
					if( !Init3DProvider( 0x0C ) )
						for( i=0; i<NumProviders; i++ )
							if( Init3DProvider( Providers[i].Provider ) )
								break;
			if( !Provider3D )
			{
				debugf( TEXT("Miles: Couldn't Initialize a 3D Hardware Provider.") );
				Use3DHardware = 0;
			}
		}
		if( !Use3DHardware )
			debugf( TEXT("Miles: Not using 3D Hardware Provider.") );

		// Remember the provider in use.
		ConfigProvider = CurrentProvider;
		char Name[256];
		ProviderEnumName( Providers[ConfigProvider].Name, Name );
		GConfig->SetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("AudioProvider"), Name );
		SetupLowPass();
		return 1;
	}
	catch( ... )
	{
		return 0;
	}
	unguard;
}

UBOOL UMilesAudioSubsystem::AudioShutdown()
{
	guard(UMilesAudioSubsystem::AudioShutdown);
	AudioStopOutput();
	Release3DProvider();
	AIL_quick_shutdown();
	debugf( TEXT("Miles: Shutdown Successful") );
	return 1;
	unguard;
}

//
// Opens a 3D provider and gives every channel a 3D sample of it.
//
UBOOL UMilesAudioSubsystem::Init3DProvider( DWORD Provider )
{
	try
	{
		INT i;
		for( i=0; i<NumProviders; i++ )
		{
			if( Providers[i].Provider==Provider )
			{
				debugf( TEXT("Miles: Trying 3D Hardware Provider - %s"), Providers[i].Name );
				break;
			}
		}
		if( i==NumProviders )
		{
			debugf( TEXT("Miles: Unrecognized Provider %d"), Provider );
			return 0;
		}
		if( AIL_open_3D_provider( Provider )!=0 )
			return 0;
		Provider3D = Provider;
		if( !Init3DChannels() )
		{
			Release3DChannels();
			Release3DProvider();
			return 0;
		}
		CurrentProvider	= i;
		HasRoomTypes	= AIL_3D_room_type( Provider3D )!=-1;
		RoomType		= 0;
		RoomLevel		= 0;
		debugf( TEXT("Miles: Using 3D Hardware Provider - %s [Voices:%d] [RoomReverb:%s]"), Providers[CurrentProvider].Name, Channels, HasRoomTypes ? TEXT("On") : TEXT("Off") );
		return 1;
	}
	catch( ... )
	{
		return 0;
	}
}

void UMilesAudioSubsystem::Release3DProvider()
{
	if( Provider3D )
	{
		Release3DChannels();
		AIL_close_3D_provider( Provider3D );
		Provider3D		= 0;
		CurrentProvider	= 0;
	}
}

//
// Switches to another 3D provider; back to the old one if it fails.
//
void UMilesAudioSubsystem::Change3DProvider( INT Index )
{
	try
	{
		INT Old = CurrentProvider;
		AudioStopOutput();
		Release3DProvider();
		if( Use3DHardware && Index>0 && !Init3DProvider( Providers[Index].Provider ) && Old>0 )
		{
			ConfigProvider	= Old;
			Use3DHardware	= ConfigProvider>0;
			Init3DProvider( Providers[Old].Provider );
		}
		if( !Provider3D && Index>0 )
		{
			ConfigProvider	= Old;
			Use3DHardware	= ConfigProvider>0;
			debugf( TEXT("Miles: Not using 3D Hardware Provider.") );
		}
	}
	catch( ... )
	{
	}
}

//
// Allocates a 3D sample for each channel. Fewer than Channels is fine (the
// channel count drops); none is an error.
//
UBOOL UMilesAudioSubsystem::Init3DChannels()
{
	if( Provider3D )
	{
		for( INT i=0; i<MAX_EFFECTS_CHANNELS; i++ )
		{
			Voices[i].Sample3D = AIL_allocate_3D_sample_handle( Provider3D );
			if( !Voices[i].Sample3D )
			{
				if( i==0 )
				{
					debugf( TEXT("Miles: Can't allocate any voices") );
					LastMilesError();
					return 0;
				}
				if( i<Channels )
				{
					debugf( TEXT("Miles: Only %i voices available"), i );
					Channels = i;
					break;
				}
			}
		}
	}
	return 1;
}

UBOOL UMilesAudioSubsystem::Release3DChannels()
{
	if( Provider3D )
	{
		for( INT i=0; i<MAX_EFFECTS_CHANNELS; i++ )
		{
			if( Voices[i].Sample3D )
			{
				AIL_release_3D_sample_handle( Voices[i].Sample3D );
				Voices[i].Sample3D = NULL;
			}
		}
	}
	return 1;
}

void UMilesAudioSubsystem::SetRoomType( INT RoomType )
{
	if( Provider3D && HasRoomTypes )
		AIL_set_3D_room_type( Provider3D, RoomType );
}

void UMilesAudioSubsystem::SetSpeakerType( INT SpeakerType )
{
	if( Provider3D )
		AIL_set_3D_speaker_type( Provider3D, SpeakerType );
}

//
// The pitch a sound plays at (none set means normal).
//
inline FLOAT PlayingPitch( FPlayingSound* Playing )
{
	return Playing->Pitch!=0.f ? Playing->Pitch : 1.f;
}

//
// How much of an obstructed sound gets through.
//
inline DOUBLE Unobstructed( FPlayingSound* Playing )
{
	return 1.0 - (Playing->Actor ? Playing->Actor->ObstructionFactor : 0.0);
}

//
// Sets a playing sound's volume, pan, position, velocity and rate. Sounds
// heard through level geometry are muffled by their actor's obstruction
// factor.
//
void UMilesAudioSubsystem::SetItVolume( Voice* Channel, FPlayingSound* Playing, FLOAT Volume, INT Pan, FVector Location, FVector Velocity, FLOAT Pitch )
{
	guard(UMilesAudioSubsystem::SetItVolume);
	FLOAT Speed = PlayingPitch(Playing) * Pitch * Playing->Rate;

	// Is the sound obstructed?
	UBOOL Obstructed = 0;
	if
	(	Playing->Actor
	&&	Playing->Actor->ObstructionFactor > 0.0
	&&	!(Playing->Sound && Playing->Sound->Handle && ((Sample*)Playing->Sound->Handle)->IsMusic) )
		Obstructed = !Playing->Actor->GetLevel()->Model->FastLineCheck( ListenerLocation(Playing->Sound), Playing->Actor->Location );

	if( Channel->IsStream )
	{
		FLOAT V = Obstructed ? Unobstructed(Playing) * Volume : Volume;
		V = Clamp( V, 0.f, 127.f );
		AIL_set_stream_volume( Channel->Stream, MusicVolume * V * 2 / 255.0 );
		AIL_set_stream_pan( Channel->Stream, Pan );
	}
	else if( Playing->Is3D )
	{
		if( Playing->Actor && Playing->Actor->IsA(AKeypoint::StaticClass()) )
			Volume *= (FLOAT)(Viewport->Actor->Level->AmbientBus / 128.f);
		Volume = Clamp( Volume, 0.f, 127.f );
		FLOAT MaxDist = Playing->Radius * 0.0381f;
		FLOAT MinDist = MaxDist;
		AIL_set_3D_sample_distances( Channel->Sample3D, MaxDist, MinDist );
		if( Playing->Sound && Playing->Sound->Handle && ((Sample*)Playing->Sound->Handle)->IsDialog )
			AIL_set_3D_sample_volume( Channel->Sample3D, SpeechVolume * Volume / 255.0 );
		else
			AIL_set_3D_sample_volume( Channel->Sample3D, SFXVolume * Volume / 255.0 );
		AIL_set_3D_position( Channel->Sample3D, Location.X, Location.Y, Location.Z );
		ApplyRoomType( Channel->Sample3D, RoomType, RoomLevel );
		AIL_set_3D_velocity_vector( Channel->Sample3D, Velocity.X * 0.0003, Velocity.Y * 0.0003f, Velocity.Z * 0.0003f );
		AIL_set_3D_sample_playback_rate( Channel->Sample3D, PlayingPitch(Playing) * Playing->Rate );
		if( Obstructed!=Playing->Obstructed )
		{
			Playing->Obstructed = Obstructed;
			AIL_set_3D_sample_obstruction( Channel->Sample3D, (Obstructed && Playing->Actor) ? Playing->Actor->ObstructionFactor : 0.0 );
		}
	}
	else
	{
		FLOAT V = Obstructed ? Unobstructed(Playing) * Volume : Volume;
		if( Playing->Actor && Playing->Actor->IsA(AKeypoint::StaticClass()) )
			V *= (FLOAT)(Viewport->Actor->Level->AmbientBus / 128.f);
		V = Clamp( V, 0.f, 127.f );
		if( Playing->Sound && Playing->Sound->Handle && ((Sample*)Playing->Sound->Handle)->IsDialog )
			AIL_quick_set_volume( Channel->Quick, SpeechVolume * V / 255.0, Pan );
		else
			AIL_quick_set_volume( Channel->Quick, SFXVolume * V / 255.0, Pan );
		AIL_quick_set_speed( Channel->Quick, Speed );
	}
	unguard;
}

void UMilesAudioSubsystem::UpdateSample( Voice* Channel, FLOAT Volume, INT Pan, FPlayingSound* Playing, FVector Location, FVector Velocity, FLOAT Pitch )
{
	guard(UMilesAudioSubsystem::UpdateSample);
	SetItVolume( Channel, Playing, Volume, Pan, Location, Velocity, Pitch );
	unguard;
}

//
// Sets how much of the room type's effect a 3D sample gets.
//
void UMilesAudioSubsystem::ApplyRoomType( h3DPOBJECT* Object, INT RoomType, FLOAT Level )
{
	if( Provider3D && HasRoomTypes )
	{
		if( !RoomType )
			AIL_set_3D_sample_effects_level( Object, 0.f );
		else
			AIL_set_3D_sample_effects_level( Object, Level );
	}
}

UBOOL UMilesAudioSubsystem::SampleFinished( Voice* Channel, FPlayingSound* Playing )
{
	guard(UMilesAudioSubsystem::SampleFinished);
	if( !Channel )
		return 1;
	if( Channel->IsStream )
		return AIL_stream_status( Channel->Stream )==SMP_DONE;
	if( Playing->Is3D )
		return AIL_3D_sample_status( Channel->Sample3D )==SMP_DONE;
	return AIL_quick_status( Channel->Quick )==QSTAT_DONE;
	unguard;
}

void UMilesAudioSubsystem::StopSample( Voice* Channel, FPlayingSound* Playing )
{
	guard(UMilesAudioSubsystem::StopSample);
	if( !Channel )
	{
		debugf( TEXT("Miles: can't stop NULL sample") );
		return;
	}
	if( Channel->IsStream )
	{
		AIL_close_stream( Channel->Stream );
		Channel->Stream = NULL;
	}
	else if( Playing->Is3D )
		AIL_end_3D_sample( Channel->Sample3D );
	else
	{
		AIL_quick_halt( Channel->Quick );
		AIL_quick_unload( Channel->Quick );
		Channel->Quick = NULL;
	}
	Channel->Free = 1;

	// The sample counts as played to its end from now on.
	Sample* S = (Sample*)Playing->Sound->Handle;
	S->RefCount--;
	S->LastPlayed = MilesTime() - (DOUBLE)S->PlaySize / (S->Rate*2);
	if( S->RefCount<0 )
		GError->Logf( TEXT("Miles: Invalid Reference") );
	unguard;
}

void UMilesAudioSubsystem::PauseSample( Voice* Channel )
{
	guard(UMilesAudioSubsystem::PauseSample);
	if( Channel->Stream )
		AIL_pause_stream( Channel->Stream, 1 );
	else if( Channel->Quick )
		AIL_stop_sample( Channel->Quick->Sample );
	else if( Channel->Sample3D )
		AIL_stop_3D_sample( Channel->Sample3D );
	unguard;
}

void UMilesAudioSubsystem::ResumeSample( Voice* Channel )
{
	guard(UMilesAudioSubsystem::StopSample);
	if( Channel->Stream )
		AIL_pause_stream( Channel->Stream, 0 );
	else if( Channel->Quick )
		AIL_resume_sample( Channel->Quick->Sample );
	else if( Channel->Sample3D )
		AIL_resume_3D_sample( Channel->Sample3D );
	unguard;
}

//
// The name of the MP3 file a sound's music is decompressed to: the last
// part of Name after its dots, plus ".mp3", in the MP3 directory.
//
void UMilesAudioSubsystem::Mp3Name( char* Name, char* Result, const char* Unused )
{
	guard(UMilesAudioSubsystem::Mp3Name);
	strcpy( Result, *GSys->MP3Path );
	strcat( Result, "\\" );
	char* Last;
	do
	{
		Last = Name;
		while( *Name!='.' && *Name )
			Name++;
		if( *Name=='.' )
			Name++;
	}
	while( *Name );
	char* End = Result + strlen( Result );
	while( *Last )
		*End++ = *Last++;
	*End = 0;
	strcat( Result, ".mp3" );
	char Temp[256];
	char* Src  = Result;
	char* Dest = Temp;
	while( *Src )
		*Dest++ = *Src++;
	*Dest = 0;
	unguard;
}

// The byte offset of a time in milliseconds in a 3D sample (16-bit data).
#define SAMPLE_BYTES(S,Ms)	((DWORD)(appRound( AIL_3D_sample_playback_rate(S) * (FLOAT)(Ms) * 0.001f )*2))

// The last byte offset a 3D sample can start at.
#define SAMPLE_LAST(S)		((DWORD)(AIL_3D_sample_length(S)-8))

//
// Plays a sample on a free channel: as a stream, a 3D sample or a 2D
// quick-API sound with optional filters, starting where the sound would be
// by now.
//
Voice* UMilesAudioSubsystem::StartSample( INT Index, Sample* S, FLOAT Volume, INT Pan, FPlayingSound* Playing, FVector Location, FVector Velocity, FLOAT Pitch, FLOAT LowPass, FLOAT HighPass )
{
	guard(UMilesAudioSubsystem::StartSample);
	Voice* Channel = NULL;
	if( Playing->Channel )
		GError->Logf( TEXT("Miles: Channel Warning") );

	// Find a free channel.
	for( INT i=0; i<Channels; i++ )
	{
		if( Voices[i].Free )
		{
			Channel = &Voices[i];
			break;
		}
	}
	if( !Channel )
	{
		debugf( TEXT("Miles: Can't allocate voice for sample: %s"), Playing->Sound->GetName() );
		return NULL;
	}

	DecompressSample( S );
	bool Loop = S->Looping || (Playing->Id & 14)==SLOT_Ambient*2;
	INT Offset = appRound( (LastTime - Playing->StartTime) * 1000.0 );
	if( S->IsStream )
	{
		// Music streamed from its MP3 file.
		Channel->IsStream = 1;
		Channel->Stream = AIL_open_stream( DigitalDriver, (char*)S->PlayData, 0 );
		if( !Channel->Stream )
		{
			LastMilesError();
			debugf( TEXT("Miles: Can't play music [%s]"), Playing->Sound->GetFullName() );
			return NULL;
		}
		S->Rate = AIL_stream_playback_rate( Channel->Stream );
		if( Loop )
			AIL_set_stream_loop_count( Channel->Stream, 0 );
		AIL_set_stream_ms_position( Channel->Stream, Offset );
		AIL_pause_stream( Channel->Stream, 0 );
	}
	else
	{
		if( !S->PlayData || !S->PlaySize )
		{
			LastMilesError();
			debugf( TEXT("Miles: Can't play NULL sample [%s]"), Playing->Sound->GetFullName() );
			return NULL;
		}
		Channel->IsStream = 0;

		// Filtered sounds play in 2D.
		Playing->Is3D = Provider3D!=0;
		if( LowPass!=0.f && LowPassFilter )
			Playing->Is3D = 0;
		if( HighPass!=0.f && HighPassFilter )
			Playing->Is3D = 0;

		if( Playing->Is3D )
		{
			if( !AIL_set_3D_sample_file( Channel->Sample3D, S->PlayData ) )
			{
				// Keep the bad file for a look.
				if( S->PlayData )
				{
					FILE* F = fopen( "testwav.wav", "wb" );
					fwrite( S->PlayData, S->PlaySize, 1, F );
					fclose( F );
				}
				LastMilesError();
				debugf( TEXT("Miles: can't AIL_set_3D_sample_file: %s"), Playing->Sound->GetFullName() );
				return NULL;
			}
			if( Loop )
			{
				AIL_set_3D_sample_loop_count( Channel->Sample3D, 0 );
				AIL_set_3D_sample_loop_block( Channel->Sample3D, S->LoopStart, S->LoopEnd );
			}

			// Start at the offset in bytes, but not past the end.
			AIL_set_3D_sample_offset( Channel->Sample3D, Min( SAMPLE_BYTES(Channel->Sample3D,Offset), SAMPLE_LAST(Channel->Sample3D) ) );
			AIL_resume_3D_sample( Channel->Sample3D );
		}
		else
		{
			Channel->Quick = AIL_quick_load_mem( S->PlayData, S->PlaySize );
			if( !Channel->Quick )
			{
				LastMilesError();
				debugf( TEXT("Miles: can't AIL_quick_load_mem(%s,%i)"), Playing->Sound->GetFullName(), S->PlaySize );
				return NULL;
			}
			AIL_quick_play( Channel->Quick, !S->Looping );
			AIL_quick_set_ms_position( Channel->Quick, Offset );
			if( LowPass!=0.f && LowPassFilter )
			{
				AIL_set_sample_processor( Channel->Quick->Sample, DP_FILTER, LowPassFilter );
				AIL_set_filter_sample_preference( Channel->Quick->Sample, "Lowpass Cutoff", &LowPass );
			}
			if( HighPass!=0.f && HighPassFilter )
			{
				AIL_set_sample_processor( Channel->Quick->Sample, DP_FILTER, HighPassFilter );
				AIL_set_filter_sample_preference( Channel->Quick->Sample, "Highpass Cutoff", &HighPass );
			}
		}
	}
	Playing->Rate = S->Rate;
	SetItVolume( Channel, Playing, Volume, Pan, Location, Velocity, Pitch );
	S->RefCount++;
	S->LastPlayed = MilesTime();
	Channel->Free = 0;
	return Channel;
	unguard;
}

//
// Makes a Miles sample of a sound's wave data: a copy of the data, ADPCM
// compressed if UseADPCM asks for it, and what its name and data tell about
// looping, music and dialog.
//
Sample* UMilesAudioSubsystem::LoadSample( USound* Sound )
{
	guard(UMilesAudioSubsystem::LoadSample);
	BYTE* Data = &Sound->Data(0);
	INT   Size = Sound->Data.Num();
	NumSamples++;
	Sample* S = new Sample( this );
	if( !S )
		GError->Logf( TEXT("Miles: Can't allocate sample") );
	S->RefCount		= 0;
	S->PlayData		= NULL;
	S->Rate			= 0;
	S->PlaySize		= Size;
	S->DataSize		= Size;
	S->Sound		= Sound;
	S->IsStream		= 0;
	S->IsDecoded	= 0;

	// Loop points of the sampler chunk are in samples; make them bytes.
	S->Looping = AIL_looping( Data, &S->LoopStart, &S->LoopEnd );
	MSSSOUNDINFO Info;
	if( S->Looping )
	{
		AIL_WAV_info( Data, &Info );
		INT BytesPerSample = Info.Bits/8 * Info.Channels;
		S->LoopStart *= BytesPerSample;
		S->LoopEnd   *= BytesPerSample;
	}
	S->Looping = S->Looping || appStrstr( appStrupr((char*)Sound->GetFullName()), "LOOPING" );
	S->Looping |= AIL_looping( Data );
	S->IsMusic  = appStrstr( appStrupr((char*)Sound->GetFullName()), "MUSIC" )!=NULL;
	S->IsDialog = appStrstr( appStrupr((char*)Sound->GetFullName()), "DIALOG" )!=NULL;

	if( AIL_file_type( Data, Size )==AILFILETYPE_PCM_WAV && UseADPCM )
	{
		AIL_WAV_info( Data, &Info );
		AIL_compress_ADPCM( &Info, &S->Data, &S->DataSize );
		if( !S->Data )
		{
			LastMilesError();
			GError->Logf( TEXT("Miles: error, can't compress sample [%s]"), Sound->GetFullName() );
		}
	}
	else
	{
		S->Data = AIL_mem_alloc_lock( Size );
		if( !S->Data )
		{
			LastMilesError();
			GError->Logf( TEXT("Miles: can't AIL_mem_alloc_lock sample") );
		}
		S->DataSize = Size;
		appMemcpy( S->Data, Data, Size );
	}
	SoundMem += S->DataSize;
	if( !S->Data )
	{
		LastMilesError();
		GError->Logf( TEXT("Miles: compressed_source NULL occures") );
	}
	return S;
	unguard;
}

UBOOL UMilesAudioSubsystem::UnloadSample( Sample* S )
{
	guard(UMilesAudioSubsystem::UnloadSample);
	if( !S )
	{
		debugf( TEXT("Miles: can't unload NULL sample") );
		return 0;
	}
	UnCacheSample( S );
	if( !S->Data )
	{
		debugf( TEXT("Miles: can't unload empty sample") );
		delete S;
	}
	else
	{
		AIL_mem_free_lock( S->Data );
		SoundMem -= S->DataSize;
		S->Data = NULL;
		delete S;
		NumSamples--;
	}
	return 0;
	unguard;
}

//
// Makes the data Miles plays from a sample's data: the data itself, PCM
// decoded from ADPCM (3D providers want PCM) or MP3, or the name of an MP3
// file to stream for anything else.
//
void UMilesAudioSubsystem::DecompressSample( Sample* S )
{
	guard(UMilesAudioSubSystem::DecompressSample);
	if( !S->PlayData )
	{
		MSSSOUNDINFO Info;
		switch( AIL_file_type( S->Data, S->DataSize ) )
		{
			case AILFILETYPE_PCM_WAV:
				S->PlayData = S->Data;
				S->PlaySize = S->DataSize;
				break;
			case AILFILETYPE_ADPCM_WAV:
				if( Provider3D )
				{
					AIL_WAV_info( S->Data, &Info );
					if( !AIL_decompress_ADPCM( &Info, &S->PlayData, &S->PlaySize ) )
					{
						LastMilesError();
						GError->Logf( TEXT("Miles: can't decompress ADPCM") );
					}
					SoundMem += S->PlaySize;
					S->IsStream  = 0;
					S->IsDecoded = 0;
				}
				else
				{
					S->PlayData  = S->Data;
					S->PlaySize  = S->DataSize;
					S->IsStream  = 0;
					S->IsDecoded = 0;
				}
				break;
			case AILFILETYPE_MPEG_L3_AUDIO:
				S->PlayData  = NULL;
				S->IsStream  = 0;
				S->IsDecoded = 1;
				if( !AIL_decompress_ASI( S->Data, S->DataSize, "boris.mp3", &S->PlayData, &S->PlaySize, NULL ) )
				{
					LastMilesError();
					GError->Logf( TEXT("Miles: mp3 fails") );
				}
				SoundMem += S->PlaySize;
				break;
			default:
			{
				char Name[256];
				Mp3Name( (char*)S->Sound->GetFullName(), Name, "MP3" );
				S->IsStream  = 1;
				S->IsDecoded = 0;
				S->PlaySize  = (DWORD)strlen( Name ) + 3;
				S->PlayData  = AIL_mem_alloc_lock( S->PlaySize );
				if( !S->PlayData )
				{
					LastMilesError();
					GError->Logf( TEXT("Miles: can't allocate MP3 name "), S->PlaySize );
				}
				SoundMem += S->PlaySize;
				strcpy( (char*)S->PlayData, Name );
				break;
			}
		}
		if( S->PlayData && S->PlaySize )
		{
			AIL_WAV_info( S->PlayData, &Info );
			S->Rate = Info.Rate;
		}
		else
		{
			LastMilesError();
			GError->Logf( TEXT("Miles: decompress NULL occures (length=%i)"), S->PlaySize );
		}
	}
	unguard;
}

//
// Frees what DecompressSample made, where it made a copy.
//
void UMilesAudioSubsystem::UnCacheSample( Sample* S )
{
	guard(UMilesAudioSubSystem::UnCacheSample);
	if( S->PlayData )
	{
		if( (Provider3D && UseADPCM) || S->IsDecoded || S->IsStream )
		{
			AIL_mem_free_lock( S->PlayData );
			SoundMem -= S->PlaySize;
		}
		S->PlayData = NULL;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	UAudioSubsystem interface.
-----------------------------------------------------------------------------*/

UBOOL UMilesAudioSubsystem::Init()
{
	guard(UMilesAudioSubsystem::Init);

	// Start Miles.
	guard(InitAudio);
	if( ParseParam( appCmdLine(), TEXT("no3dsound") ) )
		Use3DHardware = 0;
	OutputMode = AUDIO_16BIT;
	if( UseFilter )
		OutputMode |= AUDIO_COSINE;
	if( UseStereo )
		OutputMode |= AUDIO_STEREO;
	OutputMode |= AUDIO_2DAUDIO;
	if( !AudioInit( 22050, OutputMode, Latency ) )
		return 0;
	unguard;

	// Initialized!
	USound::Audio = this;
	Initialized = 1;
	SetVolumes();
	debugf( TEXT("Miles: Audio subsystem initialized.") );
	return 1;
	unguard;
}

void UMilesAudioSubsystem::SetViewport( UViewport* InViewport )
{
	guard(UMilesAudioSubsystem::SetViewport);
	if( InViewport )
		LastTime = InViewport->Actor->Level->TimeSeconds;

	// Stop playing sounds.
	AudioStopOutput();

	// Remember the viewport, and register every sound for it.
	if( Viewport!=InViewport )
	{
		Viewport = InViewport;
		if( Viewport )
			for( TObjectIterator<USound> SoundIt; SoundIt; ++SoundIt )
				RegisterSound( *SoundIt );
	}
	unguard;
}

UViewport* UMilesAudioSubsystem::GetViewport()
{
	guard(UMilesAudioSubsystem::GetViewport);
	return Viewport;
	unguard;
}

void UMilesAudioSubsystem::RegisterSound( USound* Sound )
{
	guard(UMilesAudioSubsystem::RegisterSound);
	if( !Sound->Handle )
	{
		// Set the handle to avoid reentrance.
		Sound->Handle = (void*)-1;

		// Load the data.
		Sound->Data.Load();
		check(Sound->Data.Num()>0);

		// Register the sound, and read its lip-sync data.
		guard(LoadSample);
		LoadSpeech( Sound );
		Sound->Handle = LoadSample( Sound );
		if( !Sound->Handle )
		{
			debugf( TEXT("Miles: error, invalid sound format") );
			GError->Logf( TEXT("Invalid sound format in %s"), Sound->GetFullName() );
		}
		unguardf(( TEXT("(%i)"), Sound->Data.Num() ));

		// Unload the data.
		Sound->Data.Unload();
	}
	unguard;
}

void UMilesAudioSubsystem::UnregisterSound( USound* Sound )
{
	guard(UMilesAudioSubsystem::UnregisterSound);
	check(Sound);
	if( Sound->Handle )
	{
		// Stop this sound.
		for( INT i=0; i<MAX_EFFECTS_CHANNELS; i++ )
			if( PlayingSounds[i].Sound==Sound )
				StopSound( i );

		// Unload this sound.
		UnloadSample( (Sample*)Sound->Handle );
		Sound->Handle = NULL;
	}
	unguard;
}

//
// Puts a sound on the play list, in the slot its id asks for or in the
// slot of the least important sound. Update starts it. Music fades in, and
// music already playing fades out; StartTime -1 means "now, less the
// actor's offset".
//
UBOOL UMilesAudioSubsystem::PlaySound( AActor* Actor, INT Id, USound* Sound, FVector Location, FLOAT Volume, FLOAT Radius, FLOAT Pitch, FLOAT StartTime )
{
	guard(UMilesAudioSubsystem::PlaySound);
	check(Radius);
	if( !Viewport || !Sound || Viewport->GetOuterUClient()->Engine->bFastForward || !Actor || Actor->bDeleteMe )
		return 0;
	Volume = Clamp( Volume, 0.f, 2.f );

	// Allocate a new slot if requested.
	if( (Id&14)==2*SLOT_None )
		Id = 16 * --FreeSlot;

	// Compute priority.
	FLOAT Priority = SoundPriority( Viewport, Location, Volume, Radius, Sound );

	// Music: only one piece plays; the others fade out.
	FLOAT Fade = 0.f, FadeRate = 0.f;
	if( GetSound(Sound) && GetSound(Sound)->IsMusic )
	{
		UBOOL Ambient = (Id&14)==SLOT_Ambient*2;
		for( INT i=0; i<Channels; i++ )
		{
			FPlayingSound& Playing = PlayingSounds[i];
			if( Playing.Id && Playing.Sound && Playing.Sound->Handle && ((Sample*)Playing.Sound->Handle)->IsMusic && Playing.FadeRate>=0.0 )
			{
				if( Sound==Playing.Sound )
					return 0;
				if( Ambient && ((Playing.Id&14)!=SLOT_Ambient*2 || Playing.Priority>Priority) )
					return 0;
				Playing.FadeRate = -1.f / Playing.FadeTime;
			}
		}
		if( !Ambient )
		{
			if( Actor->Level->Player )
				Actor->Level->Player->CurrentMusic = Sound;
			Fade = 1.f;
		}
		FadeRate = 1.f/3.f;
	}

	// Find the sound's own slot, or the least important one.
	INT   Index        = -1;
	FLOAT BestPriority = Priority;
	for( INT i=Channels-1; i>=0; i-- )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( (Playing.Id&~1)==(Id&~1) )
		{
			// Skip if not interruptable.
			if( Playing.Id&1 )
			{
				if( AudioStats )
					debugf( TEXT("WARNING: %s Cannot play sound %s using slot %d, because it was blocked by %s"), Actor ? Actor->GetName() : TEXT("UNKNOWN"), Sound==(USound*)-1 ? TEXT("NULL") : Sound->GetName(), (Id>>1)&7, Playing.Sound->GetName() );
				return 0;
			}

			// Stop the sound.
			Index = i;
			break;
		}
		else if( Playing.Priority<=BestPriority )
		{
			Index = i;
			BestPriority = Playing.Priority;
		}
	}

	// If no sound, or its priority is overruled, stop it.
	if( Index==-1 )
	{
		if( AudioStats )
			debugf( TEXT("WARNING: %s Cannot play sound %s using slot %d, because there are no free channels"), Actor ? Actor->GetName() : TEXT("UNKNOWN"), Sound==(USound*)-1 ? TEXT("NULL") : Sound->GetName(), (Id>>1)&7 );
		return 0;
	}

	// Put the sound on the play-list.
	StopSound( Index );
	if( Sound!=(USound*)-1 )
	{
		if( Viewport && Viewport->Actor && (Viewport->Actor->Level->UnHideFlag & 0x80) )
			debugf( TEXT("PLAY SOUND: Actor: %s Slot:%d ID:%d Volume:%.2f Radius:%.2f Pitch:%.2f Name:%s Time:%.2f"), Actor->GetName(), Index, Id, Volume, Radius, Pitch, Sound->GetName(), StartTime );
		if( StartTime==-1.f )
			StartTime = LastTime - Actor->StartTimeOffset;
		PlayingSounds[Index] = FPlayingSound( Actor, Id, Sound, Location, Volume, Radius, Pitch, Priority, StartTime, Fade, FadeRate, Actor->LowPass, Actor->HighPass );
	}
	return 1;

	unguard;
}

void UMilesAudioSubsystem::NoteDestroy( AActor* Actor )
{
	guard(UMilesAudioSubsystem::NoteDestroy);
	check(Actor);
	check(Actor->IsValid());

	// Stop referencing actor.
	for( INT i=0; i<Channels; i++ )
	{
		if( PlayingSounds[i].Actor==Actor )
		{
			if( (PlayingSounds[i].Id&14)==SLOT_Ambient*2 )
			{
				// Stop ambient sound when actor dies.
				StopSound( i );
			}
			else
			{
				// Unbind regular sounds from actors.
				if( !GIsEditor )
					Actor->GetLevel()->AudioTracker.RemoveAudio( PlayingSounds[i].Id );
				PlayingSounds[i].Actor = NULL;
			}
		}
	}

	unguard;
}

//
// Sets the room type of the zone the listener is in: the camera's zone for
// the game's player, the head's otherwise. Water has a room type of its own.
//
void UMilesAudioSubsystem::RenderAudioGeometry( FSceneNode* Frame )
{
	guard(UMilesAudioSubsystem::RenderAudioGeometry);
	INT  NewRoomType  = 0;
	FLOAT NewRoomLevel = 0.f;
	if( Viewport && Viewport->Actor )
	{
		AZoneInfo* Zone = (Viewport->Actor->IsA(ACTVE_PlayerPawn::StaticClass()) ? Cast<ACTVE_PlayerPawn>(Viewport->Actor)->CameraRegion : Viewport->Actor->HeadRegion).Zone;
		if( Zone->bWaterZone )
		{
			NewRoomLevel = 0.5f;
			NewRoomType  = 22;
		}
		else
		{
			NewRoomLevel = Zone->ZoneRoomFactor;
			NewRoomType  = Zone->ZoneRoomType;
			if( !NewRoomType )
				NewRoomLevel = 0.f;
		}
	}
	if( RoomType!=NewRoomType || RoomLevel!=NewRoomLevel )
	{
		RoomType  = NewRoomType;
		RoomLevel = NewRoomLevel;
		SetRoomType( NewRoomType );
	}
	unguard;
}

// Panning and volume ranges of the spatialisation.
#define AUDIO_MAXPAN	127
#define AUDIO_MIDPAN	64
#define AUDIO_SURPAN	128
#define AUDIO_MAXVOLUME	100

void UMilesAudioSubsystem::Update( FPointRegion Region, FCoords& Coords )
{
	guard(UMilesAudioSubsystem::Update);
	if( !Viewport || !Viewport->Actor )
		return;

	// Sounds pause while the game does.
	UBOOL Realtime = Viewport->IsRealtime() && Viewport->Actor->Level->Pauser==TEXT("");
	if( !GIsEditor )
	{
		if( Realtime )
		{
			if( Paused )
			{
				Paused = 0;
				AudioResumeOutput();
			}
		}
		else if( !Paused )
		{
			Paused = 1;
			AudioPauseOutput();
		}
	}

	// Time passes...
	FTime DeltaTime = Viewport->Actor->Level->TimeSeconds - LastTime;
	DeltaTime = Clamp( DeltaTime, 0.0, 1.0 );

	AActor* ViewActor = Viewport->Actor->ViewTarget ? Viewport->Actor->ViewTarget : Viewport->Actor;

	// The player's music: fade out any other music, and start it if it isn't
	// playing.
	ACTVE_PlayerPawn* Player = Cast<ACTVE_PlayerPawn>(Viewport->Actor);
	if( Player )
	{
		UBOOL Found = 0;
		for( INT i=0; i<Channels; i++ )
		{
			FPlayingSound& Playing = PlayingSounds[i];
			if( Playing.Id && Playing.Sound && Playing.Sound->Handle && ((Sample*)Playing.Sound->Handle)->IsMusic && (Playing.Id&14)!=SLOT_Ambient*2 )
			{
				if( Playing.Sound!=Player->CurrentMusic )
					Playing.FadeRate = -1.f / Playing.FadeTime;
				else
					Found = 1;
			}
		}
		if( Player->CurrentMusic && !Found )
			PlaySound( Player->myHUD, Player->myHUD->GetIndex()*16, Player->CurrentMusic, Player->myHUD->Location, 2.f, 1000000.f, 1.f, -1.f );
	}

	// See if any new ambient sounds need to be started.
	if( Realtime )
	{
		guard(StartAmbience);
		for( INT i=0; i<Viewport->Actor->XLevel->Actors.Num(); i++ )
		{
			AActor* Actor = Viewport->Actor->XLevel->Actors(i);
			if
			(	Actor
			&&	Actor->AmbientSound
			&&	Actor->SoundVolume>0
			&&	FDistSquared(ListenerLocation(Actor->AmbientSound),Actor->Location)<=Square(Actor->WorldSoundRadius()) )
			{
				INT Id = Actor->GetIndex()*16+SLOT_Ambient*2;
				INT j;
				for( j=0; j<Channels; j++ )
					if( PlayingSounds[j].Id==Id )
						break;
				if( j==Channels )
					PlaySound( Actor, Id, Actor->AmbientSound, Actor->Location, AmbientFactor*Actor->SoundVolume/255.0, Actor->WorldSoundRadius(), Actor->SoundPitch/64.0, -1.f );
			}
		}
		unguard;
	}

	// Update all playing ambient sounds.
	guard(UpdateAmbience);
	for( INT i=0; i<Channels; i++ )
	{
		FPlayingSound& Playing = PlayingSounds[i];
		if( (Playing.Id&14)==SLOT_Ambient*2 )
		{
			check(Playing.Actor);
			if
			(	FDistSquared(ListenerLocation(Playing.Sound),Playing.Actor->Location)>Square(Playing.Actor->WorldSoundRadius())
			||	Playing.Actor->AmbientSound!=Playing.Sound
			||	!Realtime
			||	(!UseReverb && ViewActor->eventUnderWaterSounds()!=Playing.Actor->Region.Zone->bWaterZone) )
			{
				// Ambient sound went out of range: fade it out first.
				if( Playing.Fade>0.0 )
					Playing.FadeRate = -1.f / Playing.FadeTime;
				else
					StopSound( i );
			}
			else
			{
				// Update basic sound properties.
				FLOAT Brightness = 2.0 * (AmbientFactor*Playing.Actor->SoundVolume/255.0);
				if( Playing.Actor->LightType!=LT_None )
				{
					FPlane Color;
					Brightness *= Playing.Actor->LightBrightness/255.0;
					Viewport->GetOuterUClient()->Engine->Render->GlobalLighting( (Viewport->Actor->ShowFlags & SHOW_PlayerCtrl)!=0, Playing.Actor, Brightness, Color );
				}
				Playing.Volume = Brightness;
				Playing.Radius = Playing.Actor->WorldSoundRadius();
				Playing.Pitch  = Playing.Actor->SoundPitch/64.0;
			}
		}
	}
	unguard;

	// Update all active sounds.
	guard(UpdateSounds);
	for( INT Index=0; Index<Channels; Index++ )
	{
		FPlayingSound& Playing = PlayingSounds[Index];
		if( Playing.Actor )
			check(Playing.Actor->IsValid());
		if( PlayingSounds[Index].Id==0 )
		{
			// Sound is not playing.
			continue;
		}
		else if( Playing.Channel && SampleFinished(Playing.Channel,&Playing) )
		{
			// Sound is finished.
			StopSound( Index );
		}
		else
		{
			Sample* S = GetSound( Playing.Sound );
			if( !S )
				continue;

			// Move the speaker's mouth.
			if( Playing.Sound->Speech.Words.Num>0 )
				UpdateSpeech( this, &Playing );

			// Update positioning from actor, if available.
			if( Playing.Actor )
			{
				Playing.Location = Playing.Actor->Location;
				Playing.Velocity = S->IsDialog ? FVector(0,0,0) : Playing.Actor->Velocity - ViewActor->Velocity;
			}

			// Update the priority.
			Playing.Priority = SoundPriority( Viewport, Playing.Location, Playing.Volume, Playing.Radius, Playing.Sound );

			// Compute the spatialization; music isn't positioned.
			FVector Location = S->IsMusic ? FVector(0,0,0) : Playing.Location.TransformPointBy( Coords );
			if( ReverseStereo )
				Location.X *= -1.f;
			FVector Velocity = Playing.Velocity.TransformVectorBy( Coords );
			FLOAT   PanAngle = appAtan2( Location.X, Abs(Location.Z) );

			// Despatialize sounds when you get real close to them.
			FLOAT CenterDist = 0.1*Playing.Radius;
			FLOAT Size       = Location.Size();
			if( Size<CenterDist )
				PanAngle *= Size / CenterDist;

			// Compute panning and volume.
			INT SoundPan = Clamp( (INT)(AUDIO_MAXPAN/2 + PanAngle*(AUDIO_MAXPAN*7/8.f)/PI), 0, AUDIO_MAXPAN );
			if( Location.Z<0.0 && UseSurround )
				SoundPan = AUDIO_MIDPAN | AUDIO_SURPAN;
			if( !UseSurround )
				Location.Z = fabs(Location.Z);
			if( !UseStereo )
			{
				SoundPan   = AUDIO_MIDPAN;
				Location.Y = 0;
				Location.X = 0;
			}
			FLOAT Attenuation = S->IsMusic ? 1.0 : Clamp(1.0-Size/Playing.Radius,0.0,1.0);
			FLOAT SoundVolume = Clamp( (INT)(Attenuation * Playing.Volume * (FLOAT)AUDIO_MAXVOLUME), 0, AUDIO_MAXVOLUME );

			// Fading music.
			if( Playing.FadeRate!=0.f )
			{
				Playing.Fade = Clamp( Playing.Fade + Playing.FadeRate*DeltaTime, 0.0, 1.0 );
				SoundVolume *= Playing.Fade;
				if( SoundVolume==0.0 )
				{
					StopSound( Index );
					continue;
				}
			}

			// Compute doppler shifting.
			FLOAT Doppler = 1.f;
			if( Playing.Actor )
			{
				FLOAT V = Playing.Velocity | (Playing.Location - ListenerLocation(Playing.Sound)).SafeNormal();
				Doppler = Clamp( 1.0 - V/DopplerSpeed, 0.5, 2.0 );
			}

			// Update the sound.
			if( Playing.Channel )
			{
				// Update an existing sound.
				guard(UpdateSample);
				UpdateSample( Playing.Channel, SoundVolume, SoundPan, &Playing, UnrealToMiles(Location), UnrealToMiles(Velocity), Doppler );
				Playing.Channel->Pan = SoundPan;
				unguard;
			}
			else
			{
				// Start this new sound; the level keeps a list of what plays.
				guard(StartSample);
				if( !Playing.Channel )
				{
					Playing.Channel = StartSample( Index, S, SoundVolume, SoundPan, &Playing, UnrealToMiles(Location), UnrealToMiles(Velocity), Doppler, Playing.LowPass, Playing.HighPass );
					if( !Playing.Channel )
						StopSound( Index );
					else if( (Playing.Id&14)!=SLOT_Ambient*2 && !GIsEditor && Playing.Actor )
						Viewport->Actor->GetLevel()->AudioTracker.AddAudio( Playing.Actor, Playing.Id, Playing.Sound->GetPathName(), Playing.Volume, Playing.Radius, Playing.Pitch, Playing.StartTime );
				}
				unguard;
			}
		}
	}
	unguard;

	// Once a second, free what was decoded for samples that haven't played
	// for a while.
	static INT LastCheck = 0;
	DOUBLE Now    = MilesTime();
	INT    Second = (INT)Now;
	if( LastCheck!=Second )
	{
		INT Count = 0;
		for( INT i=0; i<Handles.Num(); i++ )
		{
			Count++;
			Sample* S = (Sample*)Handles(i);
			if( !S->RefCount && S->PlayData && (DOUBLE)S->PlaySize/(S->Rate*2) + S->LastPlayed + 5.0 < Now )
				UnCacheSample( S );
		}
		if( Count!=NumSamples )
			GError->Logf( TEXT("Miles: CheckSample=%i, TotalSamples=%i"), Count, NumSamples );
		LastCheck = Second;
	}
	LastTime = Viewport->Actor->Level->TimeSeconds;
	unguard;
}

//
// Console commands: the master volume, the statistics, and the 3D
// providers by their ThreeDAudioProviders names.
//
UBOOL UMilesAudioSubsystem::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UMilesAudioSubsystem::Exec);
	const TCHAR* Str = Cmd;
	if( ParseCommand(&Cmd,TEXT("SetMasterVolume")) )
	{
		FLOAT Volume = appAtof(Cmd);
		Volume *= 0.5;
		SetMasterVolume( Volume );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("ASTAT")) )
	{
		if( ParseCommand(&Str,TEXT("Audio")) )
		{
			AudioStats ^= 1;
			return 1;
		}
		if( ParseCommand(&Str,TEXT("Detail")) )
		{
			DetailStats ^= 1;
			return 1;
		}
	}
	else if( ParseCommand(&Cmd,TEXT("GetSoundProviders")) )
	{
		char List[1024] = "";
		for( INT i=0; i<NumProviders; i++ )
		{
			char Name[256];
			ProviderEnumName( Providers[i].Name, Name );
			if( i )
				appStrcat( List, " " );
			appStrcat( List, Name );
		}
		Ar.Logf( List );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentSoundProvider")) )
	{
		FString Provider;
		GConfig->GetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("AudioProvider"), Provider );
		Ar.Logf( *Provider );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SetSoundProvider")) )
	{
		for( INT i=0; i<NumProviders; i++ )
		{
			char Name[256];
			ProviderEnumName( Providers[i].Name, Name );
			if( appStrcmp( Name, Cmd )==0 )
			{
				ConfigProvider = i;
				Use3DHardware  = i>0;
				PostEditChange();
				break;
			}
		}
		return 1;
	}
	return 0;
	unguard;
}

void UMilesAudioSubsystem::PostRender( FSceneNode* Frame )
{
	guard(UMilesAudioSubsystem::PostRender);
	Frame->Viewport->Canvas->Color = FColor(255,255,255);
	if( AudioStats )
	{
		Frame->Viewport->Canvas->CurX=0;
		Frame->Viewport->Canvas->CurY=16;
		Frame->Viewport->Canvas->WrappedPrintf
		(
			Frame->Viewport->Canvas->SmallFont,
			0, TEXT("GenericAudioSubsystem Statistics")
		);
		INT i;
		for ( i=0 ; i<Channels; i++)
		{
			if (PlayingSounds[i].Channel)
			{
				INT Factor;
				if (DetailStats)
					Factor = 16;
				else
					Factor = 8;

				// Current Sound.
				Frame->Viewport->Canvas->CurX=10;
				Frame->Viewport->Canvas->CurY=24 + Factor*i;
				Frame->Viewport->Canvas->WrappedPrintf
				( Frame->Viewport->Canvas->SmallFont, 0, TEXT("Channel %2i: [%s] %s"),
					i, PlayingSounds[i].Actor ? PlayingSounds[i].Actor->GetName() : TEXT("NONE"), PlayingSounds[i].Sound->GetFullName() );
			} else {
				INT Factor;
				if (DetailStats)
					Factor = 16;
				else
					Factor = 8;

				Frame->Viewport->Canvas->CurX=10;
				Frame->Viewport->Canvas->CurY=24 + Factor*i;
				if (i >= 10)
					Frame->Viewport->Canvas->WrappedPrintf
					( Frame->Viewport->Canvas->SmallFont, 0, TEXT("Channel %i: None"),
						i );
				else
					Frame->Viewport->Canvas->WrappedPrintf
					( Frame->Viewport->Canvas->SmallFont, 0, TEXT("Channel %i:  None"),
						i );

				if (DetailStats)
				{
					// Play meter.
					Frame->Viewport->Canvas->CurX=10;
					Frame->Viewport->Canvas->CurY=32 + Factor*i;
					Frame->Viewport->Canvas->WrappedPrintf
					( Frame->Viewport->Canvas->SmallFont, 0, TEXT("  [----------]") );
				}
			}
		}

		// The loaded samples, and how long the decoded ones stay.
		INT Factor = DetailStats ? 16 : 8;
		INT NumDecoded = 0, Total = 0, DecodedSize = 0, TotalSize = 0;
		DOUBLE Now = MilesTime();
		INT Line = 0;
		// VC6 keeps the channel loop's i in scope, and the original used it again here.
		for( i=0; i<Handles.Num(); i++ )
		{
			Sample* S = (Sample*)Handles(i);
			TotalSize += S->DataSize;
			Total++;
			if( S->PlayData )
			{
				DOUBLE Left = (DOUBLE)S->PlaySize/(S->Rate*2) + S->LastPlayed + 5.0 - Now;
				if( Left<0.0 )
					Left = 0;
				Frame->Viewport->Canvas->CurX=10;
				Frame->Viewport->Canvas->CurY=24 + (Channels+Line+1)*Factor;
				Frame->Viewport->Canvas->WrappedPrintf
				( Frame->Viewport->Canvas->SmallFont, 0, TEXT("Sample %s: %i kb unc, %i kb comp, %i sec.before.unload"),
					S->Sound->GetFullName(), S->PlaySize/1024, S->DataSize/1024, (INT)Left );
				DecodedSize += S->PlaySize;
				NumDecoded++;
				Line++;
			}
		}
		Frame->Viewport->Canvas->CurX=10;
		Frame->Viewport->Canvas->CurY=24 + (Channels+Line+2)*Factor;
		Frame->Viewport->Canvas->WrappedPrintf
		( Frame->Viewport->Canvas->SmallFont, 0, TEXT("Compressed: %ikb in %i samples, Uncompressed: %ikb in %i samples"),
			TotalSize/1024, Total, DecodedSize/1024, NumDecoded );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	UObject interface.
-----------------------------------------------------------------------------*/

//
// Keeps the configuration in range, and applies a changed 3D provider or
// reverb setting.
//
void UMilesAudioSubsystem::PostEditChange()
{
	guard(UMilesAudioSubsystem::PostEditChange);
	debugf( TEXT("PostEditChange: Master:%d Speech:%d SFX:%d Music:%d UseReverb:%d"), MasterVolume, SpeechVolume, SFXVolume, MusicVolume, UseReverb );

	// Validate configurable variables.
	OutputRate		= Clamp(OutputRate,(BYTE)0,(BYTE)1);
	Latency			= Clamp(Latency,10,250);
	Channels		= Clamp(Channels,4,MAX_EFFECTS_CHANNELS);
	DopplerSpeed	= Clamp(DopplerSpeed,1.f,100000.f);
	AmbientFactor	= Clamp(AmbientFactor,0.f,10.f);
	ConfigProvider	= Clamp(ConfigProvider,(BYTE)0,(BYTE)(MAX_3D_PROVIDERS-1));
	SetVolumes();

	if( ConfigProvider!=CurrentProvider || (Use3DHardware!=0)!=(Provider3D!=0) )
	{
		debugf( TEXT("CHANGE AUDIO: (%d:%d) (%d:%d)"), ConfigProvider, CurrentProvider, Use3DHardware, Provider3D!=0 );
		Change3DProvider( ConfigProvider );
		char Name[256];
		ProviderEnumName( Providers[ConfigProvider].Name, Name );
		GConfig->SetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("AudioProvider"), Name );
		GConfig->SetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("Use3DHardware"), Use3DHardware ? TEXT("True") : TEXT("False") );
	}
	if( (HasRoomTypes!=0)!=(UseReverb!=0) )
	{
		if( UseReverb && Provider3D )
			HasRoomTypes = UseReverb = AIL_3D_room_type( Provider3D )!=-1;
		else
			HasRoomTypes = UseReverb = 0;
		GConfig->SetString( TEXT("Miles.MilesAudioSubsystem"), TEXT("UseReverb"), UseReverb ? TEXT("True") : TEXT("False") );
	}
	unguard;
}

void UMilesAudioSubsystem::Destroy()
{
	guard(UMilesAudioSubsystem::Destroy);
	if( Initialized )
	{
		// Unhook.
		USound::Audio = NULL;

		// Shut down viewport.
		SetViewport( NULL );

		// Shutdown soundsystem.
		AudioShutdown();

		debugf( TEXT("Miles: Audio subsystem destroyed.") );
	}
	Super::Destroy();
	unguard;
}

void UMilesAudioSubsystem::ShutdownAfterError()
{
	guard(UMilesAudioSubsystem::ShutdownAfterError);
	LastMilesError();
	debugf( TEXT("Miles: Shutdown after error") );
	if( Initialized )
	{
		AudioShutdown();
		USound::Audio = NULL;
	}
	Super::ShutdownAfterError();
	unguard;
}
