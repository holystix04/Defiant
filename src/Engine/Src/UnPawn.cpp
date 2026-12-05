/*=============================================================================
	UnPawn.cpp: The natives of pawns, and how they find their way.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"

IMPLEMENT_CLASS(APawn);
IMPLEMENT_CLASS(APlayerPawn);

// Latent actions.
enum EAIFunctions
{
	AI_PollMoveTo         = 501,
	AI_PollMoveToward     = 503,
	AI_PollStrafeTo       = 505,
	AI_PollStrafeFacing   = 507,
	AI_PollTurnTo         = 509,
	AI_PollTurnToward     = 511,
	AI_PollWaitForLanding = 528,
};

/*-----------------------------------------------------------------------------
	Script tracing.
-----------------------------------------------------------------------------*/

// When the native being run was called, if its object is being traced.
static DOUBLE GExecTime;

// Ends the parameters. Times the native from here.
#undef  P_FINISH
#define P_FINISH \
	Stack.Code++; \
	if( GetFlags() & RF_DebugScript ) \
		GExecTime = appSeconds();

// Logs a native and what it returns.
#define DEBUG_EXEC(func,ret) \
	if( GetFlags() & RF_DebugScript ) \
		debugs( 0, TEXT("** [%.2f][%d] EXEC : %s - %s - %s (%s)"), (appSeconds()-GExecTime)*1000.0, (INT)GTicks, GetName(), *GetStateName(), TEXT(#func), ret );

/*-----------------------------------------------------------------------------
	Natives of menus.
-----------------------------------------------------------------------------*/

void AActor::execGetNextInt( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetNextInt);
	P_GET_STR(ClassName);
	P_GET_INT(CurrentInt);
	P_FINISH;

	UClass* TempClass = FindObjectChecked<UClass>( ANY_PACKAGE, *ClassName );
	TArray<FRegistryObjectInfo> List;
	GetRegistryObjects( List, UClass::StaticClass(), TempClass, 0 );
	*(FString*)Result = (CurrentInt<List.Num()) ? List(CurrentInt).Object : TEXT("");
	unguard;
}

void AActor::execGetNextIntDesc( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetNextIntDesc);
	P_GET_STR(ClassName);
	P_GET_INT(CurrentInt);
	P_GET_STR_REF(EntryName);
	P_GET_STR_REF(Description);
	P_FINISH;

	UClass* TempClass = FindObjectChecked<UClass>( ANY_PACKAGE, *ClassName );
	TArray<FRegistryObjectInfo> List;
	GetRegistryObjects( List, UClass::StaticClass(), TempClass, 0 );
	*EntryName   = (CurrentInt<List.Num()) ? List(CurrentInt).Object : TEXT("");
	*Description = (CurrentInt<List.Num()) ? List(CurrentInt).Description : TEXT("");
	unguard;
}

void APlayerPawn::execUpdateURL( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execUpdateURL);
	P_GET_STR(NewOption);
	P_GET_STR(NewValue);
	P_GET_UBOOL(bSaveDefault);
	P_FINISH;

	UGameEngine* GameEngine = CastChecked<UGameEngine>( GetLevel()->Engine );
	GameEngine->LastURL.AddOption( *(NewOption + TEXT("=") + NewValue) );
	if( bSaveDefault )
		GameEngine->LastURL.SaveURLConfig( TEXT("DefaultPlayer"), *NewOption, TEXT("User") );
	unguard;
}

void APlayerPawn::execGetDefaultURL( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execGetDefaultURL);
	P_GET_STR(Option);
	P_FINISH;

	FURL URL;
	URL.LoadURLConfig( TEXT("DefaultPlayer"), TEXT("User") );
	*(FString*)Result = FString( URL.GetOption(*(Option + FString(TEXT("="))), TEXT("")) );
	unguard;
}

void AActor::execGetURLMap( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetURLMap);
	P_FINISH;

	*(FString*)Result = ((UGameEngine*)GetLevel()->Engine)->LastURL.Map;
	unguard;
}

// Finds the skin after (Dir 1), before (-1) or with (0) a name.
void AActor::execGetNextSkin( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetNextSkin);
	P_GET_STR(Prefix);
	P_GET_STR(CurrentSkin);
	P_GET_INT(Dir);
	P_GET_STR_REF(SkinName);
	P_GET_STR_REF(SkinDesc);
	P_FINISH;

	TArray<FRegistryObjectInfo> List;
	GetRegistryObjects( List, UTexture::StaticClass(), NULL, 0 );

	INT UseSkin = -1;
	INT FirstSkin = -1;
	INT PrevSkin = -1;
	INT UseNext = 0;
	INT n = appStrlen( *Prefix );
	for( INT i=0; i<List.Num(); i++ )
	{
		if( appStrnicmp(*List(i).Object, *Prefix, n) == 0 )
		{
			if( UseNext )
			{
				UseSkin = i;
				UseNext = 0;
				break;
			}
			if( FirstSkin == -1 )
				FirstSkin = i;
			if( appStricmp(*List(i).Object, *CurrentSkin) == 0 )
			{
				if( Dir == -1 )
				{
					UseSkin = PrevSkin;
					break;
				}
				else if( Dir == 0 )
				{
					UseSkin = i;
					break;
				}
				else
				{
					UseNext = 1;
				}
			}
			PrevSkin = i;
		}
	}

	// Wrap around.
	if( UseNext )
		UseSkin = FirstSkin;
	if( UseSkin == -1 )
		UseSkin = PrevSkin;

	if( UseSkin >= 0 && UseSkin < List.Num() )
	{
		*SkinName = List(UseSkin).Object;
		*SkinDesc = List(UseSkin).Description;
	}
	else
	{
		*SkinName = TEXT("");
		*SkinDesc = TEXT("");
	}
	unguard;
}

void APlayerPawn::execGetEntryLevel( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execGetEntryLevel);
	P_FINISH;

	check(XLevel);
	check(XLevel->Engine);
	check((UGameEngine*)(XLevel->Engine));
	check(((UGameEngine*)(XLevel->Engine))->GEntry);
	*(ALevelInfo**)Result = ((UGameEngine*)(XLevel->Engine))->GEntry->GetLevelInfo();
	unguard;
}

void APlayerPawn::execResetKeyboard( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execResetKeyboard);
	P_FINISH;

	UViewport* Viewport = Cast<UViewport>(Player);
	if( Viewport && Viewport->Input )
		ResetConfig( Viewport->Input->GetClass() );
	unguard;
}

void APawn::execFindBestInventoryPath( FFrame& Stack, RESULT_DECL )
{
	guard(APawn::execFindBestInventoryPath);
	P_GET_FLOAT_REF(Weight);
	P_GET_UBOOL(bPredictRespawns);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	AActor* bestPath = NULL;
	AActor* newPath;
	FLOAT BestWeight = findPathTowardBestInventory( newPath, 1, *Weight, bPredictRespawns );
	if( BestWeight > *Weight )
	{
		bestPath = newPath;
		*Weight = BestWeight;
		SpecialPause = 0.f;
		bShootSpecial = 0;
		if( bestPath && bestPath->IsProbing(NAME_SpecialHandling) )
			HandleSpecial( bestPath );
		if( bestPath == SpecialGoal )
			SpecialGoal = NULL;
	}
	unclock(GetLevel()->FindPathCycles);

	*(AActor**)Result = bestPath;
	DEBUG_EXEC(execFindBestInventoryPath,bestPath ? bestPath->GetName() : TEXT("NONE"));
	unguard;
}

