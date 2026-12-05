/*=============================================================================
	UnLevTic.cpp: Ticking levels and their actors.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"
#include <math.h>


/*-----------------------------------------------------------------------------
	Putting actors to sleep.
-----------------------------------------------------------------------------*/

// Whether the actor may stop ticking.
UBOOL AActor::ShutDown()
{
	if( bAskMeBeforeShuttingDown && !eventCanIShutYouDown() )
		return 0;
	if
	(	bWakeWhenSeePlayer
	&&	!bWakeWhenSeeZone
	&&	(Region.ZoneNumber==0 || GetLevel()->TimeSeconds-GetLevel()->Model->Zones[Region.ZoneNumber].LastRenderTime<5.0) )
	{
		FCheckResult Hit(1.0);
		GetLevel()->SingleLineCheck( Hit, this, GetLevel()->GetLevelInfo()->Player->Location, Location, TRACE_VisBlocking );
		return Hit.Time < 1.0;
	}
	return 1;
}

/*-----------------------------------------------------------------------------
	FActorPriority.
-----------------------------------------------------------------------------*/

//
// An actor that a connection could be sent, and how much it matters.
//
struct FActorPriority
{
	INT			    Priority;
	AActor*			Actor;
	UActorChannel*	Channel;
	FActorPriority()
	{}
	FActorPriority( FVector& ViewPos, FVector& ViewDir, UNetConnection* InConnection, AActor* InActor )
	{
		guard(FActorPriority::FActorPriority);
		Actor       = InActor;
		Channel     = InConnection->ActorChannels.FindRef(Actor);
		FLOAT Time  = Channel ? (InConnection->Driver->Time - Channel->LastUpdateTime) : InConnection->Driver->SpawnPrioritySeconds;
		FLOAT Dot   = ViewDir | (Actor->Location - ViewPos).SafeNormal();
		Priority    = appRound( 65536.0 * (3.0+Dot) * Actor->GetNetPriority( (Channel && Channel->Recent.Num()) ? (AActor*)&Channel->Recent(0) : NULL, Time, InConnection->BestLag ) );
		if( InActor->bNetOptional )
			Priority -= 100000;
		unguard;
	}
	friend INT Compare( const FActorPriority* A, const FActorPriority* B )
	{
		return B->Priority - A->Priority;
	}
};

/*-----------------------------------------------------------------------------
	Ticking one actor.
-----------------------------------------------------------------------------*/

