/*=============================================================================
	CTVE_DialogInput.cpp: What makes the pawns of a level speak.
=============================================================================*/

#include "EnginePrivate.h"

IMPLEMENT_CLASS(ACTVE_DialogInput);

// Traces the dialogue; compiled out, arguments and all. The original's
// `(void)` still evaluated them, and InitDialog's reads Lines(0) when there
// are no lines: VC6 dropped that read as unused, newer compilers don't.
#define debugDialog(...)

/*-----------------------------------------------------------------------------
	ACTVE_DialogInput.
-----------------------------------------------------------------------------*/

//
// Look at every pawn and let it say what fits the situation. A bit of
// DLG_Flags is set when the pawn has no line for a situation.
//
void ACTVE_DialogInput::execDialogTick( FFrame& Stack, RESULT_DECL )
{
	guard(ACTVE_DialogInput::execDialogTick);

	P_GET_FLOAT(DeltaTime);
	P_FINISH;

	ACTVE_PlayerPawn* Player = XLevel->GetLevelInfo()->Player;
	if( Player && !Player->myHUD->eventIsLetterBoxOn() && (!Player->PlayerStart || !Player->PlayerStart->bNoAutoTriggerDialog) )
	{
		for( APawn* ThisPawn=XLevel->GetLevelInfo()->PawnList; ThisPawn; ThisPawn=ThisPawn->nextPawn )
		{
			ACTVE_Pawn* P = Cast<ACTVE_Pawn>( ThisPawn );
			if( P && !P->bIsPlayer && P->Speaker_Tag!=NAME_None )
			{
				// Only those that have been quiet for a moment, and that were seen lately.
				if
				(	XLevel->TimeSeconds - P->DLG_LastSpeakTime > 0.5
				&&	!P->bForceStasis
				&&	XLevel->TimeSeconds - XLevel->Model->Zones[P->Region.ZoneNumber].LastRenderTime < 5.0 )
				{
					FLOAT Dist = (Player->Location - P->Location).Size();
					if( Dist < 800.f )
					{
						debugDialog( TEXT("DIALOG INPUT - %s (health %i, was %i, flags %i): player %s is %f away, %f passed"), P, P->Health, P->DLG_OldHealth, P->DLG_Flags, Player, Dist, DeltaTime );
						FString Line;
						INT Flag = 0;
						debugDialog( TEXT("DIALOG INPUT - %s: obstruction %f, enemy %s, was %s"), P, P->ObstructionFactor, P->Enemy, P->DLG_OldEnemy );

						if( XLevel->GetLevelInfo()->bNoActionLevel )
							P->DLG_Flags |= ~0x4;

						if( !(P->DLG_Flags & 0x100) && PawnDied(P) )
						{
							Line = TEXT("DIE");
							Flag = 0x100;
						}
						else if( P->Health > 0 )
						{
							if( !(P->DLG_Flags & 0x80) && PawnHurt(P) )
							{
								if( appFrand() > 0.3 )
								{
									Line = TEXT("PAN");
									Flag = 0x80;
								}
								else P->eventPlayFoleySound( 15, 0.f, 0.f, 0.f );
							}
							else if( !(P->DLG_Flags & 0x200) && PawnFirstSeeEnemy(P) )
							{
								Line = TEXT("FSE");
								Flag = 0x200;
							}
							else if( !(P->DLG_Flags & 0x400) && PawnLoseEnemy(P) )
							{
								Line = TEXT("LSE");
								Flag = 0x400;
							}
							else if( !(P->DLG_Flags & 0x800) && PawnKilledPlayer(P) )
							{
								Line = TEXT("KIL");
								Flag = 0x800;
							}
							else if( !(P->DLG_Flags & 0x1000) && PawnFirstHearEnemy(P) )
							{
								Line = TEXT("FHE");
								Flag = 0x1000;
							}
							else if( !(P->DLG_Flags & 0x2000) && PawnGivePlayerItem(P) )
							{
								Line = TEXT("GPI");
								Flag = 0x2000;
							}
							else if( P->DLG_LastAttemptedSpeakTime==0.f || (FLOAT)(P->DLG_LastAttemptedSpeakTime+4.f)<GetLevel()->TimeSeconds )
							{
								if( PawnLeadPlayer(P) )
								{
									if( !(P->DLG_Flags & 0x1) && Dist<300.f && (P->DLG_LastSpeakTime==0.f || (Line.Len()==0 && GetLevel()->TimeSeconds-P->DLG_LastSpeakTime>4.0 && appFrand()*4.f<DeltaTime)) )
									{
										Line = TEXT("LED");
										Flag = 0x1;
									}
								}
								else if( PawnSurrenderOrPray(P) )
								{
									if( !(P->DLG_Flags & 0x2) && Dist<300.f && (P->DLG_LastSpeakTime==0.f || (Line.Len()==0 && GetLevel()->TimeSeconds-P->DLG_LastSpeakTime>4.0 && appFrand()*4.f<DeltaTime)) )
									{
										Line = TEXT("SUR");
										Flag = 0x2;
									}
								}
								else if( !(P->DLG_Flags & 0x4) && PawnTalkToPlayer(P) )
								{
									Line = TEXT("TTP");
									Flag = 0x4;
								}
								else if( !XLevel->GetLevelInfo()->bNoActionLevel )
								{
									if( Line.Len()==0 && (P->DLG_LastSpeakTime==0.f || GetLevel()->TimeSeconds-P->DLG_LastSpeakTime>15.0) )
									{
										FLOAT Chance = 15.f;
										if( P->Dialogue_Tag != NAME_None )
											Chance = 5.f;
										if( appFrand()*Chance<DeltaTime && !(P->DLG_Flags & 0x8) && PawnAmbient(P) )
										{
											Line = TEXT("AMB");
											Flag = 0x8;
										}
									}
									if( Line.Len()==0 && (P->DLG_LastSpeakTime==0.f || GetLevel()->TimeSeconds-P->DLG_LastSpeakTime>4.0) && appFrand()*4.f<DeltaTime )
									{
										if( !(P->DLG_Flags & 0x10) && PawnBattleCry(P) )
										{
											Line = TEXT("BAT");
											Flag = 0x10;
										}
										else if( !(P->DLG_Flags & 0x20) && PawnInterrogate(P) )
										{
											Line = TEXT("INT");
											Flag = 0x20;
										}
									}
									if( Line.Len()==0 && (P->DLG_LastSpeakTime==0.f || GetLevel()->TimeSeconds-P->DLG_LastSpeakTime>5.0) && appFrand()*5.f<DeltaTime && !(P->DLG_Flags & 0x40) && PawnAmbient(P) )
									{
										Line = TEXT("REP");
										Flag = 0x40;
									}
								}
							}
						}

						debugDialog( TEXT("DIALOG INPUT - %s may say '%s' (%i, flag %i)"), P, *Line, Line.Len(), Flag );

						guard(PlayLine);
						debugDialog( TEXT("DIALOG INPUT - '%s', %i, %i"), *Line, Line.Len(), Flag );
						if( Line.Len() > 0 )
						{
							UBOOL bDone = 0;
							if( (1.2f - P->ObstructionFactor)*800.f>Dist || PawnSeesPlayer(P) )
							{
								FString Field;
								if( GetLevel()->Dialog.MakeField( Field, P, Line, NAME_None, NAME_None, TEXT("") ) > 3 )
								{
									INT LineNum;
									INT Count = GetLevel()->Dialog.FindBestDialogLine( LineNum, P, Field, NAME_None, 1 );
									if( LineNum >= 0 )
									{
										// Don't talk to the player over somebody else, or twice the same.
										if( Flag == 0x4 )
										{
											FName Type = XLevel->GetLevelInfo()->CurrentLineType;
											if
											(	GetLevel()->Dialog.IsTypePlaying(TEXT("TTP"))
											||	Type==FName(TEXT("HAL"))
											||	Type==FName(TEXT("HOP"))
											||	Type==FName(TEXT("HBO"))
											||	Type==FName(TEXT("HCL"))
											||	(P->DLG_LastSpokenTTP!=INDEX_NONE && (P->DLG_LastSpokenTTP==LineNum || !GetLevel()->Dialog.IsShortLine(LineNum))) )
											{
												LineNum = INDEX_NONE;
												bDone = 1;
												P->DLG_LastAttemptedSpeakTime = GetLevel()->TimeSeconds - 4.0 + 1.0;
											}
										}
										if( LineNum >= 0 )
										{
											GetLevel()->Dialog.StartLine( P, LineNum, INDEX_NONE, 0 );
											P->DLG_LastSpeakTime = GetLevel()->TimeSeconds;
											P->DLG_LastSpokenLine = LineNum;
											if( Flag == 0x4 )
												P->DLG_LastSpokenTTP = LineNum;
											bDone = 1;
										}
									}
									else if( Count == 0 )
										P->DLG_Flags |= Flag;
								}
							}
							if( !bDone && !(P->DLG_Flags & Flag) )
								P->DLG_LastAttemptedSpeakTime = GetLevel()->TimeSeconds;
						}
						unguard;
					}
				}
				P->DLG_OldHealth  = P->Health;
				P->DLG_OldEnemy   = P->Enemy;
				P->DLG_OldCommand = P->DLG_Command;
			}
		}
	}
	unguard;
}