// Finds the map after (Dir 1) or before (-1) a name.
void AActor::execGetMapName( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::execGetMapName);
	P_GET_STR(Prefix);
	P_GET_STR(MapName);
	P_GET_INT(Dir);
	P_FINISH;

	*(FString*)Result = TEXT("");
	TCHAR Wildcard[256];
	TArray<FString> MapNames;
	appSprintf( Wildcard, TEXT("*.%s"), *FURL::DefaultMapExt );
	for( INT i=0; i<GSys->Paths.Num(); i++ )
	{
		if( appStrstr( *GSys->Paths(i), Wildcard ) )
		{
			TCHAR Tmp[256]=TEXT("");
			appStrcat( Tmp, *GSys->Paths(i) );
			*appStrstr( Tmp, Wildcard )=0;
			appStrcat( Tmp, *Prefix );
			appStrcat( Tmp, Wildcard );
			TArray<FString> TheseNames = GFileManager->FindFiles(Tmp,1,0);
			for( INT i=0; i<TheseNames.Num(); i++ )
			{
				INT j;
				for( j=0; j<MapNames.Num(); j++ )
					if( appStricmp(*MapNames(j),*TheseNames(i))==0 )
						break;
				if( j==MapNames.Num() )
					new(MapNames)FString(TheseNames(i));
			}
		}
	}
	for( INT i=0; i<MapNames.Num(); i++ )
	{
		if( appStrcmp(*MapNames(i),*MapName)==0 )
		{
			INT Offset = i+Dir;
			if( Offset < 0 )
				Offset = MapNames.Num() - 1;
			else if( Offset >= MapNames.Num() )
				Offset = 0;
			*(FString*)Result = MapNames(Offset);
			return;
		}
	}
	if( MapNames.Num() > 0 )
		*(FString*)Result = MapNames(0);
	else
		*(FString*)Result = FString(TEXT(""));
	unguard;
}

void APlayerPawn::execConsoleCommand( FFrame& Stack, RESULT_DECL )
{
	guard(APlayerPawn::execConsoleCommand);
	P_GET_STR(Command);
	P_FINISH;

	*(FString*)Result = TEXT("");
	if( Player )
	{
		FStringOutputDevice StrOut;
		Player->Exec( *Command, StrOut );
		*(FString*)Result = *StrOut;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Natives of pawns.
-----------------------------------------------------------------------------*/

// Ends a sleep.
void APawn::execStopWaiting( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execStopWaiting);
	P_FINISH;

	if( GetStateFrame()->LatentAction == EPOLL_Sleep )
		LatentFloat = -1.f;
	unguardSlow;
}

// Whether an actor is in view, and not behind.
void APawn::execCanSee( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execCanSee);
	P_GET_ACTOR(Other);
	P_FINISH;

	*(DWORD*)Result = LineOfSightTo( Other, 1 );
	DEBUG_EXEC(execCanSee,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardSlow;
}

// Whether some player sees the actor.
void AActor::execPlayerCanSeeMe( FFrame& Stack, RESULT_DECL )
{
	guard(AActor::PlayerCanSeeMe);
	P_FINISH;

	INT seen = 0;
	INT NetMode = GetLevel()->GetLevelInfo()->NetMode;
	if( (NetMode == NM_Standalone)
		|| ((NetMode == NM_Client) && (bNetTemporary || (Role == ROLE_Authority))) )
	{
		for( INT i=0; i<GetLevel()->Engine->Client->Viewports.Num(); i++ )
			if( TestCanSeeMe( GetLevel()->Engine->Client->Viewports(i)->Actor ) )
			{
				seen = 1;
				break;
			}
	}
	else
	{
		for( APawn* next=GetLevel()->GetLevelInfo()->PawnList; next!=NULL; next=next->nextPawn )
			if( TestCanSeeMe( (APlayerPawn*)next ) )
			{
				seen = 1;
				break;
			}
	}
	*(DWORD*)Result = seen;
	DEBUG_EXEC(execPlayerCanSeeMe,seen ? TEXT("1") : TEXT("0"));
	unguard;
}

INT AActor::TestCanSeeMe( APlayerPawn* Viewer )
{
	guard(AActor::TestCanSeeMe);
	if( !Viewer )
		return 0;
	if( Viewer->ViewTarget == this )
		return 1;

	// The Collective's players look through a camera.
	ACTVE_PlayerPawn* PlayerPawn = Cast<ACTVE_PlayerPawn>( Viewer );
	if( PlayerPawn && PlayerPawn->Camera )
	{
		FCheckResult Hit(1.f);
		GetLevel()->SingleLineCheck( Hit, PlayerPawn->Camera, Location, PlayerPawn->OldCameraLocation, TRACE_VisBlocking );
		return Hit.Time == 1.0;
	}

	FLOAT distSq = (Location - Viewer->Location).SizeSquared();
	return ( (distSq < 100000.0 * (CollisionRadius + 3.6))
		&& (Viewer->bBehindView
			|| (Square(Viewer->ViewRotation.Vector() | (Location - Viewer->Location)) >= 0.25 * distSq))
		&& Viewer->LineOfSightTo(this) );
	unguard;
}

void ANavigationPoint::execdescribeSpec( FFrame& Stack, RESULT_DECL )
{
	guardSlow(ANavigationPoint::execdescribeSpec);
	P_GET_INT(iSpec);
	P_GET_ACTOR_REF(Start);
	P_GET_ACTOR_REF(End);
	P_GET_INT_REF(reachFlags);
	P_GET_INT_REF(distance);
	P_FINISH;

	FReachSpec spec = GetLevel()->ReachSpecs(iSpec);
	*Start          = spec.Start;
	*End            = spec.End;
	*reachFlags     = spec.reachFlags;
	*distance       = spec.distance;
	unguardSlow;
}

// Finds the pawn nearest to the line of fire.
void APawn::execPickTarget( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPickTarget);
	P_GET_FLOAT_REF(bestAim);
	P_GET_FLOAT_REF(bestDist);
	P_GET_VECTOR(FireDir);
	P_GET_VECTOR(projStart);
	P_FINISH;

	APawn* pick = NULL;
	for( APawn* next=GetLevel()->GetLevelInfo()->PawnList; next!=NULL; next=next->nextPawn )
	{
		if( (next != this) && (next->Health > 0) && next->bProjTarget
			&& (!PlayerReplicationInfo || !next->PlayerReplicationInfo
				|| !GetLevel()->GetLevelInfo()->Game->bTeamGame
				|| (PlayerReplicationInfo->Team != next->PlayerReplicationInfo->Team)) )
		{
			FLOAT newAim = FireDir | (next->Location - projStart);
			if( newAim > 0 )
			{
				FLOAT FireDist = (next->Location - projStart).SizeSquared();
				if( FireDist < 4000000.f )
				{
					FireDist = appSqrt(FireDist);
					newAim = newAim/FireDist;
					if( (newAim > *bestAim) && LineOfSightTo(next) )
					{
						pick = next;
						*bestAim = newAim;
						*bestDist = FireDist;
					}
				}
			}
		}
	}
	*(APawn**)Result = pick;
	DEBUG_EXEC(execPickTarget,pick ? pick->GetName() : TEXT("NONE"));
	unguardSlow;
}

// Finds the target nearest to the line of fire, other than a pawn.
void APawn::execPickAnyTarget( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPickAnyTarget);
	P_GET_FLOAT_REF(bestAim);
	P_GET_FLOAT_REF(bestDist);
	P_GET_VECTOR(FireDir);
	P_GET_VECTOR(projStart);
	P_FINISH;

	AActor* pick = NULL;
	for( INT iActor=0; iActor<GetLevel()->Actors.Num(); iActor++ )
		if( GetLevel()->Actors(iActor) )
		{
			AActor* next = GetLevel()->Actors(iActor);
			if( next->bProjTarget && !next->IsA(APawn::StaticClass()) )
			{
				FLOAT newAim = FireDir | (next->Location - projStart);
				if( newAim > 0 )
				{
					FLOAT FireDist = (next->Location - projStart).SizeSquared();
					if( FireDist < 4000000.f )
					{
						FireDist = appSqrt(FireDist);
						newAim = newAim/FireDist;
						if( (newAim > *bestAim) && LineOfSightTo(next) )
						{
							pick = next;
							*bestAim = newAim;
							*bestDist = FireDist;
						}
					}
				}
			}
		}
	*(AActor**)Result = pick;
	DEBUG_EXEC(execPickAnyTarget,pick ? pick->GetName() : TEXT("NONE"));
	unguardSlow;
}

