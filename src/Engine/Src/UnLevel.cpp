/*=============================================================================
	UnLevel.cpp: Levels.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"
#include "UnRender.h"

/*-----------------------------------------------------------------------------
	ULevelBase.
-----------------------------------------------------------------------------*/

ULevelBase::ULevelBase( UEngine* InEngine, const FURL& InURL )
:	Actors( this )
,	Engine( InEngine )
,	URL( InURL )
,	DemoRecDriver( NULL )
{}

void ULevelBase::Serialize( FArchive& Ar )
{
	guard(ULevelBase::Serialize);
	Super::Serialize( Ar );

	// The actors.
	if( Ar.IsTrans() )
	{
		Ar << Actors;
	}
	else
	{
		INT DbNum=Actors.Num(), DbMax=DbNum;
		Actors.CountBytes( Ar );
		Ar << DbNum << DbMax;
		if( Ar.IsLoading() )
		{
			Actors.Empty( DbNum );
			Actors.Add( DbNum );
		}
		for( INT i=0; i<Actors.Num(); i++ )
			Ar << Actors(i);
	}

	// Where it came from, and who plays it over the net.
	Ar << URL;
	if( !Ar.IsLoading() && !Ar.IsSaving() )
	{
		Ar << NetDriver;
		Ar << DemoRecDriver;
	}
	unguard;
}

void ULevelBase::Destroy()
{
	guard(ULevelBase::Destroy);
	if( NetDriver )
	{
		delete NetDriver;
		NetDriver = NULL;
	}
	if( DemoRecDriver )
	{
		delete DemoRecDriver;
		DemoRecDriver = NULL;
	}
	Super::Destroy();
	unguard;
}

void ULevelBase::NotifyProgress( const TCHAR* Str1, const TCHAR* Str2, FLOAT Seconds )
{
	guard(ULevelBase::NotifyProgress);
	Engine->SetProgress( Str1, Str2, Seconds );
	unguard;
}
IMPLEMENT_CLASS(ULevelBase);

/*-----------------------------------------------------------------------------
	Making, shrinking and changing levels.
-----------------------------------------------------------------------------*/

ULevel::ULevel( UEngine* InEngine, UBOOL InRootOutside )
:	ULevelBase( InEngine )
{
	guard(ULevel::ULevel);

	// The world.
	SetFlags( RF_Transactional );
	Model = new( GetOuter() )UModel( NULL, InRootOutside );
	Model->SetFlags( RF_Transactional );

	// The level info is the first actor.
	SpawnActor( ALevelInfo::StaticClass() );
	check(GetLevelInfo());

	// The builder brush is the second.
	ABrush* Temp = SpawnBrush();
	check(Temp==Actors(1));
	Temp->Brush = new( GetOuter(), TEXT("Brush") )UModel( Temp, 1 );
	Temp->SetFlags( RF_NotForClient | RF_NotForServer | RF_Transactional );
	Temp->Brush->SetFlags( RF_NotForClient | RF_NotForServer | RF_Transactional );
	Unknown2E4 = 1;

	unguard;
}

void ULevel::ShrinkLevel()
{
	guard(ULevel::Shrink);
	Model->ShrinkModel();
	ReachSpecs.Shrink();
	unguard;
}

// Turns high detail on or off: without it, the actors that are only there for
// it become ghosts.
void ULevel::DetailChange( UBOOL NewDetail )
{
	guard(ULevel::DetailChange);
	if( !GIsEditor && (GetLevelInfo()->bHighDetailMode ^ NewDetail) )
	{
		if( NewDetail )
		{
			for( INT i=0; i<Ghosts.Num(); i++ )
			{
				if( Ghosts(i) && Ghosts(i)->bHighDetail )
				{
					Ghosts(i)->bHighDetail = 0;
					if( ReviveGhostActor( Ghosts(i) ) )
						i--;
				}
			}
		}
		else
		{
			for( INT i=0; i<Actors.Num(); i++ )
			{
				if( Actors(i) && !Actors(i)->bDeleteMe && (Actors(i)->RenderDetail==RD_High || Actors(i)->RenderDetail==RD_High_HardwareOnly) )
				{
					if( Actors(i)->bDestroyOnShutDown )
					{
						DestroyActor( Actors(i) );
					}
					else
					{
						Actors(i)->bHighDetail = 1;
						MakeGhostActor( Actors(i) );
					}
				}
			}
		}
		GetLevelInfo()->bHighDetailMode = NewDetail;
		if( GetLevelInfo()->Game )
			GetLevelInfo()->Game->eventDetailChange();
	}
	unguard;
}