// Returns whether the actor was ticked, or need not be.
UBOOL AActor::Tick( FLOAT DeltaSeconds, ELevelTick TickType )
{
	guard(AActor::Tick);

	// Actors nobody has seen for a while go to sleep.
	guard(NUMEN);
	if( bStatic )
		return 1;
	if( !GIsEditor && !bMustNotShutDown && Region.ZoneNumber>0 && LifeSpan==0.f && !GetLevel()->Engine->bFastForward )
	{
		if
		(	bHidden
		||	bWakeWhenSeeZone
		||	(DrawType==DT_None && !IsA(ADecal::StaticClass()))
		||	(DrawType==DT_Mesh && !Mesh)
		||	((DrawType==DT_Sprite || DrawType==DT_SpriteAnimOnce) && !Texture)
		||	(MultiMesh && !MultiMesh->Next) )
		{
			// It can't be seen itself, so go by its zone.
			if( GetLevel()->GetLevelInfo()->Player->CameraRegion.ZoneNumber > 0 )
				LastRenderTime = GetLevel()->Model->Zones[Region.ZoneNumber].LastRenderTime;
			else
				LastRenderTime = GetLevel()->TimeSeconds;
		}
		FLOAT Unseen = GetLevel()->TimeSeconds - LastRenderTime;
		if( bForceStasis )
		{
			if( Unseen > 5.f )
			{
				if( appFrand() + 6.f < Unseen )
				{
					if( ShutDown() )
					{
						LastRenderTime = GetLevel()->TimeSeconds - 5.0;
						return 1;
					}
					LastRenderTime = GetLevel()->TimeSeconds;
				}
				else return 1;
			}
			bForceStasis = 0;
		}
		else if( Unseen >= 5.f )
		{
			if( ShutDown() )
			{
				bForceStasis = 1;
				if( bDestroyOnShutDown )
					GetLevel()->DestroyActor( this );
				return 1;
			}
			LastRenderTime = GetLevel()->TimeSeconds - 3.0;
		}
	}
	unguard;

	// Owners first.
	if( Owner && (INT)Owner->bTicked!=GetLevel()->Ticked )
	{
		GetLevel()->NewlySpawned = new(GEngineMem)FActorLink( this, GetLevel()->NewlySpawned );
		return 0;
	}
	bTicked = GetLevel()->Ticked;
	APawn* Pawn = NULL;
	if( bIsPawn )
		Pawn = Cast<APawn>(this);
	INT bSimulatedPawn = ( Pawn && (Role == ROLE_SimulatedProxy) );

	// Animate, in up to four steps if there are notifications or sequence
	// ends on the way.
	INT Iterations = 0;
	FLOAT Seconds = DeltaSeconds;
	while
	(	IsAnimating()
	&&	(Seconds>0.0)
	&&	(++Iterations <= 4) )
	{
		FLOAT OldAnimFrame = AnimFrame;
		if( AnimFrame >= 0.0 )
		{
			// Playing, at a rate or at the actor's speed.
			if( AnimRate >= 0.0 )
				AnimFrame += (bAnimReversed ? -AnimRate : AnimRate) * Seconds;
			else
				AnimFrame += ::Max( AnimMinRate, Velocity.Size() * -AnimRate ) * Seconds;

			// The first notification passed.
			if( bAnimNotify && Mesh )
			{
				const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( AnimSequence );
				if( Seq )
				{
					FLOAT BestElapsedFrames = 100000.0;
					const FMeshAnimNotify* BestNotify = NULL;
					for( INT i=0; i<Seq->Notifys.Num(); i++ )
					{
						const FMeshAnimNotify& Notify = Seq->Notifys(i);
						if
						(	(!bAnimReversed && OldAnimFrame<Notify.Time && AnimFrame>=Notify.Time)
						||	(bAnimReversed && OldAnimFrame>Notify.Time && AnimFrame<=Notify.Time) )
						{
							FLOAT ElapsedFrames = fabs( Notify.Time - OldAnimFrame );
							if( BestNotify==NULL || ElapsedFrames<BestElapsedFrames )
							{
								BestElapsedFrames = ElapsedFrames;
								BestNotify        = &Notify;
							}
						}
					}
					if( BestNotify )
					{
						Seconds   = fabs( Seconds * (AnimFrame - BestNotify->Time) / (AnimFrame - OldAnimFrame) );
						AnimFrame = BestNotify->Time;
						UFunction* Function = FindFunction( BestNotify->Function );
						if( Function )
							ProcessEvent( Function, NULL );
						continue;
					}
				}
			}

			// The end of the sequence.
			if( (!bAnimReversed && AnimFrame<1.0) || (bAnimReversed && AnimFrame>0.0) )
			{
				break;
			}
			else if( bAnimLoop )
			{
				if( AnimFrame<1.0 && AnimFrame>=0.0 )
				{
					Seconds = 0.0;
				}
				else
				{
					Seconds = fabs( Seconds * (AnimFrame - (bAnimReversed ? 0.0 : 1.0)) / (AnimFrame - OldAnimFrame) );
					AnimFrame = bAnimReversed ? 1.0 : 0.0;
				}
				if( bAnimReversed || OldAnimFrame<1.0 )
				{
					if( GetStateFrame()->LatentAction == EPOLL_FinishAnim )
						bAnimFinished = 1;
					if( !bSimulatedPawn )
						eventAnimEnd();
				}
			}
			else
			{
				Seconds = fabs( Seconds * (AnimFrame - (bAnimReversed ? 0.0 : 1.0)) / (AnimFrame - OldAnimFrame) );
				AnimFrame     = bAnimReversed ? 0.0 : 1.0;
				bAnimFinished = 1;
				AnimRate      = 0.0;
				if( !bSimulatedPawn )
					eventAnimEnd();
				if( RemoteRole<ROLE_SimulatedProxy && !IsA(AWeapon::StaticClass()) )
				{
					SimAnim.X = 10000 * AnimFrame;
					SimAnim.Y = 5000 * AnimRate;
					if( SimAnim.Y > 32767 )
						SimAnim.Y = 32767;
				}
			}
		}
		else
		{
			// Tweening.
			AnimFrame += TweenRate * Seconds;
			if( AnimFrame >= 0.0 )
			{
				Seconds   = Seconds * (AnimFrame-0.0) / (AnimFrame - OldAnimFrame);
				AnimFrame = TweenAnimFrame;
				if( AnimRate == 0.0 )
				{
					bAnimFinished = 1;
					if( !bSimulatedPawn )
						eventAnimEnd();
				}
			}
			else break;
		}
	}

	// Animate the C3D mesh's groups; group 0 is the one above.
	if( C3DOurMeshState )
	{
		for( INT i=1; i<C3DOurMeshState->Groups.Num; i++ )
		{
			C3DANIMGROUPSTATE* Group = &C3DOurMeshState->Groups.Data[i];
			bool bPlaying = Group->Mode==C3DGROUP_Playing || Group->Mode==C3DGROUP_Looping;
			FLOAT OldFrame = Group->Frame;
			C3DOurMeshState->UpdateGroup( i, DeltaSeconds );
			if( bPlaying && Mesh )
			{
				const FMeshAnimSeq* Seq = Mesh->GetAnimSeq( FName(*Group->Name) );
				if( Seq )
				{
					OldFrame = Seq->Rate / Seq->NumFrames * OldFrame;
					FLOAT NewFrame = Group->Frame * Seq->Rate / Seq->NumFrames;
					for( INT j=0; j<Seq->Notifys.Num(); j++ )
					{
						const FMeshAnimNotify& Notify = Seq->Notifys(j);
						if
						(	(OldFrame<Notify.Time && NewFrame>=Notify.Time)
						||	(OldFrame>NewFrame && (NewFrame>=Notify.Time || OldFrame<Notify.Time)) )
						{
							UFunction* Function = FindFunction( Notify.Function );
							if( Function )
								ProcessEvent( Function, NULL );
						}
					}
				}
			}
		}
	}

	if( bSimulatedPawn )
	{
		// Fall, unless something is close below.
		if( Pawn->bIsPlayer && !Pawn->bCanFly && !Region.Zone->bWaterZone )
		{
			FCheckResult Hit(1.0);
			GetLevel()->SingleLineCheck( Hit, this, Location - FVector(0,0,8), Location, TRACE_VisBlocking, GetCylinderExtent() );
			if( Hit.Time==1.0 || Hit.Normal.Z<0.7 )
				Velocity += 0.5 * Region.Zone->ZoneGravity * DeltaSeconds;
		}

		// Only the location is predicted.
		moveSmooth( Velocity * DeltaSeconds );
		if( IsProbing(NAME_Tick) )
			eventTick( DeltaSeconds );
	}
	else if( RemoteRole == ROLE_AutonomousProxy )
	{
		if( Role == ROLE_Authority )
		{
			// Tell the player about the pawn it looks through.
			APlayerPawn* PlayerPawn = NULL;
			if( Pawn )
				PlayerPawn = Cast<APlayerPawn>(this);
			if( PlayerPawn && PlayerPawn->ViewTarget )
			{
				APawn* TargetPawn = Cast<APawn>(PlayerPawn->ViewTarget);
				if( TargetPawn )
				{
					PlayerPawn->TargetViewRotation = TargetPawn->ViewRotation;
					PlayerPawn->TargetEyeHeight = TargetPawn->EyeHeight;
					if( TargetPawn->Weapon )
						PlayerPawn->TargetWeaponViewOffset = TargetPawn->Weapon->PlayerViewOffset;
				}
			}

			// The server keeps its timer.
			if( TimerRate>0.0 && (TimerCounter+=DeltaSeconds)>=TimerRate )
			{
				INT TimerTicksPassed  = (INT)(TimerCounter/TimerRate);
				TimerCounter         -= TimerRate * TimerTicksPassed;
				if( TimerTicksPassed && !bTimerLoop )
					TimerRate = 0.0;
				eventTimer();
			}
		}
	}
	else if( Role>=ROLE_SimulatedProxy )
	{
		APlayerPawn* PlayerPawn = NULL;
		if( Pawn )
			PlayerPawn = Cast<APlayerPawn>(this);
		if( PlayerPawn && PlayerPawn->Player )
		{
			// A player, with input.
			if( PlayerPawn->IsA(ACamera::StaticClass()) && !(PlayerPawn->ShowFlags & SHOW_PlayerCtrl) )
				return 1;
			PlayerPawn->Player->ReadInput( DeltaSeconds );
			PlayerPawn->eventPlayerInput( DeltaSeconds );
			PlayerPawn->OldLocation = PlayerPawn->Location;
			PlayerPawn->eventPlayerTick( DeltaSeconds );
			PlayerPawn->Player->ReadInput( -1.0 );
			if( GetLevel()->DemoRecDriver && !GetLevel()->DemoRecDriver->ServerConnection )
			{
				PlayerPawn->DemoViewPitch = PlayerPawn->ViewRotation.Pitch;
				PlayerPawn->DemoViewYaw = PlayerPawn->ViewRotation.Yaw;
			}
		}
		else
		{
			if( TickType==LEVELTICK_ViewportsOnly )
				return 1;
			if( IsProbing(NAME_Tick) )
				eventTick( DeltaSeconds );
		}

		// Script state code.
		ProcessState( DeltaSeconds );

		// Timer.
		if( TimerRate>0.0 && (TimerCounter+=DeltaSeconds)>=TimerRate )
		{
			INT TimerTicksPassed  = (INT)(TimerCounter/TimerRate);
			TimerCounter         -= TimerRate * TimerTicksPassed;
			if( TimerTicksPassed && !bTimerLoop )
				TimerRate = 0.0;
			eventTimer();
		}

		// Life span.
		if( LifeSpan!=0.f )
		{
			LifeSpan -= DeltaSeconds;
			if( LifeSpan <= 0.0001 )
			{
				eventExpired();
				GetLevel()->DestroyActor( this );
				return 1;
			}
		}

		// Physics.
		if( Physics!=PHYS_None && Role!=ROLE_AutonomousProxy )
			performPhysics( DeltaSeconds );
	}
	else if( Physics == PHYS_Falling )
		performPhysics( DeltaSeconds );

	// While a demo plays, the pawn looked through comes from here too.
	if( GetLevel()->DemoRecDriver && GetLevel()->DemoRecDriver->ServerConnection )
	{
		if( Role == ROLE_Authority )
		{
			APlayerPawn* PlayerPawn = NULL;
			if( Pawn )
				PlayerPawn = Cast<APlayerPawn>(this);
			if( PlayerPawn && PlayerPawn->ViewTarget && !PlayerPawn->bBehindView )
			{
				APawn* TargetPawn = Cast<APawn>(PlayerPawn->ViewTarget);
				if( TargetPawn )
				{
					PlayerPawn->TargetViewRotation = TargetPawn->ViewRotation;
					PlayerPawn->TargetEyeHeight = TargetPawn->EyeHeight;
					if( TargetPawn->Weapon )
						PlayerPawn->TargetWeaponViewOffset = TargetPawn->Weapon->PlayerViewOffset;
				}
			}
		}
	}

	// Eye height and pain.
	if( Pawn )
	{
		if( Pawn->bIsPlayer && Role>=ROLE_AutonomousProxy )
			Pawn->eventUpdateEyeHeight( DeltaSeconds );
		if( Role==ROLE_Authority && TickType==LEVELTICK_All )
		{
			if( Pawn->PainTime > 0.0 )
			{
				Pawn->PainTime -= DeltaSeconds;
				if( Pawn->PainTime < 0.001 )
				{
					Pawn->PainTime = 0.0;
					Pawn->eventPainTimer();
				}
			}
		}
	}
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Ticking the net code.
-----------------------------------------------------------------------------*/

void ULevel::TickNetClient( FLOAT DeltaSeconds )
{
	guard(ULevel::TickNetClient);
	clock(NetTickCycles);
	if( NetDriver->ServerConnection->State==USOCK_Open )
	{
		for( TMap<AActor*,UActorChannel*>::TIterator ItC(NetDriver->ServerConnection->ActorChannels); ItC; ++ItC )
		{
			guard(UpdateLocalActors);
			UActorChannel* It = ItC.Value();
			APlayerPawn* PlayerPawn = Cast<APlayerPawn>(It->GetActor());
			if( PlayerPawn && PlayerPawn->Player )
				It->ReplicateActor();
			unguard;
		}
	}
	else if( NetDriver->ServerConnection->State==USOCK_Closed )
	{
		// The server is gone.
		check(Engine->Client->Viewports.Num());
		Engine->SetClientTravel( Engine->Client->Viewports(0), TEXT("?failed"), 0, TRAVEL_Absolute );
	}
	unclock(NetTickCycles);
	unguard;
}

static UBOOL ActorCanSee( AActor* Actor, APlayerPawn* RealViewer, AActor* Viewer, FVector SrcLocation )
{
	guardSlow(ActorCanSee);
	if( Actor->bAlwaysRelevant || Actor->IsOwnedBy(Viewer) || Actor->IsOwnedBy(RealViewer) || Actor==Viewer || Actor==RealViewer )
		return 1;
	else if
	(	(Actor->AmbientSound || (Actor->bIsPawn && ((APawn*)Actor)->Weapon && ((APawn*)Actor)->Weapon->AmbientSound))
	&&	(Actor->Location-Viewer->Location).SizeSquared() < 0.5*Actor->WorldSoundRadius()*Actor->WorldSoundRadius() )
		return 1;
	else if( Actor->Owner && Actor->Owner->bIsPawn && Actor==((APawn*)Actor->Owner)->Weapon )
		return ActorCanSee( Actor->Owner, RealViewer, Viewer, SrcLocation );
	else if( (Actor->bHidden || Actor->bOnlyOwnerSee) && !Actor->bBlockPlayers && !Actor->AmbientSound )
		return 0;
	else
		return Actor->GetLevel()->Model->FastLineCheck( Actor->Location, SrcLocation );
	unguardSlow;
}

// Sends a client what it needs to know most. Returns how many actors were
// sent.
INT ULevel::ServerTickClient( UNetConnection* Connection, FLOAT DeltaSeconds )
{
	guard(ULevel::ServerTickClient);
	check(Connection);
	check(Connection->State==USOCK_Pending || Connection->State==USOCK_Open || Connection->State==USOCK_Closed);
	FTime CullTime=0.0, TraceTime=0.0, RepTime=0.0;
	INT CullCount=0, RepCount=0;

	INT Updated=0;
	if( Connection->Actor && Connection->IsNetReady(0) && Connection->State==USOCK_Open )
	{
		FMemMark Mark(GMem);
		NetTag++;
		Connection->TickCount++;

		// Temporary actors are only sent once.
		guard(SkipSentTemporaries);
		for( INT i=0; i<Connection->SentTemporaries.Num(); i++ )
			Connection->SentTemporaries(i)->NetTag = NetTag;
		unguard;

		// Where the player looks from.
		AActor*      Viewer    = Connection->Actor;
		APlayerPawn* InViewer  = Connection->Actor;
		FVector      Location  = InViewer->Location;
		FRotator     Rotation  = InViewer->ViewRotation;
		InViewer->eventPlayerCalcView( Viewer, Location, Rotation );
		check(Viewer);

		// Every other time, where it will be soon.
		if( Connection->TickCount & 1 )
		{
			FLOAT PredictSeconds = (Connection->TickCount&2) ? 0.4 : 0.9;
			FVector Ahead = PredictSeconds * Viewer->Velocity;
			if( Viewer->Base )
				Ahead += PredictSeconds * Viewer->Base->Velocity;
			FCheckResult Hit(1.0);
			Hit.Location = Location + Ahead;
			Viewer->GetLevel()->Model->LineCheck( Hit, NULL, Hit.Location, Location, FVector(0,0,0), NF_NotVisBlocking );
			Location = Hit.Location;
		}

		// The actors it could be sent.
		CullTime -= appSeconds();
		INT              ConsiderCount  = 0;
		FActorPriority*  PriorityList   = new(GMem,Actors.Num())FActorPriority;
		FActorPriority** PriorityActors = new(GMem,Actors.Num())FActorPriority*;
		FVector          ViewPos        = Viewer->Location;
		FVector          ViewDir        = InViewer->ViewRotation.Vector();
		guard(MakeConsiderList);
		FTime            LastTime       = Connection->LastRepTime;
		FTime            ThisTime       = Connection->Driver->Time;
		for( INT i=0; i<Actors.Num(); i++ )
		{
			AActor* Actor = Actors(i);
			if( Actor )
			{
				if
				(	(i>=iFirstDynamicActor || Actor->bAlwaysRelevant)
				&&	(Actor->NetTag!=NetTag)
				&&	(Actor->RemoteRole!=ROLE_None)
				&&	(appRound(LastTime*Actor->NetUpdateFrequency)!=appRound(ThisTime*Actor->NetUpdateFrequency)) )
				{
					CullCount++;
					Actor->NetTag                 = NetTag;
					PriorityList  [ConsiderCount] = FActorPriority( ViewPos, ViewDir, Connection, Actor );
					PriorityActors[ConsiderCount] = PriorityList + ConsiderCount;
					ConsiderCount++;
				}
				LastTime += 0.023;
				ThisTime += 0.023;
			}
		}
		Connection->LastRepTime = Connection->Driver->Time;
		CullTime += appSeconds();
		unguard;

		// The most important first.
		guard(SortConsiderList);
		Sort( PriorityActors, ConsiderCount );
		unguard;

		// Send the ones it can see, for as long as there is room.
		guard(UpdateRelevant);
		for( INT j=0; j<ConsiderCount && Connection->IsNetReady(0); j++ )
		{
			AActor*        Actor       = PriorityActors[j]->Actor;
			UActorChannel* Channel     = PriorityActors[j]->Channel;
			TraceTime -= appSeconds();
			UBOOL          CanSee      = ActorCanSee( Actor, InViewer, Viewer, Location );
			TraceTime += appSeconds();
			if( CanSee || (Channel && NetDriver->Time-Channel->RelevantTime<NetDriver->RelevantTimeout) )
			{
				Actor->GetLevel()->NumPV++;
				if( !Channel && Connection->PackageMap->ObjectToIndex(Actor->GetClass())!=INDEX_NONE )
				{
					Channel = (UActorChannel*)Connection->CreateChannel( CHTYPE_Actor, 1 );
					if( Channel )
						Channel->SetChannelActor( Actor );
				}
				if( Channel )
				{
					if( CanSee )
						Channel->RelevantTime = NetDriver->Time;
					if( Channel->IsNetReady(0) )
					{
						RepTime -= appSeconds();
						RepCount++;
						Channel->ReplicateActor();
						RepTime += appSeconds();
						Updated++;
					}
				}
			}
			else if( Channel )
				Channel->Close();
		}
		unguard;
		Mark.Pop();
	}
	if( NetDriver->ProfileStats )
		debugf( TEXT("Cull=%01.4f (%03i) Trace=%01.4f Rep=%01.4f (%03i)"), CullTime*1000, CullCount, TraceTime*1000, RepTime*1000, RepCount );
	return Updated;
	unguard;
}

void ULevel::TickNetServer( FLOAT DeltaSeconds )
{
	guard(ULevel::TickNetServer);

	// The clients.
	clock(NetTickCycles);
	INT Updated=0;
	INT i;
	for( i=NetDriver->ClientConnections.Num()-1; i>=0; i-- )
		Updated += ServerTickClient( NetDriver->ClientConnections(i), DeltaSeconds );
	unclock(NetTickCycles);

	// The title, once a second.
	if( (INT)(TimeSeconds-DeltaSeconds)!=(INT)TimeSeconds )
		debugf( NAME_Title, LocalizeProgress("RunningNet"), *GetLevelInfo()->Title, *URL.Map, NetDriver->ClientConnections.Num() );

	// Statistics for the clients that asked.
	if( Updated )
	{
		for( i=0; i<NetDriver->ClientConnections.Num(); i++ )
		{
			UNetConnection* Connection = NetDriver->ClientConnections(i);
			if( Connection->Actor && Connection->State==USOCK_Open )
			{
				if( Connection->UserFlags&1 )
				{
					INT NumActors=0;
					for( INT j=0; j<Actors.Num(); j++ )
						NumActors += Actors(j)!=NULL;
					FString Stats = FString::Printf
					(
						TEXT("r=%i cli=%i act=%03.1f (%i) net=%03.1f pv/c=%i rep/c=%i rpc/c=%i"),
						appRound(Engine->GetMaxTickRate()),
						NetDriver->ClientConnections.Num(),
						GSecondsPerCycle*1000*ActorTickCycles,
						NumActors,
						GSecondsPerCycle*1000*NetTickCycles,
						NumPV  /NetDriver->ClientConnections.Num(),
						NumReps/NetDriver->ClientConnections.Num(),
						NumRPC /NetDriver->ClientConnections.Num()
					);
					Connection->Actor->eventClientMessage( *Stats, NAME_None, 0 );
				}
				if( Connection->UserFlags&2 )
				{
					FString Stats = FString::Printf
					(
						TEXT("snd=%02.1f recv=%02.1f"),
						GSecondsPerCycle*1000*Connection->Driver->SendCycles,
						GSecondsPerCycle*1000*Connection->Driver->RecvCycles
					);
					Connection->Actor->eventClientMessage( *Stats, NAME_None, 0 );
				}
			}
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Ticking demos.
-----------------------------------------------------------------------------*/

// A demo is sent everything.
INT ULevel::TickDemoRecord( FLOAT DeltaSeconds )
{
	guard(ULevel::TickDemo);
	UNetConnection* Connection = DemoRecDriver->ClientConnections(0);
	for( INT i=0; i<Actors.Num(); i++ )
	{
		AActor* Actor = Actors(i);
		UBOOL IsNetClient = (GetLevelInfo()->NetMode == NM_Client);
		if
		(	Actor
		&&	(Actor->RemoteRole!=ROLE_None || (IsNetClient && Actor->Role!=ROLE_None && Actor->Role!=ROLE_Authority))
		&&	(i>=iFirstDynamicActor || Actor->IsA(AZoneInfo::StaticClass()))
		&&	(!Actor->bNetTemporary || Connection->SentTemporaries.FindItemIndex(Actor)==INDEX_NONE)
		&&	(Actor->bStatic || !Actor->GetClass()->GetDefaultActor()->bStatic) )
		{
			UActorChannel* Channel = Connection->ActorChannels.FindRef( Actor );
			if( !Channel && Connection->PackageMap->ObjectToIndex(Actor->GetClass())!=INDEX_NONE )
			{
				Channel = (UActorChannel*)Connection->CreateChannel( CHTYPE_Actor, 1 );
				check(Channel);
				Channel->SetChannelActor( Actor );
			}
			if( Channel )
			{
				check(!Channel->Closing);
				if( Channel->IsNetReady(0) )
				{
					Actor->bDemoRecording = 1;
					Actor->bClientDemoRecording = IsNetClient;
					if( IsNetClient )
						Exchange( Actor->RemoteRole, Actor->Role );
					Channel->ReplicateActor();
					if( IsNetClient )
						Exchange( Actor->RemoteRole, Actor->Role );
					Actor->bDemoRecording = 0;
					Actor->bClientDemoRecording = 0;
				}
			}
		}
	}
	return 1;
	unguard;
}

INT ULevel::TickDemoPlayback( FLOAT DeltaSeconds )
{
	guard(ULevel::TickDemoPlayback);
	if
	(	GetLevelInfo()->LevelAction==LEVACT_Connecting
	&&	DemoRecDriver->ServerConnection->State!=USOCK_Pending )
	{
		GetLevelInfo()->LevelAction = LEVACT_None;
		Engine->SetProgress( TEXT(""), TEXT(""), 0.0 );
	}
	if( DemoRecDriver->ServerConnection->State==USOCK_Closed )
	{
		// The end.
		check(Engine->Client->Viewports.Num());
		Engine->SetClientTravel( Engine->Client->Viewports(0), TEXT("?entry"), 0, TRAVEL_Absolute );
	}
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Ticking a level.
-----------------------------------------------------------------------------*/

void ULevel::Tick( ELevelTick TickType, FLOAT DeltaSeconds )
{
	guard(ULevel::Tick);
	ALevelInfo* Info = GetLevelInfo();
	InitStats();
	FMemMark Mark(GMem);
	FMemMark EngineMark(GEngineMem);
	GInitRunaway();
	InTick=1;
	if( Engine->Client )
		DetailChange( Engine->Client->GameDetail ? true : false );

	// How long actors took last time.
	Info->AvgAITime = 0.95 * GetLevelInfo()->AvgAITime + 0.05 * 1000.0 * GSecondsPerCycle * ActorTickCycles;
	FLOAT Share = GSecondsPerCycle * ActorTickCycles / DeltaSeconds;
	INT Slot = (INT)(10 * Share);
	if( Slot > 7 )
		Slot = 7;
	else if( Slot < 0 )
		Slot = 0;
	Info->AIProfile[Slot] += 1;

	// Incoming packets.
	guard(UpdatePreNet);
	if( NetDriver )
	{
		NetDriver->TickDispatch( DeltaSeconds );
		if( NetDriver->ServerConnection )
			TickNetClient( DeltaSeconds );
	}
	unguard;

	// Packets from a demo.
	guard(UpdatePreDemoRec);
	if( DemoRecDriver )
	{
		DemoRecDriver->TickDispatch( DeltaSeconds );
		if( DemoRecDriver->ServerConnection )
			TickDemoPlayback( DeltaSeconds );
	}
	unguard;

	// Collision.
	guard(UpdateCollision);
	if( Hash )
		Hash->Tick();
	unguard;

	// Time.
	guard(UpdateTime);
	DeltaSeconds *= Info->TimeDilation;
	if( Info->Pauser==TEXT("") )
	{
		TimeSeconds += DeltaSeconds;
		Info->TimeSeconds = TimeSeconds;
	}
	AnimTime += DeltaSeconds;
	Info->NoPauseTimeSeconds = AnimTime;
	UpdateTime( Info );
	if( Info->bPlayersOnly )
		TickType = LEVELTICK_ViewportsOnly;
	unguard;

	// Dialogue. From here on, a tick is at least 1/200 of a second and at
	// most 0.4: the main loop keeps to MAX_WORLD_TICK_RATE, so that a tick is
	// not counted as longer than it was.
	DeltaSeconds = Clamp( DeltaSeconds, 1.f/MAX_WORLD_TICK_RATE, 0.4f );
	Info->DeltaTime = DeltaSeconds;
	Dialog.TickDialog( DeltaSeconds );

	// Actors, unless it is paused or still connecting.
	clock(ActorTickCycles);
	if
	(	(TickType!=LEVELTICK_TimeOnly)
	&&	Info->Pauser==TEXT("")
	&&	(!NetDriver || !NetDriver->ServerConnection || NetDriver->ServerConnection->State==USOCK_Open) )
	{
		// An actor whose owner comes later waits for another round.
		guard(TickAllActors);
		NewlySpawned = NULL;
		INT Updated  = 0;
		for( INT iActor=iFirstDynamicActor; iActor<Actors.Num(); iActor++ )
		{
			AActor* Actor = Actors(iActor);
			if( Actor )
			{
				Actor->ScriptCycles = -GScriptCycles;
				Updated += Actor->Tick( DeltaSeconds, TickType );
				Actor->ScriptCycles += GScriptCycles;
			}
		}
		while( NewlySpawned && Updated )
		{
			FActorLink* Link = NewlySpawned;
			NewlySpawned     = NULL;
			Updated          = 0;
			for( ; Link; Link=Link->Next )
				if( Link->Actor->bTicked!=(DWORD)Ticked )
					Updated += Link->Actor->Tick( DeltaSeconds, TickType );
		}
		unguard;
	}
	else if( Info->Pauser!=TEXT("") )
	{
		// Paused: input goes nowhere.
		guard(AbsorbedPaused);
		for( INT iActor=iFirstDynamicActor; iActor<Actors.Num(); iActor++ )
		{
			APlayerPawn* PlayerPawn=Cast<APlayerPawn>(Actors(iActor));
			if( PlayerPawn && PlayerPawn->Player )
			{
				PlayerPawn->Player->ReadInput( DeltaSeconds );
				PlayerPawn->eventPlayerInput( DeltaSeconds );
				for( TFieldIterator<UFloatProperty> It(PlayerPawn->GetClass()); It; ++It )
					if( It->PropertyFlags & CPF_Input )
						*(FLOAT*)((BYTE*)PlayerPawn + It->Offset) = 0.f;
			}
			else if( Actors(iActor) && Actors(iActor)->bAlwaysTick )
				Actors(iActor)->Tick( DeltaSeconds, TickType );
		}
		unguard;
	}
	unclock(ActorTickCycles);

	// Outgoing packets.
	guard(UpdateNetServer);
	if( NetDriver )
	{
		if( !NetDriver->ServerConnection )
			TickNetServer( DeltaSeconds );
		NetDriver->TickFlush();
	}
	unguard;

	// The demo being recorded.
	guard(UpdatePostDemoRec);
	if( DemoRecDriver )
	{
		if( !DemoRecDriver->ServerConnection )
			TickDemoRecord( DeltaSeconds );
		DemoRecDriver->TickFlush();
	}
	unguard;

	// Done.
	Ticked = !Ticked;
	InTick = 0;
	Mark.Pop();
	EngineMark.Pop();
	CleanupDestroyed( 0 );

	unguardf(( TEXT("(NetMode=%i)"), GetLevelInfo()->NetMode ));
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