bool ACTVE_DialogInput::PawnHurt( ACTVE_Pawn* Pawn )
{
	if( Pawn->Health>0 && Pawn->Health<Pawn->DLG_OldHealth )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnDied( ACTVE_Pawn* Pawn )
{
	if( Pawn->Health<=0 && Pawn->DLG_OldHealth>0 )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnAmbient( ACTVE_Pawn* Pawn )
{
	if( Pawn->Enemy && Pawn->Enemy->Health>0 && (!Pawn->bFriend || Pawn->Enemy->Enemy==Pawn) )
		return false;
	return true;
}

bool ACTVE_DialogInput::PawnFirstSeeEnemy( ACTVE_Pawn* Pawn )
{
	if
	(	Pawn->Enemy
	&&	Pawn->DLG_OldEnemy!=Pawn->Enemy
	&&	Pawn->Enemy->Health>0
	&&	Cast<APawn>(Pawn)->eventIsActorAnEnemy(Pawn->Enemy)
	&&	(!Pawn->Enemy->bIsPlayer || !Pawn->bFriend) )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnFirstHearEnemy( ACTVE_Pawn* Pawn )
{
	if( Pawn->DLG_Command==TEXT("FHE") && Pawn->DLG_OldCommand!=TEXT("FHE") )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnBattleCry( ACTVE_Pawn* Pawn )
{
	if( Pawn->bIsAttacking && Pawn->Enemy && Pawn->Enemy->Health>0 && !Pawn->bFriend )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnLoseEnemy( ACTVE_Pawn* Pawn )
{
	if
	(	!Pawn->Enemy
	&&	Pawn->DLG_OldEnemy
	&&	Pawn->DLG_OldEnemy->Health>0
	&&	(!Pawn->DLG_OldEnemy->bIsPlayer || !Pawn->bFriend) )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnLeadPlayer( ACTVE_Pawn* Pawn )
{
	ACTVE_PlayerPawn* Player = XLevel->GetLevelInfo()->Player;
	if( Pawn->bIsLeading && Player && Player->Health>0 )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnSurrenderOrPray( ACTVE_Pawn* Pawn )
{
	return eventPawnSurrenderOrPray(Pawn) ? true : false;
}

//
// Near the player and facing each other, with the player not just running by.
//
bool ACTVE_DialogInput::PawnTalkToPlayer( ACTVE_Pawn* Pawn )
{
	ACTVE_PlayerPawn* Player = XLevel->GetLevelInfo()->Player;
	if( !Pawn->Enemy && Player && Player->Health>0 )
	{
		FVector Dir = Pawn->Location - Player->Location;
		FLOAT Dist = Dir.Size();
		if( Dist<=200.f && Player->Velocity.Size()<=200.f )
		{
			debugDialog( TEXT("DIALOG INPUT - %s is near the player, command '%s'"), Pawn, *Pawn->DLG_Command );
			Dir = Dir / Dist;
			FLOAT Facing = (GMath.UnitCoords / Pawn->Rotation).XAxis | Dir;
			if( XLevel->GetLevelInfo()->bNoActionLevel )
			{
				FVector PlayerX = (GMath.UnitCoords / Player->Rotation).XAxis;
				FLOAT PlayerFacing = PlayerX | Dir;
				if( PlayerFacing>=0.7 && (Facing<-0.7 || (Dist<75.f && Facing<0.7)) )
					return true;
			}
			else if( Facing<-0.7 || (Dist<75.f && Facing<-0.3) )
				return true;
		}
	}
	return false;
}

bool ACTVE_DialogInput::PawnGivePlayerItem( ACTVE_Pawn* Pawn )
{
	if( Pawn->DLG_Command==TEXT("GPI") && Pawn->DLG_OldCommand!=TEXT("GPI") )
		return true;
	return false;
}

bool ACTVE_DialogInput::PawnKilledPlayer( ACTVE_Pawn* Pawn )
{
	if
	(	Pawn->DLG_OldCommand!=TEXT("KIL")
	&&	XLevel->GetLevelInfo()->Player->Health<=0
	&&	Pawn==XLevel->GetLevelInfo()->Player->Enemy
	&&	!Pawn->bFriend )
	{
		Pawn->DLG_Command = TEXT("KIL");
		return true;
	}
	return false;
}

bool ACTVE_DialogInput::PawnInterrogate( ACTVE_Pawn* Pawn )
{
	FName Interrogate( TEXT("InterrogateBajoran") );
	return Pawn->AnimSequence==Interrogate ? true : false;
}

bool ACTVE_DialogInput::PawnSeesPlayer( ACTVE_Pawn* Pawn )
{
	if( Pawn->TestCanSeeMe( XLevel->GetLevelInfo()->Player ) )
		return true;
	return false;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