void ULevel::Modify( UBOOL DoTransArrays )
{
	guard(ULevel::Modify);
	UObject::Modify();
	Model->Modify();
	unguard;
}

void ULevel::PostLoad()
{
	guard(ULevel::PostLoad);
	Super::PostLoad();
	for( TObjectIterator<AActor> It; It; ++It )
		if( It->GetOuter()==GetOuter() )
			It->XLevel = this;
	if( Model )
		Model->BuildForceRenderSurfaces();
	unguard;
}

// Puts the actors that collide into the collision hash, or drops the hash.
void ULevel::SetActorCollision( UBOOL bCollision )
{
	guard(ULevel::SetActorCollision);
	if( bCollision && !Hash )
	{
		guard(StartCollision);
		Hash = GNewCollisionHash();
		for( INT i=0; i<Actors.Num(); i++ )
			if( Actors(i) && Actors(i)->bCollideActors )
				Hash->AddActor( Actors(i) );
		unguard;
	}
	else if( Hash && !bCollision )
	{
		guard(EndCollision);
		for( INT i=0; i<Actors.Num(); i++ )
			if( Actors(i) && Actors(i)->bCollideActors )
				Hash->RemoveActor( Actors(i) );
		delete Hash;
		Hash = NULL;
		unguard;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	UObject interface.
-----------------------------------------------------------------------------*/

void ULevel::Serialize( FArchive& Ar )
{
	guard(ULevel::Serialize);
	Super::Serialize( Ar );

	FLOAT ApproxTime = TimeSeconds;
	Ar << Model;
	Ar << ReachSpecs;
	Ar << ApproxTime;
	Ar << FirstDeleted;
	for( INT i=0; i<NUM_LEVEL_TEXT_BLOCKS; i++ )
		Ar << TextBlocks[i];
	if( Ar.Ver()>62 )
	{
		Ar << TravelInfo;
		if( Ar.Ver()>=69 )
		{
			Ar << Ghosts;
			if( Ar.Ver()>=70 )
			{
				Ar << Dialog;
				Ar << AudioTracker;
				if( Ar.Ver()>=73 )
					Ar << Unknown2E4;
			}
		}
	}
	else if( Ar.Ver()>=61 )
	{
		TArray<FString> Names, Items;
		Ar << Names << Items;
		TravelInfo = TMap<FString,FString>();
		for( INT i=0; i<Names.Num(); i++ )
			TravelInfo.Set( *Names(i), *Items(i) );
	}
	if( Model && !Ar.IsTrans() )
		Ar.Preload( Model );
	if( BrushTracker )
		BrushTracker->CountBytes( Ar );

	unguard;
}

void ULevel::Destroy()
{
	guard(ULevel::Destroy);

	// Actors unhash themselves if there is a hash, so it must be gone.
	if( Hash )
	{
		delete Hash;
		Hash = NULL;
	}
	if( BrushTracker )
	{
		delete BrushTracker;
		BrushTracker = NULL;
	}

	// A device that traces shadows lets go of what it took from the level,
	// which the next level may load in the same place.
	for( TObjectIterator<URenderDevice> It; It; ++It )
		It->TraceLevelGone( this );

	Super::Destroy();
	unguard;
}
IMPLEMENT_CLASS(ULevel);

/*-----------------------------------------------------------------------------
	The editor's viewports, and the actors they look through. They outlive a
	level, and find themselves an actor in the next one.
-----------------------------------------------------------------------------*/

void ULevel::RememberActors()
{
	guard(ULevel::RememberActors);
	if( Engine->Client )
	{
		for( INT i=0; i<Engine->Client->Viewports.Num(); i++ )
		{
			UViewport* Viewport			= Engine->Client->Viewports(i);
			Viewport->SavedOrthoZoom	= Viewport->Actor->OrthoZoom;
			Viewport->SavedFovAngle		= Viewport->Actor->FovAngle;
			Viewport->SavedShowFlags	= Viewport->Actor->ShowFlags;
			Viewport->SavedRendMap		= Viewport->Actor->RendMap;
			Viewport->SavedMisc1		= Viewport->Actor->Misc1;
			Viewport->SavedMisc2		= Viewport->Actor->Misc2;
			Viewport->Actor				= NULL;
		}
	}
	unguard;
}

void ULevel::ReconcileActors()
{
	guard(ULevel::ReconcileActors);
	check(GIsEditor);

	// No player has an actor yet.
	for( INT i=0; i<Actors.Num(); i++ )
		if( Actors(i) && Actors(i)->IsA(APlayerPawn::StaticClass()) )
			if( ((APlayerPawn*)Actors(i))->Player )
				((APlayerPawn*)Actors(i))->Player = NULL;

	// A camera tagged with the viewport's name is the one.
	guard(MatchIdentical);
	for( INT i=0; i<Engine->Client->Viewports.Num(); i++ )
	{
		UViewport* Viewport = Engine->Client->Viewports(i);
		check(Viewport->Actor==NULL);
		for( INT j=0; j<Actors.Num(); j++ )
		{
			AActor* Actor = Actors(j);
			if( Actor && Actor->IsA(ACamera::StaticClass()) && appStricmp(*Actor->Tag,Viewport->GetName())==0 )
			{
				debugf( NAME_Log, TEXT("Matched Viewport %s"), Viewport->GetName() );
				Viewport->Actor         = (APlayerPawn*)Actor;
				Viewport->Actor->Player = Viewport;
				break;
			}
		}
	}
	unguard;

	// The other viewports get a new actor.
	guard(MatchEditorOther);
	for( INT i=0; i<Engine->Client->Viewports.Num(); i++ )
	{
		UViewport* Viewport = Engine->Client->Viewports(i);
		if( !Viewport->Actor )
			SpawnViewActor( Viewport );
	}
	unguard;

	// Cameras nobody looks through go.
	guard(KillViews);
	for( INT i=0; i<Actors.Num(); i++ )
	{
		ACamera* View = Cast<ACamera>(Actors(i));
		if( View )
		{
			UViewport* Viewport = Cast<UViewport>(View->Player);
			if( Viewport )
			{
				UViewport* Viewport	= (UViewport*)View->Player;
				View->ClearFlags( RF_Transactional );
				View->OrthoZoom		= Viewport->SavedOrthoZoom;
				View->FovAngle		= Viewport->SavedFovAngle;
				View->ShowFlags		= Viewport->SavedShowFlags;
				View->RendMap		= Viewport->SavedRendMap;
				View->Misc1			= Viewport->SavedMisc1;
				View->Misc2			= Viewport->SavedMisc2;
			}
			else DestroyActor( View );
		}
	}
	unguard;

	unguard;
}

/*-----------------------------------------------------------------------------
	Commands.
-----------------------------------------------------------------------------*/

UBOOL ULevel::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(ULevel::Exec);
	if( NetDriver && NetDriver->Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else if( DemoRecDriver && DemoRecDriver->Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else if( ParseCommand( &Cmd, TEXT("DEMOREC") ) )
	{
		FURL URL;
		if( ParseToken( Cmd, URL.Map, 0 ) )
		{
			if( URL.Map.Right(4)!=TEXT(".dem") )
				URL.Map += TEXT(".dem");
			debugf( TEXT("Attempting to record demo %s"), *URL.Map );
			UClass* DemoDriverClass = StaticLoadClass( UNetDriver::StaticClass(), NULL, TEXT("ini:Engine.Engine.DemoRecordingDevice"), NULL, LOAD_NoFail, NULL );
			DemoRecDriver = ConstructObject<UNetDriver>( DemoDriverClass );
			FString Error;
			if( !DemoRecDriver->InitListen( this, URL, Error ) )
			{
				Ar.Logf( TEXT("Demo recording failed: %s"), *Error );
				delete DemoRecDriver;
				DemoRecDriver = NULL;
			}
			else
				Ar.Logf( TEXT("Demo recording started to %s"), *URL.Map );
		}
		else
			Ar.Log( TEXT("You must specify a filename") );
		return 1;
	}
	else if( ParseCommand( &Cmd, TEXT("DEMOPLAY") ) )
	{
		FString Temp;
		if( ParseToken( Cmd, Temp, 0 ) )
		{
			FURL URL( NULL, *Temp, TRAVEL_Absolute );
			if( URL.Map.Right(4)!=TEXT(".dem") )
				URL.Map += TEXT(".dem");
			debugf( TEXT("Attempting to play demo %s"), *URL.Map );
			UGameEngine* GameEngine = CastChecked<UGameEngine>( Engine );
			if( GameEngine->GPendingLevel )
				GameEngine->CancelPending();
			GameEngine->GPendingLevel = new UDemoPlayPendingLevel( GameEngine, URL );
			if( !GameEngine->GPendingLevel->DemoRecDriver )
			{
				Ar.Logf( TEXT("Demo playback failed: %s"), *GameEngine->GPendingLevel->Error );
				delete GameEngine->GPendingLevel;
				GameEngine->GPendingLevel = NULL;
			}
		}
		else
			Ar.Log( TEXT("You must specify a filename") );
		return 1;
	}
	else return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Serving a level over the net.
-----------------------------------------------------------------------------*/

UBOOL ULevel::Listen( FString& Error )
{
	guard(ULevel::Listen);
	if( NetDriver )
	{
		Error = LocalizeError( TEXT("NetAlready") );
		return 0;
	}
	if( !GetLinker() )
	{
		Error = LocalizeError( TEXT("NetListen") );
		return 0;
	}

	// The driver.
	UClass* NetDriverClass = StaticLoadClass( UNetDriver::StaticClass(), NULL, TEXT("ini:Engine.Engine.NetworkDevice"), NULL, LOAD_NoFail, NULL );
	NetDriver = (UNetDriver*)StaticConstructObject( NetDriverClass );
	if( !NetDriver->InitListen( this, URL, Error ) )
	{
		debugf( TEXT("Failed to listen: %s"), *Error );
		delete NetDriver;
		NetDriver = NULL;
		return 0;
	}

	// The packages clients need.
	UGameEngine* GameEngine = CastChecked<UGameEngine>( Engine );
	GameEngine->BuildServerMasterMap( NetDriver, this );

	// The actors the configuration asks for, with the properties it sets.
	for( INT i=0; i<GameEngine->ServerActors.Num(); i++ )
	{
		TCHAR Str[240];
		const TCHAR* Ptr = *GameEngine->ServerActors(i);
		if( ParseToken( Ptr, Str, ARRAY_COUNT(Str), 1 ) )
		{
			debugf( TEXT("Spawning: %s"), Str );
			UClass* HelperClass = StaticLoadClass( AActor::StaticClass(), NULL, Str, NULL, LOAD_NoFail, NULL );
			AActor* Actor = SpawnActor( HelperClass );
			while( Actor && ParseToken( Ptr, Str, ARRAY_COUNT(Str), 1 ) )
			{
				TCHAR* Value = appStrchr( Str, '=' );
				if( Value )
				{
					*Value++ = 0;
					for( TFieldIterator<UProperty> It(Actor->GetClass()); It; ++It )
						if
						(	appStricmp(It->GetName(),Str)==0
						&&	(It->PropertyFlags & CPF_Config) )
							It->ImportText( Value, (BYTE*)Actor + It->Offset, 0 );
				}
			}
		}
	}

	// What the level is now.
	GetLevelInfo()->NetMode = Engine->Client ? NM_ListenServer : NM_DedicatedServer;
	GetLevelInfo()->NextSwitchCountdown = NetDriver->ServerTravelPause;
	return 1;
	unguard;
}

UBOOL ULevel::IsServer()
{
	guardSlow(ULevel::IsServer);
	return (!NetDriver || !NetDriver->ServerConnection) && (!DemoRecDriver || !DemoRecDriver->ServerConnection);
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FNetworkNotify interface.
-----------------------------------------------------------------------------*/

EAcceptConnection ULevel::NotifyAcceptingConnection()
{
	guard(ULevel::NotifyAcceptingConnection);
	check(NetDriver);
	if( NetDriver->ServerConnection )
	{
		// Nobody connects to a client.
		debugf( NAME_DevNet, TEXT("NotifyAcceptingConnection: Client refused") );
		return ACCEPTC_Reject;
	}
	else if( GetLevelInfo()->NextURL!=TEXT("") )
	{
		// The server is leaving this level.
		debugf( NAME_DevNet, TEXT("NotifyAcceptingConnection: Server %s refused"), GetName() );
		return ACCEPTC_Ignore;
	}
	else
	{
		debugf( NAME_DevNet, TEXT("NotifyAcceptingConnection: Server %s accept"), GetName() );
		return ACCEPTC_Accept;
	}
	unguard;
}

void ULevel::NotifyAcceptedConnection( UNetConnection* Connection )
{
	guard(ULevel::NotifyAcceptedConnection);
	check(NetDriver!=NULL);
	check(NetDriver->ServerConnection==NULL);
	debugf( NAME_NetComeGo, TEXT("Open %s %s %s"), GetName(), appTimestamp(), *Connection->LowLevelGetRemoteAddress() );
	unguard;
}

UBOOL ULevel::NotifyAcceptingChannel( UChannel* Channel )
{
	guard(ULevel::NotifyAcceptingChannel);
	check(Channel);
	check(Channel->Connection);
	check(Channel->Connection->Driver);
	UNetDriver* Driver = Channel->Connection->Driver;

	if( Driver->ServerConnection )
	{
		// A server only opens actor channels.
		if( Channel->ChType==CHTYPE_Actor )
		{
			return 1;
		}
		else
		{
			debugf( NAME_DevNet, TEXT("Client refusing unwanted channel of type %i"), Channel->ChType );
			return 0;
		}
	}
	else
	{
		// A client opens the control channel, and file channels.
		if( Channel->ChIndex==0 && Channel->ChType==CHTYPE_Control )
		{
			debugf( NAME_DevNet, TEXT("NotifyAcceptingChannel Control %i server %s: Accepted"), Channel->ChIndex, GetFullName() );
			return 1;
		}
		else if( Channel->ChType==CHTYPE_File )
		{
			debugf( NAME_DevNet, TEXT("NotifyAcceptingChannel File %i server %s: Accepted"), Channel->ChIndex, GetFullName() );
			return 1;
		}
		else
		{
			debugf( NAME_DevNet, TEXT("NotifyAcceptingChannel %i %i server %s: Refused"), Channel->ChType, Channel->ChIndex, GetFullName() );
			return 0;
		}
	}
	unguard;
}

void ULevel::WelcomePlayer( UNetConnection* Connection, const TCHAR* Optional )
{
	guard(ULevel::WelcomePlayer);
	Connection->PackageMap->Copy( Connection->Driver->MasterMap );
	Connection->SendPackageMap();
	if( Optional[0] )
		Connection->Logf( TEXT("WELCOME LEVEL=%s LONE=%i %s"), GetOuter()->GetName(), GetLevelInfo()->bLonePlayer, Optional );
	else
		Connection->Logf( TEXT("WELCOME LEVEL=%s LONE=%i"), GetOuter()->GetName(), GetLevelInfo()->bLonePlayer );
	Connection->FlushNet();
	unguard;
}

void ULevel::NotifyReceivedText( UNetConnection* Connection, const TCHAR* Text )
{
	guard(ULevel::NotifyReceivedText);
	if( ParseCommand(&Text,TEXT("USERFLAG")) )
	{
		Connection->UserFlags = appAtoi(Text);
	}
	else if( NetDriver->ServerConnection )
	{
		// Client.
		debugf( NAME_DevNet, TEXT("Level client received: %s"), Text );
		if( ParseCommand(&Text,TEXT("FAILURE")) )
		{
			check(Engine->Client->Viewports.Num());
			Engine->SetClientTravel( Engine->Client->Viewports(0), TEXT("?failed"), 0, TRAVEL_Absolute );
		}
	}
	else
	{
		// Server.
		debugf( NAME_DevNet, TEXT("Level server received: %s"), Text );
		if( ParseCommand(&Text,TEXT("HELLO")) )
		{
			// Versions.
			INT RemoteMinVer=219, RemoteVer=219;
			Parse( Text, TEXT("MINVER="), RemoteMinVer );
			Parse( Text, TEXT("VER="),    RemoteVer    );
			if( RemoteVer<ENGINE_MIN_NET_VERSION || RemoteMinVer>ENGINE_VERSION )
			{
				Connection->Logf( TEXT("UPGRADE MINVER=%i VER=%i"), ENGINE_MIN_NET_VERSION, ENGINE_VERSION );
				Connection->FlushNet();
				Connection->State = USOCK_Closed;
				return;
			}
			Connection->NegotiatedVer = Min(RemoteVer,ENGINE_VERSION);

			// Challenge.
			Connection->Challenge = appCycles();
			Connection->Logf( TEXT("CHALLENGE VER=%i CHALLENGE=%i"), Connection->NegotiatedVer, Connection->Challenge );
			Connection->FlushNet();
		}
		else if( ParseCommand(&Text,TEXT("NETSPEED")) )
		{
			INT Rate = appAtoi(Text);
			if( Rate>=500 )
				Connection->CurrentNetSpeed = Clamp( Rate, 500, NetDriver->MaxClientRate );
			debugf( TEXT("Client netspeed is %i"), Connection->CurrentNetSpeed );
		}
		else if( ParseCommand(&Text,TEXT("HAVE")) )
		{
			// The generation of a package the client has.
			FGuid Guid(0,0,0,0);
			Parse( Text, TEXT("GUID=" ), Guid );
			for( TArray<FPackageInfo>::TIterator It(Connection->PackageMap->List); It; ++It )
				if( It->Guid==Guid )
					Parse( Text, TEXT("GEN=" ), It->RemoteGeneration );
		}
		else if( ParseCommand(&Text,TEXT("LOGIN")) )
		{
			// Let the player in, or not.
			INT Response=0;
			if
			(	!Parse(Text,TEXT("RESPONSE="),Response)
			||	(!Engine->ChallengeResponse(Connection->Challenge))==Response )
			{
				Connection->Logf( TEXT("FAILURE CHALLENGE") );
				Connection->FlushNet();
				Connection->State = USOCK_Closed;
				return;
			}
			TCHAR Str[1024]=TEXT("");
			FString Error;
			Parse( Text, TEXT("URL="), Str, ARRAY_COUNT(Str) );
			Connection->RequestURL = Str;
			debugf( NAME_DevNet, TEXT("Login request: %s"), *Connection->RequestURL );
			const TCHAR* Tmp;
			for( Tmp=Str; *Tmp && *Tmp!='?'; Tmp++ );
			GetLevelInfo()->Game->eventPreLogin( Tmp, Connection->LowLevelGetRemoteAddress(), Error );
			if( Error!=TEXT("") )
			{
				debugf( NAME_DevNet, TEXT("PreLogin failure: %s"), *Error );
				Connection->Logf( TEXT("FAILURE %s"), *Error );
				Connection->FlushNet();
				Connection->State = USOCK_Closed;
				return;
			}
			WelcomePlayer( Connection );
		}
		else if( ParseCommand(&Text,TEXT("JOIN")) && !Connection->Actor )
		{
			// The package map is complete.
			Connection->PackageMap->Compute();

			// Give the player an actor.
			FString Error;
			debugf( NAME_DevNet, TEXT("Join request: %s"), *Connection->RequestURL );
			if( !SpawnPlayActor( Connection, ROLE_AutonomousProxy, FURL(NULL,*Connection->RequestURL,TRAVEL_Absolute), Error ) )
			{
				debugf( NAME_DevNet, TEXT("Join failure: %s"), *Error );
				Connection->Logf( TEXT("FAILURE %s"), *Error );
				Connection->FlushNet();
				Connection->State = USOCK_Closed;
			}
			else
			{
				debugf( NAME_DevNet, TEXT("Join succeeded: %s"), *Connection->Actor->PlayerReplicationInfo->PlayerName );
			}
		}
	}
	unguard;
}

void ULevel::NotifyReceivedFile( UNetConnection* Connection, INT PackageIndex, const TCHAR* Error )
{
	guard(ULevel::NotifyReceivingFile);
	appErrorf( TEXT("Level received unexpected file") );
	unguard;
}

UBOOL ULevel::NotifySendingFile( UNetConnection* Connection, FGuid Guid )
{
	guard(ULevel::NotifySendingFile);
	if( NetDriver->ServerConnection )
	{
		// Client.
		debugf( NAME_DevNet, TEXT("Server requested file: Refused") );
		return 0;
	}
	else
	{
		// Server.
		debugf( NAME_DevNet, TEXT("Client requested file: Allowed") );
		return 1;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Statistics and the clock.
-----------------------------------------------------------------------------*/

void ULevel::InitStats()
{
	guard(ULevel::InitStats);
	NetTickCycles = NetDiffCycles = ActorTickCycles = AudioTickCycles = FindPathCycles
	= MoveCycles = NumMoves = NumReps = NumPV = GetRelevantCycles = NumRPC = SeePlayer
	= Spawning = Unused = 0;
	GScriptEntryTag = GScriptCycles = 0;
	unguard;
}

void ULevel::GetStats( TCHAR* Result )
{
	guard(ULevel::GetStats);
	appSprintf
	(
		Result,
		TEXT("Script=%05.1f Actor=%04.1f Path=%04.1f See=%04.1f Spawn=%04.1f Audio=%04.1f Un=%04.1f Move=%04.1f (%i) Net=%04.1f"),
		GSecondsPerCycle*1000 * GScriptCycles,
		GSecondsPerCycle*1000 * ActorTickCycles,
		GSecondsPerCycle*1000 * FindPathCycles,
		GSecondsPerCycle*1000 * SeePlayer,
		GSecondsPerCycle*1000 * Spawning,
		GSecondsPerCycle*1000 * AudioTickCycles,
		GSecondsPerCycle*1000 * Unused,
		GSecondsPerCycle*1000 * MoveCycles,
		NumMoves,
		GSecondsPerCycle*1000 * NetTickCycles
	);
	unguard;
}

void ULevel::UpdateTime( ALevelInfo* Info )
{
	appSystemTime( Info->Year, Info->Month, Info->DayOfWeek, Info->Day, Info->Hour, Info->Minute, Info->Second, Info->Millisecond );
}

/*-----------------------------------------------------------------------------
	Traces that only hit what the player can see.
-----------------------------------------------------------------------------*/

// Finds the first level surface or actor in a visible zone.
void ULevel::TraceVisible
(
	FVector&		vTraceDirection,
	FCheckResult&	Hit,
	AActor*			SourceActor,
	const FVector&	Start,
	DWORD			TraceFlags,
	int				iDistance
)
{
	guard(ULevel::TraceVisible);

	const FBspNode*	Node = NULL;
	FCheckResult	FirstHit;
	FCheckResult*	Check;
	FVector			StartTrace,
					End,
					Extent(0,0,0);
	APlayerPawn*	Player = SourceActor->IsA( APlayerPawn::StaticClass() ) ? (APlayerPawn*)SourceActor : NULL;

	StartTrace = Start;
	End = Start + iDistance * vTraceDirection;
	while( (INT)FDist(Start,StartTrace) < iDistance )
	{
		if( SingleLineCheck( FirstHit, SourceActor, End, StartTrace, TraceFlags, Extent ) )
			break;

		// Pass over the source and what owns it.
		for( Check=&FirstHit; Check!=NULL; Check=Check->GetNext() )
		{
			if( !SourceActor || !SourceActor->IsOwnedBy( Check->Actor ) )
			{
				if( Check->Actor->IsA( ALevelInfo::StaticClass() ) )
				{
					// Node 0 is solid rock.
					if( Check->Item == 0 )
						break;
					Node = &Check->Actor->XLevel->Model->Nodes( Check->Item );
					if( !Player || Player->IsZoneVisible( Node->iZone[1] ) )
						goto HitSection;
				}
				else if( Check->Actor )
				{
					if( !Player || Player->IsZoneVisible( Check->Actor->Region.ZoneNumber ) )
						goto HitSection;
				}
			}
		}

		// Go on a little behind what isn't visible.
		StartTrace = FirstHit.Location + 16 * vTraceDirection;
	}

	// Nothing.
	Hit.Time = 1.f;
	Hit.Actor = NULL;
	return;

HitSection:
	Hit = *Check;
	return;

	unguard;
}

// Finds the first actor of a class in a visible zone.
void ULevel::TraceVisibleObjects
(
	UClass*			ParentClass,
	FVector&		vTraceDirection,
	FCheckResult&	Hit,
	AActor*			SourceActor,
	const FVector&	Start,
	DWORD			TraceFlags,
	int				iDistance
)
{
	guard(ULevel::TraceVisibleObjects);

	FCheckResult	FirstHit;
	FCheckResult*	Check;
	FVector			StartTrace,
					End,
					Extent(0,0,0);
	APlayerPawn*	Player = SourceActor->IsA( APlayerPawn::StaticClass() ) ? (APlayerPawn*)SourceActor : NULL;

	StartTrace = Start;
	End = Start + iDistance * vTraceDirection;
	while( (INT)FDist(Start,StartTrace) < iDistance )
	{
		if( SingleLineCheck( FirstHit, SourceActor, End, StartTrace, TraceFlags, Extent ) )
			break;

		// Pass over the source and what owns it.
		for( Check=&FirstHit; Check!=NULL; Check=Check->GetNext() )
		{
			if( !SourceActor || !SourceActor->IsOwnedBy( Check->Actor ) )
			{
				if( Check->Actor->GetClass()->IsChildOf( ParentClass ) )
				{
					if( !Player || Player->IsZoneVisible( Check->Actor->Region.ZoneNumber ) )
					{
						Hit = *Check;
						return;
					}
				}
			}
		}

		// Go on a little behind what isn't visible.
		StartTrace = FirstHit.Location + 16 * vTraceDirection;
	}

	// Nothing.
	Hit.Time = 1.f;
	Hit.Actor = NULL;

	unguard;
}

/*-----------------------------------------------------------------------------
	Path node lists.
-----------------------------------------------------------------------------*/

static INT CDECL ComparePathNodes( const void* A, const void* B )
{
	return ((FPathNodeEntry*)A)->Distance - ((FPathNodeEntry*)B)->Distance;
}

// The navigation points within a radius of a place, nearest first. The lists
// of the last few places are kept.
TArray<FPathNodeEntry>* ULevel::GetClosestPathNodeList( FVector Location, FLOAT Radius )
{
	UBOOL bWiden = 0;
	UBOOL bMoved = 0;
	INT iList = 0;
	FLOAT OldestTime = 9999999.f;

	// Use a list made near here, or else the oldest one.
	for( INT i=0; i<NUM_PATH_NODE_LISTS; i++ )
	{
		if( PathNodeLists[i].Nodes.Num() > 0 )
		{
			if( (PathNodeLists[i].Center - Location).SizeSquared() < 62500.f )
			{
				iList = i;
				if( (PathNodeLists[iList].Location - Location).SizeSquared() > 2500.f )
				{
					PathNodeLists[iList].Location = Location;
					bMoved = 1;
					for( INT j=0; j<PathNodeLists[iList].Nodes.Num(); j++ )
						PathNodeLists[iList].Nodes(j).bDirty = 1;
				}
				else
					Location = PathNodeLists[iList].Location;
				if( PathNodeLists[iList].Radius >= Radius )
					goto Found;
				bWiden = 1;
				goto Fill;
			}
			if( OldestTime > PathNodeLists[i].Time )
			{
				OldestTime = PathNodeLists[i].Time;
				iList = i;
			}
		}
	}
	PathNodeLists[iList].Nodes.Empty();
	PathNodeLists[iList].Center = Location;

Fill:
	{
		PathNodeLists[iList].Location = Location;
		PathNodeLists[iList].Radius = Radius;
		ANavigationPoint* Nav = GetLevelInfo()->NavigationPointList;
		FLOAT RadiusSquared = Radius*Radius;
		for( ; Nav; Nav=Nav->nextNavigationPoint )
		{
			FLOAT DistSquared = (Location - Nav->Location).SizeSquared();
			if( DistSquared < RadiusSquared )
			{
				FLOAT Distance = appSqrt( DistSquared );
				UBOOL bFound = 0;
				INT j;
				for( j=0; j<PathNodeLists[iList].Nodes.Num(); j++ )
				{
					if( bWiden && PathNodeLists[iList].Nodes(j).Node == Nav )
					{
						bFound = 1;
						break;
					}
					if( PathNodeLists[iList].Nodes(j).Distance > Distance )
						break;
				}
				if( bFound )
				{
					PathNodeLists[iList].Nodes(j).Distance = Distance;
				}
				else
				{
					PathNodeLists[iList].Nodes.Insert( j );
					PathNodeLists[iList].Nodes(j).Distance = Distance;
					PathNodeLists[iList].Nodes(j).Node = Nav;
				}
				PathNodeLists[iList].Nodes(j).bDirty = 0;
			}
		}
	}

Found:
	FPathNodeList& List = PathNodeLists[iList];
	List.Time = TimeSeconds;
	if( bMoved )
	{
		for( INT j=0; j<List.Nodes.Num(); j++ )
		{
			if( List.Nodes(j).bDirty )
				List.Nodes(j).Distance = (Location - List.Nodes(j).Node->Location).Size();
		}
		appQsort( &List.Nodes(0), List.Nodes.Num(), sizeof(FPathNodeEntry), ComparePathNodes );
	}
	return &List.Nodes;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