void APawn::execAddPawn( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execAddPawn);
	P_FINISH;

	nextPawn = GetLevel()->GetLevelInfo()->PawnList;
	GetLevel()->GetLevelInfo()->PawnList = this;
	unguardSlow;
}

void APawn::execRemovePawn( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execRemovePawn);
	P_FINISH;

	APawn* next = GetLevel()->GetLevelInfo()->PawnList;
	if( next == this )
		GetLevel()->GetLevelInfo()->PawnList = next->nextPawn;
	else
	{
		while( next )
		{
			if( next->nextPawn == this )
			{
				next->nextPawn = nextPawn;
				break;
			}
			next = next->nextPawn;
		}
	}
	unguardSlow;
}

// Latent, until the pawn has landed.
void APawn::execWaitForLanding( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execWaitForLanding);
	P_FINISH;

	LatentFloat = 2.5;
	if( Physics == PHYS_Falling )
		GetStateFrame()->LatentAction = AI_PollWaitForLanding;
	unguardSlow;
}

void APawn::execPollWaitForLanding( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollWaitForLanding);
	if( Physics != PHYS_Falling )
	{
		GetStateFrame()->LatentAction = 0;
	}
	else
	{
		FLOAT DeltaSeconds = *(FLOAT*)Result;
		LatentFloat -= DeltaSeconds;
		if( LatentFloat < 0 )
			eventLongFall();
	}
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollWaitForLanding, execPollWaitForLanding);

void APawn::execPickWallAdjust( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPickWallAdjust);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	*(DWORD*)Result = PickWallAdjust();
	unclock(GetLevel()->FindPathCycles);
	DEBUG_EXEC(execPickWallAdjust,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardSlow;
}

// Pitches the view to where stairs lead.
void APawn::execFindStairRotation( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execFindStairRotation);
	P_GET_FLOAT(deltaTime);
	P_FINISH;

	if( deltaTime > 0.33 )
	{
		*(DWORD*)Result = ViewRotation.Pitch;
		return;
	}
	if( ViewRotation.Pitch > 32768 )
		ViewRotation.Pitch = (ViewRotation.Pitch & 65535) - 65536;

	FCheckResult Hit(1.f);
	FRotator LookRot = ViewRotation;
	LookRot.Pitch = 0;
	FVector Dir = LookRot.Vector();
	FVector EyeSpot = Location + FVector(0,0,BaseEyeHeight);
	FLOAT height = CollisionHeight + BaseEyeHeight;
	FVector CollisionSlice = FVector(CollisionRadius,CollisionRadius,1);

	GetLevel()->SingleLineCheck( Hit, this, EyeSpot + 2 * height * Dir, EyeSpot, TRACE_VisBlocking, CollisionSlice );
	FLOAT Dist = 2 * height * Hit.Time;
	INT stairRot = 0;
	if( Dist > 0.8 * height )
	{
		// The floor halfway.
		FVector Spot = EyeSpot + 0.5 * Dist * Dir;
		FLOAT Down = 3 * height;
		GetLevel()->SingleLineCheck( Hit, this, Spot - FVector(0,0,Down), Spot, TRACE_VisBlocking, CollisionSlice );
		if( Hit.Time < 1.0 )
		{
			FLOAT firstDown = Down * Hit.Time;
			if( firstDown < 0.7 * height - 6.0 )
			{
				// Up, or level.
				Spot = EyeSpot + Dist * Dir;
				GetLevel()->SingleLineCheck( Hit, this, Spot - FVector(0,0,Down), Spot, TRACE_VisBlocking, CollisionSlice );
				stairRot = ::Max( 0, ViewRotation.Pitch );
				if( Down * Hit.Time < firstDown - 10 )
					stairRot = 5400;
			}
			else if( firstDown > 0.7 * height + 6.0 )
			{
				// Down, or level.
				GetLevel()->SingleLineCheck( Hit, this, Location + 0.9*Dist*Dir, Location, TRACE_VisBlocking );
				if( Hit.Time == 1.0 )
				{
					Spot = EyeSpot + Dist * Dir;
					GetLevel()->SingleLineCheck( Hit, this, Spot - FVector(0,0,Down), Spot, TRACE_VisBlocking, CollisionSlice );
					stairRot = Min( 0, ViewRotation.Pitch );
					if( Down * Hit.Time > firstDown + 10 )
						stairRot = -5000;
				}
			}
		}
	}
	INT Diff = Abs( ViewRotation.Pitch - stairRot );
	if( Diff > 0 )
	{
		FLOAT RotRate = 8;
		if( Diff < 1000 )
			RotRate = 8000/Diff;
		RotRate = ::Min( 1.f, RotRate * deltaTime );
		stairRot = (INT)(FLOAT(ViewRotation.Pitch) * ( 1 - RotRate) + FLOAT(stairRot) * RotRate);
	}
	*(DWORD*)Result = stairRot;
	unguardSlow;
}

void APawn::execEAdjustJump( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execEAdjustJump);
	FVector Landing;
	FVector vel = Velocity;
	SuggestJumpVelocity( Destination, vel );
	P_FINISH;

	*(FVector*)Result = vel;
	DEBUG_EXEC(execEAdjustJump,TEXT("0"));
	unguardSlow;
}

void APawn::execpointReachable( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPointReachable);
	P_GET_VECTOR(point);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	*(DWORD*)Result = pointReachable( point );
	unclock(GetLevel()->FindPathCycles);
	DEBUG_EXEC(execpointReachable,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardSlow;
}

// Finds the next step of the way to a point.
void APawn::execFindPathTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execFindPathTo);
	P_GET_VECTOR(point);
	P_GET_INT_OPTX(bSinglePath, 0);
	P_GET_UBOOL_OPTX(bClearPaths, 1);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	AActor* bestPath = NULL;
	AActor* newPath;
	if( findPathTo( point, bSinglePath, newPath, bClearPaths ) )
		bestPath = newPath;
	SpecialPause = 0.f;
	bShootSpecial = 0;
	if( bestPath && bestPath->IsProbing(NAME_SpecialHandling) )
		HandleSpecial( bestPath );
	if( bestPath == SpecialGoal )
		SpecialGoal = NULL;
	unclock(GetLevel()->FindPathCycles);

	*(AActor**)Result = bestPath;
	DEBUG_EXEC(execFindPathTo,bestPath ? bestPath->GetName() : TEXT("NONE"));
	unguardSlow;
}

// Finds the next step of the way to an actor.
void APawn::execFindPathToward( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execFindPathToward);
	P_GET_ACTOR(goal);
	P_GET_INT_OPTX(bSinglePath, 0);
	P_GET_UBOOL_OPTX(bClearPaths, 1);
	P_FINISH;

	if( !goal )
	{
		*(AActor**)Result = NULL;
		return;
	}
	clock(GetLevel()->FindPathCycles);
	AActor* bestPath = NULL;
	AActor* newPath;
	if( findPathToward( goal, bSinglePath, newPath, bClearPaths ) )
		bestPath = newPath;
	SpecialPause = 0.f;
	bShootSpecial = 0;
	if( bestPath && bestPath->IsProbing(NAME_SpecialHandling) )
		HandleSpecial( bestPath );
	if( bestPath == SpecialGoal )
		SpecialGoal = NULL;
	unclock(GetLevel()->FindPathCycles);

	*(AActor**)Result = bestPath;
	DEBUG_EXEC(execFindPathToward,bestPath ? bestPath->GetName() : TEXT("NONE"));
	unguardSlow;
}

// Finds the next step of the way to somewhere.
void APawn::execFindRandomDest( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execFindPathTo);
	P_GET_UBOOL_OPTX(bClearPaths, 1);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	if( bClearPaths )
		clearPaths();
	ANavigationPoint* bestPath = NULL;
	AActor* newPath;
	if( findRandomDest( newPath ) )
		bestPath = (ANavigationPoint*)newPath;
	unclock(GetLevel()->FindPathCycles);

	*(ANavigationPoint**)Result = bestPath;
	DEBUG_EXEC(execFindRandomDest,bestPath ? bestPath->GetName() : TEXT("NONE"));
	unguardSlow;
}

