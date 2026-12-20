/*=============================================================================
	UnGame.cpp: The game engine.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include "UnNet.h"

IMPLEMENT_CLASS(UGameEngine);

// In UnTex.cpp.
void UnCacheTextures();

// Whether the player typed the word that allows cheating.
static UBOOL GCheatsAllowed=0;

// How long the last save took, so that the next tick leaves it out.
static FTime GSaveTime=0;

// How many ticks after loading a map are still to be short.
static INT GShortTicks=0;

/*-----------------------------------------------------------------------------
	Progress and connecting.
-----------------------------------------------------------------------------*/

//
// Draw a frame without the player's screen flash.
//
void UGameEngine::PaintProgress()
{
	guard(PaintProgress);

	FVector LoadFog(0,0,0);
	FVector LoadScale(0,0,0);
	UViewport* Viewport=Client->Viewports(0);
	Exchange(Viewport->Actor->FlashFog,LoadFog);
	Exchange(Viewport->Actor->FlashScale,LoadScale);
	Draw( Viewport );
	Exchange(Viewport->Actor->FlashFog,LoadFog);
	Exchange(Viewport->Actor->FlashScale,LoadScale);

	unguard;
}

INT UGameEngine::ChallengeResponse( INT Challenge )
{
	guard(UGameEngine::ChallengeResponse);
	return (Challenge*237) ^ (0x93fe92Ce) ^ (Challenge>>16) ^ (Challenge<<16);
	unguard;
}