void APawn::execClearPaths( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execClearPaths);
	P_FINISH;

	clock(GetLevel()->FindPathCycles);
	clearPaths();
	unclock(GetLevel()->FindPathCycles);
	DEBUG_EXEC(execClearPaths,TEXT("0"));
	unguardSlow;
}

void AActor::execMakeNoise( FFrame& Stack, RESULT_DECL )
{
	guardSlow(AActor::execMakeNoise);
	P_GET_FLOAT(Loudness);
	P_FINISH;
	unguardSlow;
}

void APawn::execLineOfSightTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execLineOfSightTo);
	P_GET_ACTOR(Other);
	P_FINISH;

	*(DWORD*)Result = LineOfSightTo( Other );
	DEBUG_EXEC(execLineOfSightTo,*(DWORD*)Result ? TEXT("1") : TEXT("0"));
	unguardSlow;
}

// Latent: goes straight to a point.
void APawn::execMoveTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execMoveTo);
	P_GET_VECTOR(dest);
	P_GET_FLOAT_OPTX(speed, 1.f);
	P_FINISH;

	FVector Move = dest - Location;
	MoveTarget = NULL;
	bReducedSpeed = 0;
	DesiredSpeed = ::Max( 0.f, Min(MaxDesiredSpeed, speed) );
	FLOAT MoveSize = Move.Size();
	setMoveTimer( MoveSize );
	GetStateFrame()->LatentAction = AI_PollMoveTo;
	Destination = dest;
	Focus = dest;
	rotateToward( Focus );
	moveToward( Destination );
	DEBUG_EXEC(execMoveTo,TEXT("0"));
	unguardSlow;
}

void APawn::execPollMoveTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollMoveTo);
	rotateToward( Focus );
	if( moveToward( Destination ) )
		GetStateFrame()->LatentAction = 0;
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollMoveTo, execPollMoveTo);

// Latent: goes straight to an actor.
void APawn::execMoveToward( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execMoveToward);
	P_GET_ACTOR(goal);
	P_GET_FLOAT_OPTX(speed, 1.f);
	P_FINISH;

	if( !goal )
		return;

	FVector Move = goal->Location - Location;
	bReducedSpeed = 0;
	DesiredSpeed = ::Max( 0.f, Min(MaxDesiredSpeed, speed) );
	if( goal->IsA(APawn::StaticClass()) )
		MoveTimer = 1.2f;
	else
	{
		FLOAT MoveSize = Move.Size();
		setMoveTimer( MoveSize );
	}
	MoveTarget = goal;
	Destination = MoveTarget->Location;
	Focus = Destination;
	GetStateFrame()->LatentAction = AI_PollMoveToward;
	rotateToward( Focus );
	moveToward( Destination );
	DEBUG_EXEC(execMoveToward,TEXT("0"));
	unguardSlow;
}

void APawn::execPollMoveToward( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollMoveToward);
	if( !MoveTarget )
	{
		GetStateFrame()->LatentAction = 0;
		return;
	}

	Destination = MoveTarget->Location;
	if( Physics==PHYS_Flying && MoveTarget->IsA(APawn::StaticClass()) )
		Destination.Z += 0.7 * MoveTarget->CollisionHeight;
	else if( Physics == PHYS_Spider )
		Destination = Destination - MoveTarget->CollisionRadius * Floor;

	Focus = Destination;
	rotateToward( Focus );
	FLOAT oldDesiredSpeed = DesiredSpeed;
	if( bAdvancedTactics && (Physics == PHYS_Walking) )
		eventAlterDestination();
	if( moveToward( Destination ) )
		GetStateFrame()->LatentAction = 0;
	if( bAdvancedTactics && (Physics == PHYS_Walking) )
		Destination = MoveTarget->Location;
	if( MoveTarget->IsA(APawn::StaticClass()) )
	{
		// Pawns move on: keep up, but not into the water.
		DesiredSpeed = oldDesiredSpeed;
		if( !bCanSwim && MoveTarget->Region.Zone->bWaterZone )
			MoveTimer = -1.f;
	}
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollMoveToward, execPollMoveToward);

// Latent: goes to one point while looking at another.
void APawn::execStrafeTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execStrafeTo);
	P_GET_VECTOR(Dest);
	P_GET_VECTOR(FocalPoint);
	P_FINISH;

	FVector Move = Dest - Location;
	MoveTarget = NULL;
	bReducedSpeed = 0;
	if( bIsPlayer )
		DesiredSpeed = MaxDesiredSpeed;
	else
		DesiredSpeed = 0.8 * MaxDesiredSpeed;
	FLOAT MoveSize = Move.Size();
	setMoveTimer( MoveSize );
	GetStateFrame()->LatentAction = AI_PollStrafeTo;
	Destination = Dest;
	Focus = FocalPoint;
	rotateToward( Focus );
	moveToward( Destination );
	DEBUG_EXEC(execStrafeTo,TEXT("0"));
	unguardSlow;
}

void APawn::execPollStrafeTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollStrafeTo);
	rotateToward( Focus );
	if( moveToward( Destination ) )
		GetStateFrame()->LatentAction = 0;
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollStrafeTo, execPollStrafeTo);

// Latent: goes to a point while looking at an actor.
void APawn::execStrafeFacing( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execStrafeFacing);
	P_GET_VECTOR(Dest)
	P_GET_ACTOR(goal);
	P_FINISH;

	if( !goal )
		return;

	FVector Move = Dest - Location;
	bReducedSpeed = 0;
	if( bIsPlayer )
		DesiredSpeed = MaxDesiredSpeed;
	else
		DesiredSpeed = 0.8 * MaxDesiredSpeed;
	FLOAT MoveSize = Move.Size();
	setMoveTimer( MoveSize );
	Destination = Dest;
	FaceTarget = goal;
	Focus = FaceTarget->Location;
	GetStateFrame()->LatentAction = AI_PollStrafeFacing;
	rotateToward( Focus );
	moveToward( Destination );
	DEBUG_EXEC(execStrafeFacing,TEXT("0"));
	unguardSlow;
}

void APawn::execPollStrafeFacing( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollStrafeFacing);
	if( !FaceTarget )
	{
		GetStateFrame()->LatentAction = 0;
		return;
	}
	Focus = FaceTarget->Location;
	FVector RealDest = Destination;
	rotateToward( Focus );
	if( bAdvancedTactics && (Physics == PHYS_Walking) )
		eventAlterDestination();
	if( moveToward( Destination ) )
		GetStateFrame()->LatentAction = 0;
	Destination = RealDest;
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollStrafeFacing, execPollStrafeFacing);

// Latent: turns to an actor.
void APawn::execTurnToward( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execTurnToward);
	P_GET_ACTOR(goal);
	P_FINISH;

	if( !goal )
		return;

	FaceTarget = goal;
	GetStateFrame()->LatentAction = AI_PollTurnToward;
	if( !bCanStrafe && ((Physics == PHYS_Flying) || (Physics == PHYS_Swimming)) )
		Acceleration = Rotation.Vector() * AccelRate;
	Focus = FaceTarget->Location;
	rotateToward( Focus );
	DEBUG_EXEC(execTurnToward,TEXT("0"));
	unguardSlow;
}

void APawn::execPollTurnToward( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollTurnToward);
	if( !FaceTarget )
	{
		GetStateFrame()->LatentAction = 0;
		return;
	}
	if( !bCanStrafe && (Physics==PHYS_Flying || Physics==PHYS_Swimming) )
		Acceleration = Rotation.Vector() * AccelRate;
	Focus = FaceTarget->Location;
	if( rotateToward( Focus ) )
		GetStateFrame()->LatentAction = 0;
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollTurnToward, execPollTurnToward);

// Latent: turns to a point.
void APawn::execTurnTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execTurnTo);
	P_GET_VECTOR(FocalPoint);
	P_FINISH;

	MoveTarget = NULL;
	GetStateFrame()->LatentAction = AI_PollTurnTo;
	Focus = FocalPoint;
	if( !bCanStrafe && ((Physics == PHYS_Flying) || (Physics == PHYS_Swimming)) )
		Acceleration = Rotation.Vector() * AccelRate;
	rotateToward( Focus );
	DEBUG_EXEC(execTurnTo,TEXT("0"));
	unguardSlow;
}

void APawn::execPollTurnTo( FFrame& Stack, RESULT_DECL )
{
	guardSlow(APawn::execPollTurnTo);
	if( !bCanStrafe && (Physics==PHYS_Flying || Physics==PHYS_Swimming) )
		Acceleration = Rotation.Vector() * AccelRate;
	if( rotateToward( Focus ) )
		GetStateFrame()->LatentAction = 0;
	unguardSlow;
}
IMPLEMENT_FUNCTION( APawn, AI_PollTurnTo, execPollTurnTo);

/*-----------------------------------------------------------------------------
	Moving and turning.
-----------------------------------------------------------------------------*/

// How long a move may take.
void APawn::setMoveTimer( FLOAT MoveSize )
{
	guard(APawn::setMoveTimer);
	FLOAT MaxSpeed = 200.f;
	if( Physics == PHYS_Walking )
		MaxSpeed = GroundSpeed;
	else if( Physics == PHYS_Falling )
		MaxSpeed = GroundSpeed;
	else if( Physics == PHYS_Flying )
		MaxSpeed = AirSpeed;
	else if( Physics == PHYS_Swimming )
		MaxSpeed = WaterSpeed;
	else if( Physics == PHYS_Spider )
		MaxSpeed = GroundSpeed;
	if( DesiredSpeed * MaxSpeed == 0.f )
		MoveTimer = 0.5;
	else
		MoveTimer = 1.0 + 1.3 * MoveSize/(DesiredSpeed * MaxSpeed);
	unguard;
}

// Wants to turn to a point; tells whether the pawn looks there.
INT APawn::rotateToward( const FVector& FocalPoint )
{
	guard(APawn::rotateToward);
	if( Physics == PHYS_Spider )
		return 1;

	FVector Direction = FocalPoint - Location;
	DesiredRotation = Direction.Rotation();
	DesiredRotation.Yaw = DesiredRotation.Yaw & 65535;
	if( (Physics == PHYS_Walking) && (!MoveTarget || !MoveTarget->IsA(APawn::StaticClass())) )
		DesiredRotation.Pitch = 0;

	// Only the yaw counts, which may be on either side of zero.
	INT success = (Abs(DesiredRotation.Yaw - (Rotation.Yaw & 65535)) < 2000);
	if( !success )
		success = (Abs(DesiredRotation.Yaw - (Rotation.Yaw & 65535)) > 63535);
	return success;
	unguard;
}

/*-----------------------------------------------------------------------------
	Seeing and hearing.
-----------------------------------------------------------------------------*/

// Whether nothing is in the way to an actor; with bShowSelf, also whether it
// would be noticed.
DWORD APawn::LineOfSightTo( AActor* Other, INT bShowSelf )
{
	guard(APawn::LineOfSightTo);
	if( !Other )
		return 0;
	if( Other == Enemy )
		bShowSelf = 0;
	if( bShowSelf )
		bLOSflag = !bLOSflag;

	FLOAT distSq = (Other->Location - Location).SizeSquared();
	FLOAT maxdistSq;
	if( bShowSelf )
	{
		if( Other->IsA(APawn::StaticClass()) )
		{
			maxdistSq = SightRadius * Min( 1.f, (FLOAT)((APawn*)Other)->Visibility * 0.0078125f );
			if( bIsPlayer )
				maxdistSq = Min( 16000000.f, maxdistSq * maxdistSq );
			else
				maxdistSq = Min( 12000000.f, maxdistSq * maxdistSq );
		}
		else
			maxdistSq = SightRadius * SightRadius;
		if( distSq > maxdistSq )
			return 0;

		// What is off to the side, or above or below, is harder to see.
		FVector SightDir = (Other->Location - Location).SafeNormal();
		Stimulus = (SightDir | Rotation.Vector()) - PeripheralVision;
		if( Stimulus > 0 )
			Stimulus = 0.8 * Stimulus + 0.2;
		else
			Stimulus = 0.17 * Stimulus + 0.2;
		if( Stimulus <= 0 )
			return 0;
		FLOAT heightMod = Abs(Other->Location.Z - Location.Z)/(::Max(1.f, Skill + 1));
		distSq += heightMod * heightMod;
		distSq = distSq/(Stimulus * Stimulus);
		if( distSq > maxdistSq )
			return 0;
		Stimulus = 1;
	}
	else
	{
		if( bIsPlayer )
		{
			if( Other->IsA(APawn::StaticClass()) )
			{
				maxdistSq = 5000 * Min( 1.f, (FLOAT)(((APawn*)Other)->Visibility + 16) * 0.015f );
				maxdistSq = Min( 25000000.f, maxdistSq * maxdistSq );
			}
			else
				maxdistSq = 16000000.f;
		}
		else if( Other->IsA(APawn::StaticClass()) )
		{
			maxdistSq = 4000 * Min( 1.f, (FLOAT)(((APawn*)Other)->Visibility + 16) * 0.015f );
			maxdistSq = Min( 16000000.f, maxdistSq * maxdistSq );
		}
		else
			maxdistSq = 9000000.f;
		if( distSq > maxdistSq )
			return 0;
	}

	FCheckResult Hit(1.f);
	FVector ViewPoint = Location;
	ViewPoint.Z += BaseEyeHeight;
	if( Other == Enemy )
	{
		GetLevel()->SingleLineCheck( Hit, this, Other->Location, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time == 1.0 )
		{
			LastSeeingPos = Location;
			LastSeenPos = Enemy->Location;
			return 1;
		}
		GetLevel()->SingleLineCheck( Hit, this, Other->Location, Location, TRACE_VisBlocking );
		if( Hit.Time == 1.0 )
		{
			LastSeeingPos = Location;
			LastSeenPos = Enemy->Location;
			return 1;
		}
		if( distSq > 1000000.f )
			return 0;
	}
	else if( distSq > 1000000.f )
	{
		if( Other->IsA(APawn::StaticClass()) )
		{
			if( !bLOSflag && (distSq > 0.5 * maxdistSq) )
				return 0;
			if( !bIsPlayer && (appFrand() < 0.5) )
				return 0;
		}
		GetLevel()->SingleLineCheck( Hit, this, Other->Location, ViewPoint, TRACE_VisBlocking );
		return Hit.Time == 1.0;
	}

	// The head.
	FVector OtherBody = Other->Location;
	if( !bShowSelf || !bLOSflag )
	{
		OtherBody.Z += Other->CollisionHeight * 0.8;
		GetLevel()->SingleLineCheck( Hit, this, OtherBody, ViewPoint, TRACE_VisBlocking );
		if( Hit.Time == 1.0 )
			return 1;
	}
	if( (distSq > 250000) || !Other->IsA(APawn::StaticClass()) )
		return 0;

	// The sides: the two corners that are neither nearest nor farthest.
	FVector Points[4];
	Points[0] = Other->Location - FVector( Other->CollisionRadius, -1 * Other->CollisionRadius, 0 );
	Points[1] = Other->Location + FVector( Other->CollisionRadius, Other->CollisionRadius, 0 );
	Points[2] = Other->Location - FVector( Other->CollisionRadius, Other->CollisionRadius, 0 );
	Points[3] = Other->Location + FVector( Other->CollisionRadius, -1 * Other->CollisionRadius, 0 );
	INT imin = 0;
	INT imax = 0;
	FLOAT currentmin = Points[0].SizeSquared();
	FLOAT currentmax = currentmin;
	INT i;
	for( i=1; i<4; i++ )
	{
		FLOAT nextsize = Points[i].SizeSquared();
		if( nextsize > currentmax )
		{
			currentmax = nextsize;
			imax = i;
		}
		else if( nextsize < currentmin )
		{
			currentmin = nextsize;
			imin = i;
		}
	}
	INT bSkip = bLOSflag;
	for( i=0; i<4; i++ )
		if( (i != imin) && (i != imax) )
		{
			if( bSkip && bShowSelf )
				bSkip = 0;
			else
			{
				bSkip = 1;
				GetLevel()->SingleLineCheck( Hit, this, Points[i], ViewPoint, TRACE_VisBlocking );
				if( Hit.Time == 1.0 )
					return 1;
			}
		}
	return 0;
	unguard;
}