void UGameEngine::UpdateConnectingMessage()
{
	guard(UGameEngine::UpdateConnectingMessage);
	if( GPendingLevel && Client && Client->Viewports.Num() )
	{
		APlayerPawn* Actor = Client->Viewports(0)->Actor;
		if( Actor->ProgressTimeOut<Actor->Level->TimeSeconds )
		{
			TCHAR Msg1[256], Msg2[256];
			if( GPendingLevel->DemoRecDriver )
			{
				appSprintf( Msg1, TEXT("") );
				appSprintf( Msg2, *GPendingLevel->URL.Map );
			}
			else
			{
				appSprintf( Msg1, LocalizeProgress("ConnectingText") );
				appSprintf( Msg2, LocalizeProgress("ConnectingURL"), *GPendingLevel->URL.Host, *GPendingLevel->URL.Map );
			}
			SetProgress( Msg1, Msg2, 60.f );
		}
	}
	unguard;
}
void UGameEngine::BuildServerMasterMap( UNetDriver* NetDriver, ULevel* InLevel )
{
	guard(UGameEngine::BuildServerMasterMap);
	check(NetDriver);
	check(InLevel);
	BeginLoad();
	{
		// The level's package.
		check(InLevel->GetLinker());
		NetDriver->MasterMap->AddLinker( InLevel->GetLinker() );

		// The packages the server wants clients to have.
		for( INT i=0; i<ServerPackages.Num(); i++ )
		{
			debugf( TEXT("Server Package: %s"), *ServerPackages(i) );
			ULinkerLoad* Linker = GetPackageLinker( NULL, *ServerPackages(i), LOAD_NoFail, NULL, NULL );
			if( NetDriver->MasterMap->AddLinker( Linker )==INDEX_NONE )
				debugf( TEXT("   (server-side only)") );
		}

		// The game's package.
		check(InLevel->GetLevelInfo());
		check(InLevel->GetLevelInfo()->Game);
		check(InLevel->GetLevelInfo()->Game->GetClass()->GetLinker());
		NetDriver->MasterMap->AddLinker( InLevel->GetLevelInfo()->Game->GetClass()->GetLinker() );

		NetDriver->MasterMap->Compute();
	}
	EndLoad();
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting and stopping.
-----------------------------------------------------------------------------*/

UGameEngine::UGameEngine()
: LastURL(TEXT(""))
, ServerActors( E_NoInit )
, ServerPackages( E_NoInit )
{}

//
// Register the configurable properties.
//
void UGameEngine::StaticConstructor()
{
	guard(UGameEngine::StaticConstructor);

	UArrayProperty* A = new(GetClass(),TEXT("ServerActors"),RF_Public)UArrayProperty( CPP_PROPERTY(ServerActors), TEXT("Settings"), CPF_Config );
	A->Inner = new(A,TEXT("StrProperty0"),RF_Public)UStrProperty;

	UArrayProperty* B = new(GetClass(),TEXT("ServerPackages"),RF_Public)UArrayProperty( CPP_PROPERTY(ServerPackages), TEXT("Settings"), CPF_Config );
	B->Inner = new(B,TEXT("StrProperty0"),RF_Public)UStrProperty;

	unguard;
}

//
// Start the engine and enter the first level.
//
void UGameEngine::Init()
{
	guard(UGameEngine::Init);
	check(sizeof(*this)==GetClass()->GetPropertiesSize());

	UEngine::Init();

	GLevel = NULL;
	appCleanFileCache();

	if( GIsClient )
	{
		// Create the client.
		UClass* ClientClass = StaticLoadClass( UClient::StaticClass(), NULL, TEXT("ini:Engine.Engine.ViewportManager"), NULL, LOAD_NoFail, NULL );
		Client = ConstructObject<UClient>( ClientClass );
		Client->Init( this );

		// Create the renderer.
		UClass* RenderClass = StaticLoadClass( URenderBase::StaticClass(), NULL, TEXT("ini:Engine.Engine.Render"), NULL, LOAD_NoFail, NULL );
		Render = ConstructObject<URenderBase>( RenderClass );
		Render->Init( this );
	}

	// The entry level comes first.
	FString Error;
	if( Client )
	{
		if( !LoadMap( FURL(TEXT("Entry")), NULL, NULL, Error ) )
			appErrorf( LocalizeError("FailedBrowse"), TEXT("Entry"), *Error );
		Exchange( GLevel, GEntry );
	}

	// The defaults of the player's URL.
	FURL DefaultURL;
	DefaultURL.LoadURLConfig( TEXT("StandardPlayer"), TEXT("User") );

	// Go where the command line says, or to the default map.
	TCHAR Parm[4096]=TEXT("");
	const TCHAR* Tmp = appCmdLine();
	if
	(	!ParseToken( Tmp, Parm, ARRAY_COUNT(Parm), 0 )
	||	(appStricmp(Parm,TEXT("SERVER"))==0 && !ParseToken( Tmp, Parm, ARRAY_COUNT(Parm), 0 ))
	||	Parm[0]=='-' )
		appStrcpy( Parm, *FURL::DefaultLocalMap );
	FURL URL( &DefaultURL, Parm, TRAVEL_Partial );
	if( !URL.Valid )
		appErrorf( LocalizeError("InvalidUrl"), Parm );
	UBOOL Success = Browse( URL, NULL, Error );

	// While a connection is pending, start in the default map.
	if( !Success && Error==TEXT("") && appStricmp( Parm, *FURL::DefaultLocalMap )!=0 )
		Success = Browse( FURL(&DefaultURL,*FURL::DefaultLocalMap,TRAVEL_Partial), NULL, Error );
	if( !Success )
		appErrorf( LocalizeError("FailedBrowse"), Parm, *Error );

	// Open a window.
	if( Client )
	{
		UInput::StaticInitInput();
		UViewport* Viewport = Client->NewViewport( NAME_None );

		// Create the console.
		UClass* ConsoleClass = StaticLoadClass( UConsole::StaticClass(), NULL, TEXT("ini:Engine.Engine.Console"), NULL, LOAD_NoFail, NULL );
		Viewport->Console = ConstructObject<UConsole>( ConsoleClass );
		Viewport->Console->_Init( Viewport );

		// Create the player.
		FString Error;
		if( !GLevel->SpawnPlayActor( Viewport, ROLE_SimulatedProxy, URL, Error ) )
			appErrorf( TEXT("%s"), *Error );
		Viewport->Input->Init( Viewport );
		Viewport->OpenWindow( 0, 0, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE );
		InitAudio();
		if( Audio )
			Audio->SetViewport( Viewport );
	}
	debugf( NAME_Init, TEXT("Game engine initialized") );

	unguard;
}

//
// Stop the engine.
//
void UGameEngine::Destroy()
{
	guard(UGameEngine::Destroy);

	if( GPendingLevel )
		CancelPending();
	GLevel = NULL;
	GFrameMetrics.EndMap();
	debugf( NAME_Exit, TEXT("Game engine shut down") );

	Super::Destroy();
	unguard;
}

//
// Show two lines on the screen for a while.
//
void UGameEngine::SetProgress( const TCHAR* Str1, const TCHAR* Str2, FLOAT Seconds )
{
	guard(UGameEngine::SetProgress);
	if( Client && Client->Viewports.Num() )
	{
		APlayerPawn* Actor = Client->Viewports(0)->Actor;
		if( Seconds==-1.0 )
		{
			// The server wants a newer version.
			Actor->eventShowUpgradeMenu();
		}
		Actor->ProgressMessage[0] = Str1;
		Actor->ProgressColor[0].R = 255;
		Actor->ProgressColor[0].G = 255;
		Actor->ProgressColor[0].B = 255;

		Actor->ProgressMessage[1] = Str2;
		Actor->ProgressColor[1].R = 255;
		Actor->ProgressColor[1].G = 255;
		Actor->ProgressColor[1].B = 255;

		Actor->ProgressTimeOut    = Actor->Level->TimeSeconds + Seconds;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Command line.
-----------------------------------------------------------------------------*/

UBOOL UGameEngine::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UGameEngine::Exec);
	const TCHAR* Str=Cmd;
	if( ParseCommand( &Str, TEXT("PANACEA") ) || ParseCommand( &Str, TEXT("ELIXIR") ) )
	{
		// Allow cheating.
		GCheatsAllowed = 1;
		GLevel->Unknown2E4 = 1;
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("KILLSOUND") ) )
	{
		if( Audio )
			Audio->SetViewport( Audio->GetViewport() );
		return 1;
	}
	else if( GCheatsAllowed && ParseCommand( &Str, TEXT("OPEN") ) )
	{
		FString Error;
		if( !Browse( FURL(&LastURL,Str,TRAVEL_Partial), NULL, Error ) && Error!=TEXT("") )
			Ar.Logf( TEXT("Open failed: %s"), *Error );
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("START") ) )
	{
		FString Error;
		if( !Browse( FURL(&LastURL,Str,TRAVEL_Absolute), NULL, Error ) && Error!=TEXT("") )
			Ar.Logf( TEXT("Start failed: %s"), *Error );
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("SERVERTRAVEL") ) && (GIsServer && !GIsClient) )
	{
		GLevel->GetLevelInfo()->eventServerTravel(Str,0);
		return 1;
	}
	else if( (GIsServer && !GIsClient) && ParseCommand( &Str, TEXT("SAY") ) )
	{
		GLevel->GetLevelInfo()->eventBroadcastMessage(Str,1,NAME_None);
		return 1;
	}
	else if( ParseCommand(&Str, TEXT("DISCONNECT")) )
	{
		FString Error;
		if( !Browse( FURL(&LastURL,TEXT("?failed"),TRAVEL_Absolute), NULL, Error ) && Error!=TEXT("") )
			Ar.Logf( TEXT("Disconnect failed: %s"), *Error );
		return 1;
	}
	else if( ParseCommand(&Str, TEXT("RECONNECT")) )
	{
		FString Error;
		if( !Browse( FURL(LastURL), NULL, Error ) && Error!=TEXT("") )
			Ar.Logf( TEXT("Reconnect failed: %s"), *Error );
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("GETCURRENTTICKRATE") ) )
	{
		Ar.Logf( TEXT("%f"), CurrentTickRate );
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("GETMAXTICKRATE") ) )
	{
		Ar.Logf( TEXT("%f"), GetMaxTickRate() );
		return 1;
	}
	else if( ParseCommand( &Str, TEXT("GSPYLITE") ) )
	{
		FString Error;
		appLaunchURL( TEXT("GSpyLite.exe"), TEXT(""), &Error );
		return 1;
	}
	else if( ParseCommand(&Str,TEXT("SAVEGAME")) )
	{
		ParseNext( &Str );
		SaveGame( Str );
		return 1;
	}
	else if( ParseCommand( &Cmd, TEXT("CANCEL") ) )
	{
		if( GPendingLevel )
			SetProgress( LocalizeProgress("CancelledConnect"), TEXT(""), 2.f );
		else
			SetProgress( TEXT(""), TEXT(""), 0.f );
		CancelPending();
		return 1;
	}
	else if( GLevel && GLevel->Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else if( GLevel && GLevel->GetLevelInfo()->Game && GLevel->GetLevelInfo()->Game->ScriptConsoleExec(Cmd,Ar,NULL) )
	{
		return 1;
	}
	else if( UEngine::Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Serialization.
-----------------------------------------------------------------------------*/

void UGameEngine::Serialize( FArchive& Ar )
{
	guard(UGameEngine::Serialize);
	Super::Serialize( Ar );

	Ar << GLevel << GEntry << GPendingLevel;

	unguardobj;
}

/*-----------------------------------------------------------------------------
	Entering games.
-----------------------------------------------------------------------------*/

//
// Give up on the pending level.
//
void UGameEngine::CancelPending()
{
	guard(UGameEngine::CancelPending);
	if( GPendingLevel )
	{
		delete GPendingLevel;
		GPendingLevel = NULL;
	}
	unguard;
}

//
// Give every viewport a player in the level.
//
static void MatchViewportsToActors( UClient* Client, ULevel* Level, const FURL& URL )
{
	guard(MatchViewportsToActors);
	for( INT i=0; i<Client->Viewports.Num(); i++ )
	{
		FString Error;
		UViewport* Viewport = Client->Viewports(i);
		debugf( NAME_Log, TEXT("Spawning new actor for Viewport %s"), Viewport->GetName() );
		if( !Level->SpawnPlayActor( Viewport, ROLE_SimulatedProxy, URL, Error ) )
			appErrorf( TEXT("%s"), *Error );
	}
	unguardf(( TEXT("(%s)"), *Level->URL.Map ));
}

//
// Go to a URL. Returns whether that's done.
//
UBOOL UGameEngine::Browse( FURL URL, const TMap<FString,FString>* TravelInfo, FString& Error )
{
	guard(UGameEngine::Browse);
	Error = TEXT("");
	const TCHAR* Option;

	// A link file names the server.
	const TCHAR* LinkStr = TEXT(".unreal");
	if( appStrstr(*URL.Map,LinkStr)-*URL.Map==appStrlen(*URL.Map)-appStrlen(LinkStr) )
	{
		debugf( TEXT("Link: %s"), *URL.Map );
		FString NewUrlString;
		if( GConfig->GetString( TEXT("Link"), TEXT("Server"), NewUrlString, *URL.Map ) )
		{
			URL = FURL( NULL, *NewUrlString, TRAVEL_Absolute );
		}
		else
		{
			guard(InvalidLink);
			Error = FString::Printf( LocalizeError("InvalidLink"), *URL.Map );
			unguard;
			return 0;
		}
	}

	debugf( TEXT("Browse: %s"), *URL.String() );
	if( !URL.Valid )
	{
		guard(UnknownURL);
		Error = FString::Printf( LocalizeError("InvalidUrl"), *URL.String() );
		unguard;
		return 0;
	}
	else if( URL.HasOption(TEXT("failed")) || URL.HasOption(TEXT("entry")) )
	{
		// Back to the entry level.
		guard(FailedURL);
		debugf( NAME_Log, LocalizeError("AbortToEntry") );
		if( GLevel && GLevel!=GEntry )
		{
			if( GLevel->BrushTracker )
			{
				delete GLevel->BrushTracker;
				GLevel->BrushTracker = NULL;
			}
			ResetLoaders( GLevel->GetOuter(), 1, 0 );
		}
		NotifyLevelChange();
		GLevel = GEntry;
		GLevel->GetLevelInfo()->LevelAction = LEVACT_None;
		check(Client && Client->Viewports.Num());
		MatchViewportsToActors( Client, GLevel, URL );
		if( Audio )
			Audio->SetViewport( Audio->GetViewport() );
		if( URL.HasOption(TEXT("failed")) )
		{
			if( !GPendingLevel )
				SetProgress( LocalizeError("ConnectionFailed"), TEXT(""), 6.f );
		}
		unguard;
		return 1;
	}
	else if( URL.HasOption(TEXT("pop")) )
	{
		// Back to the level that was left.
		guard(PopURL);
		if( GLevel && GLevel->GetLevelInfo()->HubStackLevel>0 )
		{
			TCHAR Filename[256], SavedPortal[256];
			appSprintf( Filename, TEXT("%s\\Game%i.usa"), *GSys->SavePath, GLevel->GetLevelInfo()->HubStackLevel-1 );
			appStrcpy( SavedPortal, *URL.Portal );
			URL = FURL( &URL, Filename, TRAVEL_Partial );
			URL.Portal = SavedPortal;
		}
		else return 0;
		unguard;
	}
	else if( URL.HasOption(TEXT("restart")) )
	{
		guard(RestartURL);
		URL = LastURL;
		unguard;
	}
	else if( (Option=URL.GetOption(TEXT("load="),NULL))!=NULL )
	{
		// Load a saved game.
		guard(LoadURL);
		FString Error, Temp=FString::Printf( TEXT("%s\\%s?load"), *GSys->SavePath, Option );
		if( appStrcmp( TEXT("QuickSave.dsa"), Option )==0 )
		{
			// There may be no quick save yet.
			FString File=FString::Printf( TEXT("%s\\%s"), *GSys->SavePath, Option );
			debugf( *File );
			if( GFileManager->FileSize(*File)<=0 )
			{
				GLevel->GetLevelInfo()->Player->myHUD->eventHudEvent( 1010 );
				return 0;
			}
		}
		if( LoadMap(FURL(&LastURL,*Temp,TRAVEL_Partial),NULL,NULL,Error) )
		{
			GLevel->GetLevelInfo()->Pauser = TEXT("");

			// Take the saved levels of the hub along.
			INT i;
			for( i=0; i<GLevel->GetLevelInfo()->HubStackLevel; i++ )
			{
				TCHAR Src[256], Dest[256];
				appSprintf( Src, TEXT("%s\\Save%i%i.usa"), *GSys->SavePath, appAtoi(Option), i );
				appSprintf( Dest, TEXT("%s\\Game%i.usa"), *GSys->SavePath, i );
				GFileManager->Copy( Src, Dest );
			}
			while( 1 )
			{
				Temp = FString::Printf( TEXT("%s\\Game%i.usa"), *GSys->SavePath, i++ );
				if( GFileManager->FileSize(*Temp)<=0 )
					break;
				GFileManager->Delete( *Temp );
			}
			LastURL = GLevel->URL;
			return 1;
		}
		else return 0;
		unguard;
	}

	// The other URLs.
	if( URL.IsLocalInternal() )
	{
		// A map here.
		guard(LocalMapURL);
		return LoadMap( URL, NULL, TravelInfo, Error )!=NULL;
		unguard;
	}
	else if( URL.IsInternal() && GIsClient )
	{
		// A server.
		guard(NetworkURL);
		if( GPendingLevel )
			CancelPending();
		GPendingLevel = new UNetPendingLevel( this, URL );
		if( !GPendingLevel->NetDriver )
		{
			SetProgress( TEXT("Networking Failed"), *GPendingLevel->Error, 6.f );
			delete GPendingLevel;
			GPendingLevel = NULL;
		}
		unguard;
		return 0;
	}
	else if( URL.IsInternal() )
	{
		// A server can't go to a server.
		guard(InvalidURL);
		Error = LocalizeError("ServerOpen");
		unguard;
		return 0;
	}
	else
	{
		// Some other program's.
		guard(ExternalURL);
		appLaunchURL( *URL.String(), TEXT(""), &Error );
		unguard;
		return 0;
	}
	unguard;
}

//
// Tell the console that the level is changing.
//
void UGameEngine::NotifyLevelChange()
{
	guard(UGameEngine::NotifyLevelChange);
	if( Client && Client->Viewports.Num() && Client->Viewports(0)->Console )
		Client->Viewports(0)->Console->eventNotifyLevelChange();
	unguard;
}

//
// Load a map and start play in it. Returns the level, or NULL if that failed.
//
ULevel* UGameEngine::LoadMap( const FURL& URL, UPendingLevel* Pending, const TMap<FString,FString>* TravelInfo, FString& Error )
{
	guard(UGameEngine::LoadMap);
	Error = TEXT("");
	debugf( NAME_Log, TEXT("LoadMap: %s"), *URL.String() );
	FTime LoadStart = appRealSeconds();
	GInitRunaway();

	// Remember how deep in the hub the current level is.
	INT SavedHubStackLevel = GLevel ? GLevel->GetLevelInfo()->HubStackLevel : 0;

	// Show that it's loading.
	guard(LoadingScreen);
	if( Client && Client->Viewports.Num() && GLevel )
	{
		GLevel->GetLevelInfo()->LevelAction = LEVACT_Loading;
		GLevel->GetLevelInfo()->Pauser = TEXT("");
		if( Client->Viewports(0)->Actor )
			Client->Viewports(0)->Actor->bShowMenu = 0;
		bFastForward = 0;
		PaintProgress();
		if( Audio )
			Audio->SetViewport( Audio->GetViewport() );
		GLevel->GetLevelInfo()->LevelAction = LEVACT_None;
	}
	unguard;

	// The server's packages.
	UPackageMap* PackageMap = NULL;
	if( Pending )
		PackageMap = Pending->GetDriver()->ServerConnection->PackageMap;

	// See that everything is there.
	UObject* MapParent = NULL;
	guard(VerifyPackages);
	try
	{
		BeginLoad();
		if( Pending )
		{
			INT i;
			for( i=0; i<PackageMap->List.Num(); i++ )
				PackageMap->List(i).Linker = GetPackageLinker
				(
					PackageMap->List(i).Parent,
					NULL,
					LOAD_Verify | LOAD_Forgiving | LOAD_NoVerify,
					NULL,
					&PackageMap->List(i).Guid
				);
			for( i=0; i<PackageMap->List.Num(); i++ )
				VerifyLinker( PackageMap->List(i).Linker );
			if( PackageMap->List.Num() )
				MapParent = PackageMap->List(0).Parent;
		}
		LoadObject<ULevel>( MapParent, TEXT("MyLevel"), *URL.Map, LOAD_Verify | LOAD_Forgiving, NULL );
		EndLoad();
	}
	catch( TCHAR* CatchError )
	{
		// Stay where we are.
		EndLoad();
		Error = CatchError;
		debugf( NAME_Log, TEXT("LoadMap: %s failed: %s"), *URL.Map, CatchError );
		SetProgress( LocalizeError("UrlFailed",TEXT("Core")), CatchError, 6.f );
		return NULL;
	}
	unguard;

	// The frames on the old level go in the log.
	GFrameMetrics.EndMap();

	// The old level's console may want to know.
	guard(NotifyLevelChange);
	if( GLevel )
		NotifyLevelChange();
	unguard;

	// Take the players off the viewports.
	guard(DissociateViewports);
	if( Client )
	{
		for( INT i=0; i<Client->Viewports.Num(); i++ )
		{
			APlayerPawn* Actor          = Client->Viewports(i)->Actor;
			ULevel*      Level          = Actor->GetLevel();
			Actor->Player               = NULL;
			Client->Viewports(i)->Actor = NULL;
			Level->DestroyActor( Actor );
		}
	}
	unguard;

	// Shut the old level down.
	guard(ExitLevel);
	if( GLevel )
	{
		ResetLoaders( GLevel->GetOuter(), 1, 0 );
		if( GLevel->BrushTracker )
		{
			delete GLevel->BrushTracker;
			GLevel->BrushTracker = NULL;
		}
		if( GLevel->NetDriver )
		{
			delete GLevel->NetDriver;
			GLevel->NetDriver = NULL;
		}
		if( GLevel->DemoRecDriver )
		{
			delete GLevel->DemoRecDriver;
			GLevel->DemoRecDriver = NULL;
		}
		if( URL.HasOption(TEXT("push")) )
		{
			// Save it to come back to.
			GLevel->CleanupDestroyed( 1 );
			TCHAR Filename[256];
			appSprintf( Filename, TEXT("%s\\Game%i.usa"), *GSys->SavePath, SavedHubStackLevel );
			SavePackage( GLevel->GetOuter(), GLevel, 0, Filename, GLog );
		}
		GLevel = NULL;
	}
	unguard;

	// Load the new one.
	guard(LoadLevel);
	GLevel = LoadObject<ULevel>( MapParent, TEXT("MyLevel"), *URL.Map, LOAD_NoFail, NULL );
	unguard;

	if( Pending )
	{
		// Playing a pending level alone is like playing it here.
		if( Pending->LonePlayer )
			Pending = NULL;

		// Tell the server which versions of its packages are here.
		PackageMap->Compute();
		for( INT i=0; i<PackageMap->List.Num(); i++ )
			if( PackageMap->List(i).LocalGeneration!=PackageMap->List(i).RemoteGeneration )
				Pending->NetDriver->ServerConnection->Logf( TEXT("HAVE GUID=%s GEN=%i"), PackageMap->List(i).Guid.String(), PackageMap->List(i).LocalGeneration );
	}

	// See that script and C++ agree.
	guard(VerifyClasses);
	VERIFY_CLASS_OFFSET( A, Actor,       Owner         );
	VERIFY_CLASS_OFFSET( A, Actor,       TimerCounter  );
	VERIFY_CLASS_OFFSET( A, PlayerPawn,  Player        );
	VERIFY_CLASS_OFFSET( A, PlayerPawn,  MaxStepHeight );
	unguard;

	check(GLevel);
	ALevelInfo* Info = GLevel->GetLevelInfo();
	Info->ComputerName = appComputerName();

	// How deep in the hub this level is.
	guard(ProcessHubStack);
	Info->HubStackLevel
	=	URL.HasOption(TEXT("load")) ? Info->HubStackLevel
	:	URL.HasOption(TEXT("push")) ? SavedHubStackLevel+1
	:	URL.HasOption(TEXT("pop" )) ? Max(SavedHubStackLevel-1,0)
	:	URL.HasOption(TEXT("peer")) ? SavedHubStackLevel
	:	                              0;
	unguard;

	// Take over the pending level's connection.
	guard(ActivatePending);
	if( Pending )
	{
		check(Pending==GPendingLevel);

		GLevel->NetDriver = Pending->NetDriver;
		if( GLevel->NetDriver )
			GLevel->NetDriver->Notify = GLevel;

		GLevel->DemoRecDriver = Pending->DemoRecDriver;
		if( GLevel->DemoRecDriver )
			GLevel->DemoRecDriver->Notify = GLevel;

		GLevel->GetLevelInfo()->NetMode = NM_Client;
	}
	else check(!GLevel->NetDriver);
	unguard;

	// Set the level up.
	guard(InitLevel);
	if( !URL.GetOption(TEXT("load"),NULL) )
		GLevel->URL = URL;
	Info->EngineVersion = FString::Printf( TEXT("%i"), ENGINE_VERSION );
	Info->BuildVersion  = FString::Printf( TEXT("%i"), 102 );
	Info->MinNetVersion = FString::Printf( TEXT("%i"), ENGINE_MIN_NET_VERSION );
	GLevel->Engine = this;
	if( TravelInfo )
		GLevel->TravelInfo = *TravelInfo;
	unguard;

	// Throw away what the old level used.
	guard(Cleanup);
	if( appStricmp(GLevel->GetOuter()->GetName(),TEXT("Entry"))!=0 )
	{
		Flush();
		{for( TObjectIterator<AActor> It; It; ++It )
			if( It->IsIn(GLevel->GetOuter()) )
				It->SetFlags( RF_EliminateObject );}
		{for( INT i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->Actors(i)->ClearFlags( RF_EliminateObject );}
		{for( INT i=0; i<GLevel->Ghosts.Num(); i++ )
			GLevel->Ghosts(i)->ClearFlags( RF_EliminateObject );}
		CollectGarbage( RF_Native );
	}
	unguard;

	// Connect the meshes and the actors' states of them.
	guard(InitC3DMeshAfterLoadMap);
	for( TObjectIterator<UMesh> It; It; ++It )
	{
		UMesh* Mesh = *It;
		if( Mesh->C3DMesh )
			C3DSetupAltMeshPointers( *Mesh->C3DMesh );
	}
	{for( INT i=0; i<GLevel->Actors.Num(); i++ )
	{
		AActor* Actor = GLevel->Actors(i);
		if( Actor && !Actor->bDeleteMe && Actor->Mesh && Actor->Mesh->C3DMesh )
			C3DValidateMeshState( Actor );
	}}
	{for( INT i=0; i<GLevel->Ghosts.Num(); i++ )
	{
		AActor* Actor = GLevel->Ghosts(i);
		if( Actor && !Actor->bDeleteMe && Actor->Mesh && Actor->Mesh->C3DMesh )
			C3DValidateMeshState( Actor );
	}}
	unguard;

	// Build the collision hash.
	GLevel->SetActorCollision( 1 );

	// Find how many zones apart the zones are, for damping sounds.
	guard(SetupZoneTable);
	QWORD OldConvConn[64];
	QWORD ConvConn[64];
	INT i;
	for( i=0; i<64; i++ )
	{
		for( INT j=0; j<64; j++ )
		{
			OldConvConn[i] = GLevel->Model->Zones[i].Connectivity;
			if( i == j )
				GLevel->ZoneDist[i][j] = 0;
			else
				GLevel->ZoneDist[i][j] = 255;
		}
	}
	for( i=1; i<64; i++ )
	{
		INT j;
		for( j=0; j<64; j++ )
			for( INT k=0; k<64; k++ )
				if( (GLevel->ZoneDist[j][k] > i) && ((OldConvConn[j] & ((QWORD)1 << k)) != 0) )
					GLevel->ZoneDist[j][k] = i;
		for( j=0; j<64; j++ )
			ConvConn[j] = 0;
		for( j=0; j<64; j++ )
			for( INT k=0; k<64; k++ )
				if( (OldConvConn[j] & ((QWORD)1 << k)) != 0 )
					ConvConn[j] = ConvConn[j] | OldConvConn[k];
		for( j=0; j<64; j++ )
			OldConvConn[j] = ConvConn[j];
	}
	unguard;

	GLevel->UpdateTime(Info);

	// Create the game.
	TCHAR Options[1024]=TEXT("");
	TCHAR GameClassName[256]=TEXT("");
	FString Error=TEXT("");
	guard(InitGameInfo);
	for( INT i=0; i<URL.Op.Num(); i++ )
	{
		appStrcat( Options, TEXT("?") );
		appStrcat( Options, *URL.Op(i) );
		Parse( *URL.Op(i), TEXT("GAME="), GameClassName, ARRAY_COUNT(GameClassName) );
	}
	if( GLevel->IsServer() && !Info->Game )
	{
		// Its class may be in the URL, the level or the configuration.
		UClass* GameClass=NULL;
		if( !GameClassName[0] )
		{
			GameClass=Info->DefaultGameType;
			if( !GameClass )
				GameClass = StaticLoadClass( AGameInfo::StaticClass(), NULL, Client ? TEXT("ini:Engine.Engine.DefaultGame") : TEXT("ini:Engine.Engine.DefaultServerGame"), NULL, LOAD_NoFail, PackageMap );
		}
		else GameClass = StaticLoadClass( AGameInfo::StaticClass(), NULL, GameClassName, NULL, LOAD_NoFail, PackageMap );

		debugf( NAME_Log, TEXT("Game class is '%s'"), GameClass->GetName() );
		Info->Game = (AGameInfo*)GLevel->SpawnActor( GameClass );
		check(Info->Game!=NULL);
	}
	unguard;

	// Clients may join from here on.
	guard(Listen);
	if( !Client || URL.HasOption(TEXT("Listen")) )
	{
		if( GPendingLevel )
		{
			guard(CancelPendingForListen);
			check(!Pending);
			delete GPendingLevel;
			GPendingLevel = NULL;
			unguard;
		}
		FString Error;
		if( !GLevel->Listen( Error ) )
			appErrorf( LocalizeError("ServerListen"), *Error );
	}
	unguard;

	Info->bHighDetailMode = 1;

	// Start play.
	guard(BeginPlay);
	GLevel->iFirstDynamicActor = 0;
	if( !Info->bBegunPlay )
	{
		debugf( NAME_Log, TEXT("Bringing %s up for play (%i)..."), GLevel->GetFullName(), appRound(GetMaxTickRate()) );
		GLevel->TimeSeconds = 0;
		GLevel->AnimTime = 0;
		GLevel->GetLevelInfo()->TimeSeconds = 0;
		GLevel->GetLevelInfo()->NoPauseTimeSeconds = 0;

		// Find the level's name, and the mission the name starts with.
		FString Mission;
		TCHAR* LevelName = (TCHAR*)GLevel->GetFullName() + 6;
		if( appStrncmp( LevelName, TEXT("Autoplay"), 8 )==0 && Info->LevelName.Len()>0 )
		{
			Mission = Info->LevelName.Left(3);
		}
		else
		{
			TCHAR* Dot = appStrchr( LevelName, '.' );
			if( Dot )
				*Dot = 0;
			Info->LevelName = LevelName;
			if( appToUpper(LevelName[0])=='M' && appIsDigit(LevelName[1]) && appIsDigit(LevelName[2]) )
				Mission = FString(LevelName).Left(3);
		}

		// Read the dialog for every level, and this level's or mission's.
		if( FString(GLevel->GetFullName()).Mid(6,5).Caps()!=TEXT("ENTRY") )
			GLevel->Dialog.ParseDialogFile( TEXT("GEN_Dialogue.txt") );
		if( Info->DialogFile.Len()>0 )
			GLevel->Dialog.ParseDialogFile( *(Info->DialogFile + TEXT(".txt")) );
		else if( Mission.Len()==3 )
			GLevel->Dialog.ParseDialogFile( FString(Mission + TEXT("_Dialogue.txt")) );
		debugf( TEXT("LEVEL NAME: %s"), *Info->LevelName );

		// No sounds are playing.
		while( GLevel->AudioTracker.Playing.Num()>0 )
			GLevel->AudioTracker.Playing.Remove(0);

		// Report actors that are there twice.
		INT i;
		for( i=0; i<GLevel->Actors.Num(); i++ )
		{
			AActor* Actor = GLevel->Actors(i);
			if( Actor && !Actor->IsBrush() )
			{
				for( INT j=i+1; j<GLevel->Actors.Num(); j++ )
				{
					if( GLevel->Actors(j) )
					{
						if( GLevel->Actors(i)==GLevel->Actors(j) )
							debugf( TEXT("ACTOR ERROR: Duplicate entries in the actor array point to the same actor '%s'"), GLevel->Actors(i)->GetName() );
						else if( GLevel->Actors(i)->GetClass()==GLevel->Actors(j)->GetClass() && GLevel->Actors(i)->Location==GLevel->Actors(j)->Location )
							debugf( TEXT("ACTOR ERROR: Duplicate actors ('%s' and '%s') found occupying same world location (JumpPos %d %d %d)"), GLevel->Actors(i)->GetName(), GLevel->Actors(j)->GetName(), appRound(GLevel->Actors(j)->Location.X), appRound(GLevel->Actors(j)->Location.Y), appRound(GLevel->Actors(j)->Location.Z) );
					}
				}
			}
		}

		// Nothing touches anything yet.
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				for( INT j=0; j<ARRAY_COUNT(GLevel->Actors(i)->Touching); j++ )
					GLevel->Actors(i)->Touching[j] = NULL;

		// Put the actors away that start as ghosts.
		for( i=0; i<GLevel->Actors.Num(); i++ )
		{
			if( GLevel->Actors(i) )
			{
				if( GLevel->Actors(i)->bIsGhost )
				{
					GLevel->Actors(i)->bIsGhost = 0;
					GLevel->MakeGhostActor( GLevel->Actors(i) );
				}
				else GLevel->Actors(i)->bHighDetail = 0;
			}
		}

		// A client keeps the actors it can simulate.
		if( !GLevel->IsServer() )
		{
			for( i=0; i<GLevel->Actors.Num(); i++ )
			{
				AActor* Actor = GLevel->Actors(i);
				if( Actor )
				{
					if( Actor->bStatic || Actor->bNoDelete )
						Exchange( Actor->Role, Actor->RemoteRole );
					else
						GLevel->DestroyActor( Actor );
				}
			}
		}

		// Start the scripts.
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->Actors(i)->InitExecution();
		Info->bBegunPlay = 1;
		Info->bStartup = 1;

		// Tell everyone.
		if( Info->Game )
			Info->Game->eventInitGame( Options, Error );
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->Actors(i)->eventSetInitialState();
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->Actors(i)->eventPreBeginPlay();
		for( i=0; i<GLevel->Actors.Num(); i++ )
		{
			if( GLevel->Actors(i) )
			{
				GLevel->Actors(i)->eventBeginPlay();
				if( !GIsEditor )
					GLevel->Actors(i)->bHasBegunPlay = 1;
			}
		}
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->SetActorZone( GLevel->Actors(i), 1, 1 );
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( GLevel->Actors(i) )
				GLevel->Actors(i)->eventPostBeginPlay();

		// Attach actors to the ones they name, or to what they stand on.
		for( i=0; i<GLevel->Actors.Num(); i++ )
		{
			if( GLevel->Actors(i) )
			{
				if( GLevel->Actors(i)->AttachTag != NAME_None )
				{
					for( INT j=0; j<GLevel->Actors.Num(); j++ )
					{
						if( GLevel->Actors(j) && (GLevel->Actors(j)->Tag == GLevel->Actors(i)->AttachTag) )
						{
							GLevel->Actors(i)->SetBase(GLevel->Actors(j), 0);
							break;
						}
					}
				}
				else if( !GLevel->Actors(i)->Base && GLevel->Actors(i)->bCollideWorld
				 && (GLevel->Actors(i)->IsA(ADecoration::StaticClass()) || GLevel->Actors(i)->IsA(AInventory::StaticClass()) || GLevel->Actors(i)->IsA(APawn::StaticClass()))
				 &&	((GLevel->Actors(i)->Physics == PHYS_None) || (GLevel->Actors(i)->Physics == PHYS_Rotating)) )
				{
					 GLevel->Actors(i)->FindBase();
					 if( GLevel->Actors(i)->Base == Info )
						 GLevel->Actors(i)->SetBase(NULL, 0);
				}
			}
		}
		Info->bStartup = 0;
	}
	else
	{
		// A saved game goes on from where it was.
		GLevel->TimeSeconds = GLevel->GetLevelInfo()->TimeSeconds;
		GLevel->AnimTime = GLevel->GetLevelInfo()->NoPauseTimeSeconds;
		if( GLevel->GetLevelInfo()->Player )
			GLevel->GetLevelInfo()->Player->bJustLoaded = 1;
	}
	unguard;

	guard(InitDialog);
	GLevel->Dialog.InitDialog( GLevel );
	unguard;

	// Put the static actors first.
	guard(Rearrange);
	TArray<AActor*> Actors;
	Actors.AddItem(GLevel->Actors(0));
	Actors.AddItem(GLevel->Actors(1));
	INT i;
	for( i=2; i<GLevel->Actors.Num(); i++ )
		if( GLevel->Actors(i) && GLevel->Actors(i)->bStatic )
			Actors.AddItem( GLevel->Actors(i) );
	GLevel->iFirstDynamicActor=Actors.Num();
	for( i=2; i<GLevel->Actors.Num(); i++ )
		if( GLevel->Actors(i) && !GLevel->Actors(i)->bStatic )
			Actors.AddItem( GLevel->Actors(i) );
	GLevel->Actors.Empty();
	GLevel->Actors.Add( Actors.Num() );
	for( i=0; i<Actors.Num(); i++ )
		GLevel->Actors(i) = Actors(i);
	unguard;

	// Set the client up for it.
	guard(ClientInit);
	if( Client )
	{
		MatchViewportsToActors( Client, GLevel->IsServer() ? GLevel : GEntry, URL );

		if( appStricmp(GLevel->GetOuter()->GetName(),TEXT("Entry"))!=0 )
			GLevel->BrushTracker = GNewBrushTracker( GLevel );

		if( Audio )
			Audio->SetViewport( Audio->GetViewport() );

		for( INT i=0; i<Client->Viewports.Num(); i++ )
		{
			UViewport* Viewport = Client->Viewports(i);
			Viewport->Input->ResetInput();
			if( Viewport->RenDev )
				Viewport->RenDev->Flush();
		}
	}
	unguard;

	guard(RememberURL);
	LastURL = URL;
	unguard;

	// Remember the player's options.
	if( GIsClient )
	{
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Name" ), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Team" ), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Class"), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Skin" ), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Face" ), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("Voice" ), TEXT("User") );
		URL.SaveURLConfig( TEXT("DefaultPlayer"), TEXT("OverrideClass" ), TEXT("User") );
	}

	// The first ticks would take in the time it all took.
	GShortTicks = 2;

	// Play the sounds that a saved game was playing.
	guard(ResumeAudio);
	if( Audio )
	{
		INT Count = GLevel->AudioTracker.Playing.Num();
		for( INT i=0; i<Count; i++ )
		{
			FPlayingAudio& Playing = GLevel->AudioTracker.Playing(0);
			USound* Sound = (USound*)StaticLoadObject( USound::StaticClass(), NULL, *Playing.Sound, NULL, LOAD_NoWarn | LOAD_Quiet, NULL );
			if( Sound )
				Audio->PlaySound( Playing.Actor, Playing.Id, Sound, Playing.Actor->Location, Playing.Volume, Playing.Radius, Playing.Pitch, Playing.StartTime );
			GLevel->AudioTracker.Playing.Remove(0);
		}
	}
	unguard;

	GMem.Purge();
	debugf( NAME_Log, TEXT("LoadMap: %s took %.2f seconds"), GLevel->GetOuter()->GetName(), appRealSeconds()-LoadStart );
	GFrameMetrics.BeginMap( GLevel->GetOuter()->GetName() );
	return GLevel;
	unguard;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

//
// Draw what a viewport's player sees.
//
void UGameEngine::Draw( UViewport* Viewport, UBOOL Blit, BYTE* HitData, INT* HitSize )
{
	guard(UGameEngine::Draw);

	if( !GIsRunning || bFastForward )
		return;
	UpdateConnectingMessage();

	// Find the view.
	AActor*      ViewActor    = Viewport->Actor;
	FVector      ViewLocation = ViewActor->Location;
	FRotator     ViewRotation = ViewActor->Rotation;
	Viewport->Actor->eventPlayerCalcView( ViewActor, ViewLocation, ViewRotation );
	check(ViewActor);

	// The test harness may put the camera elsewhere.
	INT ViewZone = ViewActor->Level->Player->CameraRegion.ZoneNumber;
	if( GHarness.ViewOverride( ViewLocation, ViewRotation ) )
		ViewZone = GLevel->Model->PointRegion( GLevel->GetLevelInfo(), ViewLocation ).ZoneNumber;

	// Say so while the textures are loaded.
	BYTE SavedAction = ViewActor->Level->LevelAction;
	if( Viewport->RenDev->PrecacheOnFlip && !Viewport->bSuspendPrecaching )
		ViewActor->Level->LevelAction = LEVACT_Precaching;

	// See if the screen must be cleared first.
	DWORD LockFlags=0;
	AZoneInfo* FogZone = Render->GetFogZone( GLevel, ViewZone );
	FCheckResult Hit;
	if( !GLevel->Model->PointCheck(Hit,NULL,ViewLocation,FVector(0,0,0),0) )
		LockFlags |= LOCKR_ClearScreen;
	if( FogZone->bForceClearScreen && FogZone->DistanceFogging>0.f )
		LockFlags |= LOCKR_ClearScreen;

	// A frame can be drawn only while locked.
	check(Render);
	FPlane FlashScale = Client->ScreenFlashes ? 0.5f * Viewport->Actor->FlashScale : FVector(0.5f,0.5f,0.5f);
	FPlane FlashFog   = Client->ScreenFlashes ? Viewport->Actor->FlashFog : FVector(0,0,0);
	FlashScale.X = Clamp( FlashScale.X, 0.f, 1.f );
	FlashScale.Y = Clamp( FlashScale.Y, 0.f, 1.f );
	FlashScale.Z = Clamp( FlashScale.Z, 0.f, 1.f );
	FlashFog.X   = Clamp( FlashFog.X  , 0.f, 1.f );
	FlashFog.Y   = Clamp( FlashFog.Y  , 0.f, 1.f );
	FlashFog.Z   = Clamp( FlashFog.Z  , 0.f, 1.f );
	if( Viewport->Lock(FlashScale,FlashFog,FPlane(FogZone->DistanceFogColor.R/255.f,FogZone->DistanceFogColor.G/255.f,FogZone->DistanceFogColor.B/255.f,0),LockFlags,HitData,HitSize) )
	{
		// Draw the frame.
		FSceneNode* Frame = Render->CreateMasterFrame( Viewport, ViewLocation, ViewRotation, NULL );
		Render->PreRender( Frame );
		Viewport->Canvas->Render = Render;
		if( Viewport->Console )
			Viewport->Console->PreRender( Frame );
		Viewport->Canvas->Update( Frame );
		Viewport->Actor->eventPreRender( Viewport->Canvas );
		if( Frame->X>0 && Frame->Y>0 && (!Viewport->Console || Viewport->Console->GetDrawWorld()) )
			Render->DrawWorld( Frame );
		Viewport->RenDev->EndFlash();
		CanvasMenuArea( Viewport->Canvas, Viewport->Actor->bShowMenu );
		Viewport->Actor->eventPostRender( Viewport->Canvas );
		CanvasMenuArea( Viewport->Canvas, 0 );
		if( Viewport->Console )
		{
			Viewport->Console->PostRender( Frame );
			CanvasWindowScale( Viewport->Canvas, Viewport->Console );
			Viewport->Console->eventPostRender( Viewport->Canvas );
			CanvasWindowScale( Viewport->Canvas, NULL );
		}

		// The ears are the player's, or the camera's.
		if( Audio )
		{
			clock(GLevel->AudioTickCycles);
			FCoords Listener;
			if( Audio->MaxSoundMem && !Viewport->Actor->ViewTarget )
				Listener = GMath.ViewCoords / Viewport->Actor->Rotation / Viewport->Actor->Location;
			else
				Listener = Frame->Coords;
			Audio->Update( ViewActor->Region, Listener );
			unclock(GLevel->AudioTickCycles);
		}
		if( Audio )
			Audio->PostRender( Frame );

		Viewport->Canvas->Render = 0;
		Render->PostRender( Frame );
		Viewport->Unlock( Blit );
		Render->FinishMasterFrame();
		if( Client->Viewports.Num() && Viewport==Client->Viewports(0) )
			GFrameMetrics.Frame( appRealSeconds() );
	}

	// Load the textures after the first frame.
	ViewActor->Level->LevelAction = SavedAction;
	if( Viewport->RenDev->PrecacheOnFlip && !Viewport->bSuspendPrecaching )
	{
		Viewport->RenDev->PrecacheOnFlip = 0;
		if( !ViewActor->Level->bNeverPrecache )
			Render->Precache( Viewport );
	}

	// Record a movie.
	if( ViewActor->Level->Player->bRecordMovie )
	{
		TCHAR File[32];
		appSprintf( File, TEXT("Movie%4i.bmp"), ViewActor->Level->Player->MovieFrame++ );
		Viewport->DumpScreen( File, 16 );
	}

	unguard;
}

/*-----------------------------------------------------------------------------
	Travelling.
-----------------------------------------------------------------------------*/

//
// Write down the properties of an actor that travel to the next level.
//
void ExportTravel( FOutputDevice& Out, AActor* Actor )
{
	guard(ExportTravel);
	debugf( TEXT("Exporting travelling actor of class %s"), Actor->GetClass()->GetPathName() );
	check(Actor);
	if( !Actor->bTravel )
		return;
	Out.Logf( TEXT("Class=%s Name=%s\r\n{\r\n"), Actor->GetClass()->GetPathName(), Actor->GetName() );
	for( TFieldIterator<UProperty> It(Actor->GetClass()); It; ++It )
	{
		for( INT Index=0; Index<It->ArrayDim; Index++ )
		{
			TCHAR Value[1024];
			if
			(	(It->PropertyFlags & CPF_Travel)
			&&	It->ExportText( Index, Value, (BYTE*)Actor, &Actor->GetClass()->Defaults(0), 0 ) )
			{
				Out.Log( It->GetName() );
				if( It->ArrayDim!=1 )
					Out.Logf( TEXT("[%i]"), Index );
				Out.Log( TEXT("=") );
				UObjectProperty* Ref = Cast<UObjectProperty>( *It );
				if( Ref && Ref->PropertyClass->IsChildOf(AActor::StaticClass()) )
				{
					UObject* Obj = *(UObject**)( (BYTE*)Actor + It->Offset + Index*It->ElementSize );
					Out.Logf( TEXT("%s\r\n"), Obj ? Obj->GetName() : TEXT("None") );
				}
				Out.Logf( TEXT("%s\r\n"), Value );
			}
		}
	}
	Out.Logf( TEXT("}\r\n") );
	unguard;
}

//
// Have a viewport's player travel at the next tick.
//
void UGameEngine::SetClientTravel( UPlayer* Player, const TCHAR* NextURL, UBOOL bItems, ETravelType TravelType )
{
	guard(UGameEngine::SetClientTravel);
	check(Player);

	UViewport* Viewport    = CastChecked<UViewport>( Player );
	Viewport->TravelURL    = NextURL;
	Viewport->TravelType   = TravelType;
	Viewport->bTravelItems = bItems;

	unguard;
}

/*-----------------------------------------------------------------------------
	Ticking.
-----------------------------------------------------------------------------*/

//
// The most ticks in a second, or 0 for no limit.
//
FLOAT UGameEngine::GetMaxTickRate()
{
	guard(UGameEngine::GetMaxTickRate);
	if( GLevel && GLevel->GetLevelInfo() && GLevel->GetLevelInfo()->Player && GLevel->GetLevelInfo()->Player->bRecordMovie )
		return 15;
	static UBOOL LanPlay = ParseParam(appCmdLine(),TEXT("lanplay"));
	if( GLevel && GLevel->NetDriver && !GIsClient )
		return Clamp( LanPlay ? GLevel->NetDriver->LanServerMaxTickRate : GLevel->NetDriver->NetServerMaxTickRate, 10, 120 );
	else if( GLevel && GLevel->NetDriver && GLevel->NetDriver->ServerConnection )
		return GLevel->NetDriver->ServerConnection->CurrentNetSpeed/64;
	else if( GLevel && GLevel->DemoRecDriver )
		return Clamp( LanPlay ? GLevel->NetDriver->LanServerMaxTickRate : GLevel->DemoRecDriver->NetServerMaxTickRate, 10, 120 );
	else if( Client )
		return Client->MaxFrameRate;
	else
		return 0;
	unguard;
}

//
// Update everything.
//
void UGameEngine::Tick( FLOAT DeltaSeconds )
{
	guard(UGameEngine::Tick);
	INT LocalTickCycles=0;
	clock(LocalTickCycles);

	// Stop when the last window is closed.
	if( Client && Client->Viewports.Num()==0 )
	{
		debugf( TEXT("All Windows Closed") );
		appRequestExit( 0 );
		return;
	}

	// Let the mouse go while the game is paused.
	static UBOOL WasPaused=1;
	if
	(	Client
	&&	Client->Viewports.Num()==1
	&&	GLevel
	&&	!Client->Viewports(0)->IsFullscreen() )
	{
		UBOOL IsPaused
		=	GLevel->GetLevelInfo()->Pauser!=TEXT("")
		||	Client->Viewports(0)->Actor->bShowMenu
		||	Client->Viewports(0)->bShowWindowsMouse;
		if( IsPaused && !WasPaused )
			Client->Viewports(0)->SetMouseCapture( 0, 0, 0 );
		else if( WasPaused && !IsPaused && Client->CaptureMouse )
			Client->Viewports(0)->SetMouseCapture( 1, 1, 1 );
		WasPaused = IsPaused;
	}
	else WasPaused=0;

	// Leave loading and saving out of the game's time.
	if( GShortTicks>0 )
	{
		GShortTicks--;
		if( DeltaSeconds>0.02f )
			DeltaSeconds = 0.02f;
	}
	if( GSaveTime>0.0 )
	{
		DeltaSeconds = Clamp( DeltaSeconds - GSaveTime, 0.01, 0.1 );
		GSaveTime = 0;
	}

	// Update the subsystems.
	UnCacheTextures();
	UObject::StaticTick();
	GCache.Tick();

	// Run the level.
	guard(TickLevel);
	GameCycles=0;
	clock(GameCycles);
	if( GLevel )
	{
		if( Client )
			GLevel->GetLevelInfo()->bDropDetail = DeltaSeconds > 1.f/Clamp(Client->MinDesiredFrameRate,1.f,100.f);
		if( GLevel->GetLevelInfo()->Player )
			GLevel->GetLevelInfo()->Player->bCheatConsole = GLevel->Unknown2E4 || GCheatsAllowed;
		GLevel->Tick( LEVELTICK_All, DeltaSeconds );
	}
	if( Client && Client->Viewports.Num() && Client->Viewports(0)->Actor->GetLevel()!=GLevel )
		Client->Viewports(0)->Actor->GetLevel()->Tick( LEVELTICK_All, DeltaSeconds );
	unclock(GameCycles);
	unguard;

	// Travel to another level.
	guard(ClientTravel);
	if( Client && Client->Viewports.Num() && Client->Viewports(0)->TravelURL!=TEXT("") )
	{
		UViewport* Viewport = Client->Viewports( 0 );
		TMap<FString,FString> TravelInfo;

		// The time played goes along.
		FLOAT GamePlayedTime = 0;
		INT i;
		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( Cast<APlayerPawn>(GLevel->Actors(i)) )
				GamePlayedTime = Cast<ACTVE_PlayerPawn>(GLevel->Actors(i))->GamePlayedTime;

		// And what the player carries.
		if( appStrstr(*Viewport->TravelURL,TEXT("?RESTART")) )
		{
			TravelInfo = GLevel->TravelInfo;
		}
		else if( Viewport->bTravelItems )
		{
			debugf( TEXT("Export travel for: %s"), *Viewport->Actor->PlayerReplicationInfo->PlayerName );
			FStringOutputDevice PlayerTravelInfo;
			ExportTravel( PlayerTravelInfo, Viewport->Actor );
			for( AActor* Inv=Viewport->Actor->Inventory; Inv; Inv=Inv->Inventory )
				ExportTravel( PlayerTravelInfo, Inv );
			TravelInfo.Set( *Viewport->Actor->PlayerReplicationInfo->PlayerName, *PlayerTravelInfo );
		}
		FString Error;
		Browse( FURL(&LastURL,*Viewport->TravelURL,Viewport->TravelType), &TravelInfo, Error );
		Viewport->TravelURL=TEXT("");

		for( i=0; i<GLevel->Actors.Num(); i++ )
			if( Cast<APlayerPawn>(GLevel->Actors(i)) )
				Cast<ACTVE_PlayerPawn>(GLevel->Actors(i))->GamePlayedTime = GamePlayedTime;
		return;
	}
	unguard;

	// Get on with joining.
	guard(TickPending);
	if( GPendingLevel )
	{
		GPendingLevel->Tick( DeltaSeconds );
		if( GPendingLevel->Error!=TEXT("") )
		{
			// The connection failed.
			guard(PendingFailed);
			SetProgress( LocalizeError("ConnectionFailed"), *GPendingLevel->Error, 4.f );
			debugf( NAME_Log, LocalizeError("Pending"), *GPendingLevel->URL.String(), *GPendingLevel->Error );
			delete GPendingLevel;
			GPendingLevel = NULL;
			unguard;
		}
		else if( GPendingLevel->Success && !GPendingLevel->FilesNeeded && !GPendingLevel->SentJoin )
		{
			// All the files are here.
			FString Error;
			guard(AttemptLoadPending);
			LoadMap( GPendingLevel->URL, GPendingLevel, NULL, Error );
			if( Error!=TEXT("") )
			{
				SetProgress( LocalizeError("ConnectionFailed"), *Error, 4.f );
			}
			else if( !GPendingLevel->LonePlayer )
			{
				// Draw a frame to load the textures.
				GLevel->GetLevelInfo()->LevelAction = LEVACT_Connecting;
				GEntry->GetLevelInfo()->LevelAction = LEVACT_Connecting;
				if( Client )
					Client->Tick();

				GPendingLevel->SendJoin();
				GPendingLevel->NetDriver = NULL;
				GPendingLevel->DemoRecDriver = NULL;
			}
			unguard;

			guard(KillPending);
			delete GPendingLevel;
			GPendingLevel = NULL;
			unguard;
		}
	}
	unguard;

	// The options dialog's Advanced tab, before the dialog is drawn.
	if( Client && Client->Viewports.Num() )
		GSettingsMenu.Tick( Client->Viewports(0) );

	// Draw everything.
	guard(ClientTick);
	INT LocalClientCycles=0;
	if( Client && !bFastForward )
	{
		clock(LocalClientCycles);
		Client->Tick();
		unclock(LocalClientCycles);
	}
	ClientCycles=LocalClientCycles;
	unguard;

	unclock(LocalTickCycles);
	TickCycles=LocalTickCycles;
	GTicks++;
	unguard;
}

/*-----------------------------------------------------------------------------
	Saving.
-----------------------------------------------------------------------------*/

//
// Save the game under a name, or under one made from the level's and the
// time played.
//
void UGameEngine::SaveGame( const TCHAR* Position )
{
	guard(UGameEngine::SaveGame);
	debugf( TEXT("******************** BEGIN SAVE GAME *************************") );
	FTime StartTime = appSeconds();

	TCHAR Filename[256];
	GFileManager->MakeDirectory( *GSys->SavePath, 0 );
	if( Position[0] )
	{
		appSprintf( Filename, TEXT("%s\\%s.dsa"), *GSys->SavePath, Position );
	}
	else
	{
		TCHAR Name[256];
		if( appStrcmp( *GLevel->GetLevelInfo()->Title, TEXT("") ) )
			appStrcpy( Name, *GLevel->GetLevelInfo()->Title );
		else
			appStrcpy( Name, *GLevel->GetLevelInfo()->LevelName );
		for( INT i=0; i<64; i++ )
			if( Name[i]==' ' )
				Name[i] = '_';

		// Find a number that's free.
		INT Number = 0;
		if( Client && Client->Viewports.Num() )
		{
			UViewport* Viewport = Client->Viewports(0);
			if( Cast<ACTVE_PlayerPawn>(Viewport->Actor) )
				Number = (INT)Cast<ACTVE_PlayerPawn>(Viewport->Actor)->GamePlayedTime;
		}
		debugf( TEXT("File name is: %s"), Name );
		while( 1 )
		{
			TCHAR Temp[64];
			appSprintf( Temp, TEXT("%i"), Number );
			appSprintf( Filename, TEXT("%s\\%s-%s.dsa"), *GSys->SavePath, Name, Temp );
			if( GFileManager->FileSize(Filename)<=0 )
				break;
			Number++;
		}
	}

	GLevel->GetLevelInfo()->LevelAction=LEVACT_Saving;
	PaintProgress();
	GWarn->BeginSlowTask( LocalizeProgress("Saving"), 1, 0 );
	if( GLevel->BrushTracker )
	{
		delete GLevel->BrushTracker;
		GLevel->BrushTracker = NULL;
	}
	GLevel->CleanupDestroyed( 1 );
	debugf( TEXT("Begin the save.") );
	if( SavePackage( GLevel->GetOuter(), GLevel, 0, Filename, GLog ) )
	{
		// The hub stack is not saved with it.
	}
	for( INT i=0; i<GLevel->Actors.Num(); i++ )
		if( Cast<AMover>(GLevel->Actors(i)) )
			Cast<AMover>(GLevel->Actors(i))->SavedPos = FVector(-1,-1,-1);
	GLevel->BrushTracker = GNewBrushTracker( GLevel );
	GWarn->EndSlowTask();
	GLevel->GetLevelInfo()->LevelAction=LEVACT_None;
	GCache.Flush();
	GSaveTime = appSeconds() - StartTime;

	unguard;
}

/*-----------------------------------------------------------------------------
	The mouse.
-----------------------------------------------------------------------------*/

//
// The mouse was dragged.
//
void UGameEngine::MouseDelta( UViewport* Viewport, DWORD ClickFlags, FLOAT DX, FLOAT DY )
{
	guard(UGameEngine::MouseDelta);
	if
	(	(ClickFlags & MOUSE_FirstHit)
	&&	Client
	&&	Client->Viewports.Num()==1
	&&	GLevel
	&&	!Client->Viewports(0)->IsFullscreen()
	&&	GLevel->GetLevelInfo()->Pauser==TEXT("")
	&&	!Viewport->Actor->bShowMenu
	&&  !Viewport->bShowWindowsMouse )
	{
		Viewport->SetMouseCapture( 1, 1, 1 );
	}
	else if( (ClickFlags & MOUSE_LastRelease) && !Client->CaptureMouse )
	{
		Viewport->SetMouseCapture( 0, 0, 0 );
	}
	unguard;
}

//
// The mouse was moved.
//
void UGameEngine::MousePosition( UViewport* Viewport, DWORD ClickFlags, FLOAT X, FLOAT Y )
{
	guard(UGameEngine::MousePosition);
	if( Viewport )
	{
		// On the whole frame, where the console's UWindow dialogs read it.
		Viewport->WindowsMouseX = X;
		Viewport->WindowsMouseY = Y;
	}
	GSettingsOverlay.MousePosition( Viewport, X, Y );
	unguard;
}

//
// The mouse was clicked.
//
void UGameEngine::Click( UViewport* Viewport, DWORD ClickFlags, FLOAT X, FLOAT Y )
{
	guard(UGameEngine::Click);
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