INT APawn::CanHear( FVector NoiseLoc, FLOAT Loudness, APawn* Other )
{
	guard(APawn::CanHear);
	FLOAT DistSq = (Location - NoiseLoc).SizeSquared();
	if( !bIsPlayer || !GetLevel()->GetLevelInfo()->Game->bTeamGame || !Other->bIsPlayer
		|| !PlayerReplicationInfo || !Other->PlayerReplicationInfo
		|| (PlayerReplicationInfo->Team != Other->PlayerReplicationInfo->Team) )
	{
		if( DistSq > 4000000.f * Loudness * Loudness )
			return 0;
		if( DistSq == 0.f )
			return 1;
		FLOAT perceived = Min( 1200000.f/DistSq, 2.f );
		Stimulus = Loudness * perceived + Alertness * Min( 0.5f, perceived );
		if( Stimulus < HearingThreshold )
			return 0;
	}
	else if( DistSq > 16000000.f * Loudness * Loudness )
		return 0;
	FCheckResult Hit(1.f);
	GetLevel()->SingleLineCheck( Hit, this, NoiseLoc, Location, TRACE_VisBlocking );
	return Hit.Time == 1.0;
	unguard;
}

// The Collective handles noises and sight in script.
void AActor::CheckNoiseHearing( FLOAT Loudness )
{
	guard(AActor::CheckNoiseHearing);
	unguard;
}

void APawn::CheckEnemyVisible()
{
	guard(APawn::CheckEnemyVisible);
	unguard;
}

void APawn::ShowSelf()
{
	guard(APawn::ShowSelf);
	unguard;
}

/*-----------------------------------------------------------------------------
	Reaching places.
-----------------------------------------------------------------------------*/

INT APawn::flyReachable( FVector Dest, FLOAT Threshold, INT reachFlags, AActor* GoalActor )
{
	guard(APawn::flyReachable);
	reachFlags = reachFlags | R_FLY;
	INT success = 0;
	FVector OriginalPos = Location;
	FVector realVel = Velocity;
	INT stillmoving = 1;
	FLOAT closeSquared = Threshold * Threshold;
	FVector Direction = Dest - Location;
	FLOAT Movesize = ::Max( 200.f, CollisionRadius );
	FLOAT MoveSizeSquared = Movesize * Movesize;
	INT ticks = 100;
	while( stillmoving )
	{
		Direction = Dest - Location;
		FLOAT DistanceSquared = Direction.SizeSquared();
		if( (DistanceSquared > closeSquared) || (Abs(Direction.Z) > CollisionHeight) )
		{
			if( DistanceSquared < MoveSizeSquared )
				stillmoving = flyMove( Direction, GoalActor, 8.f, 0 );
			else
			{
				Direction = Direction.SafeNormal();
				stillmoving = flyMove( Direction * Movesize, GoalActor, 4.1f, 0 );
			}
			if( stillmoving == 5 )
			{
				// Bumped into the goal.
				stillmoving = 0;
				success = 1;
			}
			if( stillmoving && Region.Zone->bWaterZone )
			{
				stillmoving = 0;
				if( bCanSwim && (!Region.Zone->bPainZone || (Region.Zone->DamageType == ReducedDamageType)) )
				{
					reachFlags = swimReachable( Dest, Threshold, reachFlags, GoalActor );
					success = reachFlags;
				}
			}
		}
		else
		{
			stillmoving = 0;
			success = 1;
		}
		ticks--;
		if( ticks < 0 )
			stillmoving = 0;
	}
	if( !success && GoalActor && GoalActor->IsA(AWarpZoneMarker::StaticClass()) )
		success = ( Region.Zone == ((AWarpZoneMarker*)GoalActor)->markedWarpZone );
	GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
	Velocity = realVel;
	if( success )
		return reachFlags;
	else
		return 0;
	unguard;
}

INT APawn::swimReachable( FVector Dest, FLOAT Threshold, INT reachFlags, AActor* GoalActor )
{
	guard(APawn::swimReachable);
	reachFlags = reachFlags | R_SWIM;
	INT success = 0;
	FVector OriginalPos = Location;
	FVector realVel = Velocity;
	INT stillmoving = 1;
	FLOAT closeSquared = Threshold * Threshold;
	FVector Direction = Dest - Location;
	FLOAT Movesize = ::Max( 200.f, CollisionRadius );
	FLOAT MoveSizeSquared = Movesize * Movesize;
	INT ticks = 100;
	while( stillmoving )
	{
		Direction = Dest - Location;
		FLOAT DistanceSquared = Direction.SizeSquared();
		if( (DistanceSquared > closeSquared) || (Abs(Direction.Z) > CollisionHeight) )
		{
			if( DistanceSquared < MoveSizeSquared )
				stillmoving = swimMove( Direction, GoalActor, 8.f, 0 );
			else
			{
				Direction = Direction.SafeNormal();
				stillmoving = swimMove( Direction * Movesize, GoalActor, 4.1f, 0 );
			}
			if( stillmoving == 5 )
			{
				// Bumped into the goal.
				stillmoving = 0;
				success = 1;
			}
			if( !Region.Zone->bWaterZone )
			{
				stillmoving = 0;
				if( bCanFly )
				{
					reachFlags = flyReachable( Dest, Threshold, reachFlags, GoalActor );
					success = reachFlags;
				}
				else if( bCanWalk && (Dest.Z < Location.Z + 50 + MaxStepHeight) )
				{
					// Out onto the shore.
					FCheckResult Hit(1.f);
					GetLevel()->MoveActor( this, FVector(0,0,::Max(CollisionHeight + MaxStepHeight,Dest.Z - Location.Z)), Rotation, Hit, 1, 1 );
					if( Hit.Time == 1.0 )
					{
						success = flyReachable( Dest, Threshold, reachFlags, GoalActor );
						// The original masks success with !R_FLY, which is 0.
						reachFlags = R_WALK;
					}
				}
			}
			else if( Region.Zone->bPainZone && (Region.Zone->DamageType != ReducedDamageType) )
			{
				stillmoving = 0;
				success = 0;
			}
		}
		else
		{
			stillmoving = 0;
			success = 1;
		}
		ticks--;
		if( ticks < 0 )
			stillmoving = 0;
	}
	if( !success && GoalActor && GoalActor->IsA(AWarpZoneMarker::StaticClass()) )
		success = ( Region.Zone == ((AWarpZoneMarker*)GoalActor)->markedWarpZone );
	GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
	Velocity = realVel;
	if( success )
		return reachFlags;
	else
		return 0;
	unguard;
}

INT APawn::jumpReachable( FVector Dest, FLOAT Threshold, INT reachFlags, AActor* GoalActor )
{
	guard(APawn::jumpReachable);
	reachFlags = reachFlags | R_JUMP;
	FVector OriginalPos = Location;
	FVector Landing;
	jumpLanding( Velocity, Landing, 1 );
	if( Landing == OriginalPos )
		return 0;
	INT success = walkReachable( Dest, Threshold, reachFlags, GoalActor );
	GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
	return success;
	unguard;
}

// Where a fall that starts with a velocity ends.
void APawn::jumpLanding( FVector testVel, FVector& Landing, INT movePawn )
{
	guard(APawn::jumpLanding);
	FVector OriginalPos = Location;
	INT landed = 0;
	INT ticks = 0;
	FLOAT tickTime = 0.1f;
	while( !landed )
	{
		testVel = testVel * (1 - Region.Zone->ZoneFluidFriction * tickTime) + Region.Zone->ZoneGravity * tickTime;
		FVector Adjusted = (testVel + Region.Zone->ZoneVelocity) * tickTime;
		FCheckResult Hit(1.f);
		GetLevel()->MoveActor( this, Adjusted, Rotation, Hit, 1, 1 );
		if( Region.Zone->bWaterZone )
			landed = 1;
		else if( Hit.Time < 1.0 )
		{
			if( Hit.Normal.Z > 0.7 )
				landed = 1;
			else
			{
				FVector OldHitNormal = Hit.Normal;
				FVector Delta = (Adjusted - Hit.Normal * (Adjusted | Hit.Normal)) * (1.0 - Hit.Time);
				if( (Delta | Adjusted) >= 0 )
				{
					// Along the wall.
					GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
					if( Hit.Time < 1.0 )
					{
						if( Hit.Normal.Z > 0.7 )
							landed = 1;
						FVector DesiredDir = Adjusted.SafeNormal();
						TwoWallAdjust( DesiredDir, Delta, Hit.Normal, OldHitNormal, Hit.Time );
						GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
						if( Hit.Normal.Z > 0.7 )
							landed = 1;
					}
				}
			}
		}
		ticks++;
		if( (Region.ZoneNumber == 0) || (ticks > 35) || (testVel.SizeSquared() > 2500000.f) )
		{
			GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
			landed = 1;
		}
	}
	Landing = Location;
	if( !movePawn )
		GetLevel()->FarMoveActor( this, OriginalPos, 1, 1 );
	unguard;
}

INT APawn::FindJumpUp( FVector Dest, FVector vel, FVector& Landing, INT moveActor )
{
	guard(APawn::FindJumpUp);
	FLOAT realStep = MaxStepHeight;
	MaxStepHeight = 48;
	FVector Direction = vel.SafeNormal();
	FCheckResult Hit(1.f);
	INT success = walkMove( Direction * realStep, Hit, NULL, 4.1f, 1 );
	if( success == 5 )
		success = 1;
	MaxStepHeight = realStep;
	return success;
	unguard;
}

// The horizontal velocity that makes a jump end at a point.
void APawn::SuggestJumpVelocity( FVector Dest, FVector& vel )
{
	guard(APawn::SuggestJumpVelocity);

	// How long will it take?
	FLOAT gravZ = Region.Zone->ZoneGravity.Z;
	if( gravZ >= 0 )
		gravZ = -100.f;
	FLOAT StartVelZ = vel.Z;
	FLOAT floor = Dest.Z - Location.Z;
	FLOAT currentZ = 0.f;
	FLOAT ticks = 0.f;
	while( (currentZ > floor) || (vel.Z > 0.0) )
	{
		vel.Z = vel.Z + gravZ * 0.05;
		ticks += 0.05;
		currentZ = currentZ + vel.Z * 0.05;
	}
	if( Abs(vel.Z) > 1.0 )
		ticks = ticks - (currentZ - floor)/vel.Z;

	vel = Dest - Location;
	vel.Z = 0.f;
	if( ticks > 0.0 )
	{
		FLOAT velsize = vel.Size();
		if( velsize > 0.f )
			vel = vel/velsize;
		velsize = Min( 1.f * GroundSpeed, velsize/ticks );
		vel *= velsize;
	}
	else
	{
		vel = vel.SafeNormal();
		vel *= GroundSpeed;
	}
	vel.Z = StartVelZ;
	unguard;
}

// Whether a jump to a point would get closer to it.
INT APawn::FindBestJump( FVector Dest, FVector vel, FVector& Landing, INT movePawn )
{
	guard(APawn::FindBestJump);
	FVector realLocation = Location;
	vel.Z = JumpZ;
	SuggestJumpVelocity( Dest, vel );
	jumpLanding( vel, Landing, 1 );
	FVector olddist = Dest - realLocation;
	FVector dist = Dest - Location;
	INT success;
	if( FootRegion.Zone->bPainZone
		&& (FootRegion.Zone->DamageType != ReducedDamageType) )
		success = 0;
	else if( !bCanSwim && Region.Zone->bWaterZone )
		success = 0;
	else
	{
		FLOAT netchange = olddist.Size();
		netchange -= dist.Size();
		success = (netchange > 8.0);
	}
	if( !movePawn )
		GetLevel()->FarMoveActor( this, realLocation, 1, 1 );
	return success;
	unguard;
}

// The moves return 1 for a move, 0 for none, and 5 for the goal.
INT APawn::flyMove( FVector Delta, AActor* GoalActor, FLOAT threshold, INT bAdjust )
{
	guard(APawn::flyMove);
	INT result = 1;
	FVector StartLocation = Location;
	FVector Down = FVector(0,0,-1) * MaxStepHeight;
	FVector Up = -1 * Down;
	FCheckResult Hit(1.f);
	GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
	if( GoalActor && (Hit.Actor == GoalActor) )
		return 5;
	if( Hit.Time < 1.0 )
	{
		// Over it.
		Delta = Delta * (1.0 - Hit.Time);
		GetLevel()->MoveActor( this, Up, Rotation, Hit, 1, 1 );
		GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
		if( GoalActor && (Hit.Actor == GoalActor) )
			return 5;
	}
	FVector RealMove = Location - StartLocation;
	if( RealMove.SizeSquared() < threshold * threshold )
	{
		if( bAdjust )
			GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
		result = 0;
	}
	return result;
	unguard;
}

INT APawn::swimMove( FVector Delta, AActor* GoalActor, FLOAT threshold, INT bAdjust )
{
	guard(APawn::swimMove);
	INT result = 1;
	FVector StartLocation = Location;
	FVector Down = FVector(0,0,-1) * MaxStepHeight;
	FVector Up = -1 * Down;
	FCheckResult Hit(1.f);
	GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
	if( GoalActor && (Hit.Actor == GoalActor) )
		return 5;
	if( !Region.Zone->bWaterZone )
	{
		// Out of the water: back to the surface.
		FVector End = Location;
		findWaterLine( StartLocation, End );
		if( End != Location )
			GetLevel()->MoveActor( this, End - Location, Rotation, Hit, 1, 1 );
		return 0;
	}
	else if( Hit.Time < 1.0 )
	{
		// Over it.
		Delta = Delta * (1.0 - Hit.Time);
		GetLevel()->MoveActor( this, Up, Rotation, Hit, 1, 1 );
		GetLevel()->MoveActor( this, Delta, Rotation, Hit, 1, 1 );
		if( GoalActor && (Hit.Actor == GoalActor) )
			return 5;
	}
	FVector RealMove = Location - StartLocation;
	if( RealMove.SizeSquared() < threshold * threshold )
	{
		if( bAdjust )
			GetLevel()->FarMoveActor( this, StartLocation, 1, 1 );
		result = 0;
	}
	return result;
	unguard;
}

// Finds a way around a wall: jumps, or changes the destination.
INT APawn::PickWallAdjust()
{
	guard(APawn::PickWallAdjust);
	if( Physics == PHYS_Falling )
		return 0;

	FCheckResult Hit(1.f);
	FVector ViewPoint = Location;
	ViewPoint.Z += BaseEyeHeight;
	FVector Dir = Destination - Location;
	FLOAT zdiff = Dir.Z;
	FLOAT AdjustDist = CollisionRadius + 16;
	if( bIsPlayer )
		AdjustDist += 0.5 * CollisionRadius;
	Dir.Z = 0;
	INT bCheckUp = 0;
	if( zdiff < CollisionHeight )
	{
		FLOAT DistDiff = (Dir | Dir) - CollisionRadius * CollisionRadius;
		if( DistDiff < 0 )
			return 0;

		// Swimming or flying, up or down may help.
		if( ((Physics == PHYS_Swimming) || (Physics == PHYS_Flying))
			&& (Dir.SizeSquared() < 4 * CollisionHeight * CollisionHeight) )
		{
			FVector Up = FVector(0,0,CollisionHeight);
			bCheckUp = 1;
			if( Location.Z < Destination.Z )
			{
				bCheckUp = -1;
				Up *= -1;
			}
			GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				FVector ShortDir = Dir.SafeNormal();
				ShortDir *= CollisionRadius;
				GetLevel()->SingleLineCheck( Hit, this, Location + Up + ShortDir, Location + Up, TRACE_VisBlocking, GetCylinderExtent() );
				if( Hit.Time == 1.0 )
				{
					Destination = Location + Up;
					return 1;
				}
			}
		}
	}

	FLOAT Dist = Dir.Size();
	if( Dist == 0.f )
		return 0;
	Dir = Dir/Dist;
	GetLevel()->SingleLineCheck( Hit, this, Destination, ViewPoint, TRACE_VisBlocking );
	if( Hit.Time < 1.0 )
	{
		if( (Physics != PHYS_Swimming) && (Physics != PHYS_Flying) )
		{
			AdjustDist += CollisionRadius;
			if( zdiff > 256 )
				return 0;
		}
		else if( zdiff > 0 )
		{
			FVector Up = FVector(0,0, CollisionHeight);
			GetLevel()->SingleLineCheck( Hit, this, Location + 2 * Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				Destination = Location + Up;
				return 1;
			}
		}
	}

	// One of the sides has to see the destination.
	FVector Left = FVector(Dir.Y, -1 * Dir.X, 0);
	INT bCheckRight = 0;
	FVector CheckLeft = Left * 1.42 * CollisionRadius;
	GetLevel()->SingleLineCheck( Hit, this, Destination, ViewPoint + CheckLeft, TRACE_VisBlocking );
	if( Hit.Time < 1.0 )
	{
		bCheckRight = 1;
		Left *= -1;
		CheckLeft *= -1;
		GetLevel()->SingleLineCheck( Hit, this, Destination, ViewPoint + CheckLeft, TRACE_VisBlocking );
	}
	if( Hit.Time < 1.0 )
		return 0;

	FVector Out = 14 * Dir;
	INT bCheckStepUp = 0;
	if( bIsPlayer && (Physics == PHYS_Walking) && bCanJump )
	{
		// Players first try to jump.
		bCheckStepUp = 1;
		FVector Up = FVector(0,0,48);
		GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
		if( Hit.Time > 0.5 )
		{
			GetLevel()->SingleLineCheck( Hit, this, Location + Up * Hit.Time + Out, Location + Up * Hit.Time, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				if( bIsPlayer && (appFrand() < 0.5) )
				{
					GetLevel()->SingleLineCheck( Hit, this, Location + Out, Location, TRACE_VisBlocking, GetCylinderExtent() );
					if( Hit.Time < 1.0 )
						Dir = -1 * Hit.Normal;
				}
				Velocity = GroundSpeed * Dir;
				Acceleration = AccelRate * Dir;
				Velocity.Z = JumpZ;
				bJumpOffPawn = true;
				setPhysics( PHYS_Falling );
				return 1;
			}
		}
	}

	// Step aside.
	Left *= AdjustDist;
	GetLevel()->SingleLineCheck( Hit, this, Location + Left, Location, TRACE_VisBlocking, GetCylinderExtent() );
	if( Hit.Time == 1.0 )
	{
		GetLevel()->SingleLineCheck( Hit, this, Location + Left + Out, Location + Left, TRACE_VisBlocking, GetCylinderExtent() );
		if( Hit.Time == 1.0 )
		{
			Destination = Location + Left;
			return 1;
		}
	}
	if( !bCheckRight )
	{
		// The other side.
		CheckLeft *= -1;
		GetLevel()->SingleLineCheck( Hit, this, Destination, ViewPoint + CheckLeft, TRACE_VisBlocking );
		if( Hit.Time < 1.0 )
			return 0;
		Left *= -1;
		GetLevel()->SingleLineCheck( Hit, this, Location + Left, Location, TRACE_VisBlocking, GetCylinderExtent() );
		if( Hit.Time == 1.0 )
		{
			GetLevel()->SingleLineCheck( Hit, this, Location + Left + Out, Location + Left, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				Destination = Location + Left;
				return 1;
			}
		}
	}

	if( Physics == PHYS_Walking )
	{
		// Jump.
		if( bCheckStepUp || !bCanJump )
			return 0;
		FVector Up;
		Up = FVector(0,0,48);
		GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
		if( Hit.Time == 1.0 )
		{
			GetLevel()->SingleLineCheck( Hit, this, Location + Up + Out, Location + Up, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				if( bIsPlayer )
				{
					GetLevel()->SingleLineCheck( Hit, this, Location + Out, Location, TRACE_VisBlocking, GetCylinderExtent() );
					if( Hit.Time < 1.0 )
						Dir = -1 * Hit.Normal;
				}
				Velocity = GroundSpeed * Dir;
				Acceleration = AccelRate * Dir;
				Velocity.Z = JumpZ;
				bJumpOffPawn = true;
				setPhysics( PHYS_Falling );
				return 1;
			}
		}
	}
	else
	{
		// Up or down, unless that was tried.
		FVector Up = FVector(0,0,CollisionHeight);
		if( bCheckUp != 1 )
		{
			GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				GetLevel()->SingleLineCheck( Hit, this, Location + Up + Out, Location + Up, TRACE_VisBlocking, GetCylinderExtent() );
				if( Hit.Time == 1.0 )
				{
					Destination = Location + Up;
					return 1;
				}
			}
		}
		if( bCheckUp != -1 )
		{
			Up *= -1;
			GetLevel()->SingleLineCheck( Hit, this, Location + Up, Location, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time == 1.0 )
			{
				GetLevel()->SingleLineCheck( Hit, this, Location + Up + Out, Location + Up, TRACE_VisBlocking, GetCylinderExtent() );
				if( Hit.Time == 1.0 )
				{
					Destination = Location + Up;
					return 1;
				}
			}
		}
	}
	return 0;
	unguard;
}

// Where the script of a path node sends the pawn elsewhere first.
void APawn::HandleSpecial( AActor*& bestPath )
{
	guard(APawn::HandleSpecial);
	AActor* realPath = bestPath;
	AActor* newPath = bestPath->eventSpecialHandling( this );
	bestPath = newPath;
	if( !newPath )
		return;

	if( bestPath && (bestPath != realPath) )
	{
		if( !bCanDoSpecial )
		{
			bestPath = NULL;
			return;
		}
		SpecialGoal = bestPath;
		if( actorReachable( bestPath ) )
		{
			if( bestPath->IsProbing(NAME_SpecialHandling) )
			{
				AActor* ReturnedActor = bestPath->eventSpecialHandling( this );
				if( !ReturnedActor )
					bestPath = NULL;
				else if( bestPath != ReturnedActor )
				{
					if( (bestPath != realPath) && actorReachable( ReturnedActor ) )
						bestPath = ReturnedActor;
					else
						bestPath = NULL;
				}
			}
		}
		else
		{
			INT success = findPathToward( bestPath, 0, newPath, 1 );
			if( !success || (newPath == realPath) )
				bestPath = NULL;
			else
			{
				SpecialGoal = bestPath;
				bestPath = newPath;
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Networking.
-----------------------------------------------------------------------------*/

// What the client does not predict well is more urgent.
FLOAT APawn::GetNetPriority( AActor* Recent, FLOAT Time, FLOAT Lag )
{
	guard(APawn::GetNetPriority);
	if
	(	bIsPlayer
	&&	Recent
	&&	!Recent->bNetOwner
	&&	Weapon==((APawn*)Recent)->Weapon
	&&  Recent->bHidden==bHidden
	&&	Physics==PHYS_Walking )
	{
		FLOAT LocationError = ((Recent->Location+(Time+0.5*Lag)*Recent->Velocity) - (Location+0.5*Lag*Velocity)).Size();
		FLOAT MaxVelocity   = GroundSpeed;
		Time = Time*0.5 + 2.f*LocationError / MaxVelocity;
	}
	return NetPriority * Time;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
