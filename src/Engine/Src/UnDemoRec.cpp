/*=============================================================================
	UnDemoRec.cpp: Demo recording and playback.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"

// Bytes in a packet of a demo.
#define PACKETSIZE 512

/*-----------------------------------------------------------------------------
	UDemoRecConnection.
-----------------------------------------------------------------------------*/

void UDemoRecConnection::StaticConstructor()
{
	guard(UDemoRecConnection::StaticConstructor);
	unguard;
}

UDemoRecConnection::UDemoRecConnection( UNetDriver* InDriver, const FURL& InURL )
: UNetConnection( InDriver, InURL )
{
	guard(UDemoRecConnection::UDemoRecConnection);
	MaxPacket   = PACKETSIZE;
	InternalAck = 1;
	unguard;
}

UDemoRecDriver* UDemoRecConnection::GetDriver()
{
	return (UDemoRecDriver *)Driver;
}

FString UDemoRecConnection::LowLevelGetRemoteAddress()
{
	guard(UDemoRecConnection::LowLevelGetRemoteAddress);
	return TEXT("");
	unguard;
}

// A packet goes to the file, after the frame, the time and its size.
void UDemoRecConnection::LowLevelSend( void* Data, INT Count )
{
	guard(UDemoRecConnection::LowLevelSend);
	if( !GetDriver()->ServerConnection )
	{
		*GetDriver()->FileAr << GetDriver()->FrameNum << Driver->Time << Count;
		GetDriver()->FileAr->Serialize( Data, Count );
	}
	unguard;
}

FString UDemoRecConnection::LowLevelDescribe()
{
	guard(UDemoRecConnection::Describe);
	return TEXT("Demo recording driver connection");
	unguard;
}

INT UDemoRecConnection::IsNetReady( UBOOL Saturate )
{
	return 1;
}

// Playback sends nothing.
void UDemoRecConnection::FlushNet()
{
	if( !GetDriver()->ServerConnection )
		Super::FlushNet();
}

void UDemoRecConnection::HandleClientPlayer( APlayerPawn* Pawn )
{
	guard(UDemoRecConnection::HandleClientPlayer);
	if( GetDriver()->ClientThirdPerson )
	{
		// Watch from outside: spawn a spectator and give it the viewport.
		guard(SpawnSpectator);
		if( GetDriver()->DemoSpectatorClass==TEXT("") )
			GetDriver()->DemoSpectatorClass = TEXT("Engine.Spectator");

		UClass* SpectatorClass = StaticLoadClass( APlayerPawn::StaticClass(), NULL, *GetDriver()->DemoSpectatorClass, NULL, LOAD_NoFail, NULL );
		check(SpectatorClass);

		FVector Location(0,0,0);
		FRotator Rotation(0,0,0);

		guard(FindPlayerStart);
		for( INT i=0; i<Pawn->XLevel->Actors.Num(); i++ )
		{
			if( Pawn->XLevel->Actors(i) && Pawn->XLevel->Actors(i)->IsA(APlayerStart::StaticClass()) )
			{
				Location = Pawn->XLevel->Actors(i)->Location;
				Rotation = Pawn->XLevel->Actors(i)->Rotation;
				break;
			}
		}
		unguard;

		guard(SpawnDemoSpectator);
		Pawn = CastChecked<APlayerPawn>(Pawn->XLevel->SpawnActor( SpectatorClass, NAME_None, NULL, NULL, Location, Rotation, NULL, 1, 0 ));
		check(Pawn);
		check(Pawn->XLevel->Engine->Client);
		check(Pawn->XLevel->Engine->Client->Viewports.Num());
		guard(AssignPlayer);
		UViewport* Viewport = Pawn->XLevel->Engine->Client->Viewports(0);
		Viewport->Actor->Player = NULL;
		Pawn->SetPlayer( Viewport );
		Pawn->Role      = ROLE_Authority;
		Pawn->ShowFlags = SHOW_Backdrop | SHOW_Actors | SHOW_PlayerCtrl | SHOW_RealTime | SHOW_CTVEPlay;
		Pawn->RendMap   = REN_DynLight;
		Pawn->bAdmin    = 1;
		Pawn->bNetOwner = 1;
		Pawn->Physics   = PHYS_Flying;
		Viewport->Input->ResetInput();
		unguard;
		unguard;
		unguard;

		State = USOCK_Open;
		Actor = Pawn;
	}
	else
		Super::HandleClientPlayer(Pawn);

	// The demo has the level's music.
	Pawn->Song        = Pawn->Level->Song;
	Pawn->SongSection = Pawn->Level->SongSection;
	Pawn->CdTrack     = Pawn->Level->CdTrack;
	Pawn->Transition  = MTRAN_Fade;
	unguard;
}
IMPLEMENT_CLASS(UDemoRecConnection);

/*-----------------------------------------------------------------------------
	UDemoRecDriver.
-----------------------------------------------------------------------------*/

UDemoRecDriver::UDemoRecDriver()
{}

UBOOL UDemoRecDriver::InitBase( UBOOL Connect, FNetworkNotify* InNotify, FURL& ConnectURL, FString& Error )
{
	guard(UDemoRecDriver::Init);
	DemoFilename = ConnectURL.Map;
	Time         = 0.f;
	FrameNum     = 0;
	return 1;
	unguard;
}

// Playback: this machine is the client, the file the server.
UBOOL UDemoRecDriver::InitConnect( FNetworkNotify* InNotify, FURL& ConnectURL, FString& Error )
{
	guard(UDemoRecDriver::InitConnect);
	if( !Super::InitConnect( InNotify, ConnectURL, Error ) )
		return 0;
	if( !InitBase( 1, InNotify, ConnectURL, Error ) )
		return 0;

	ServerConnection = new UDemoRecConnection( this, ConnectURL );
	ServerConnection->CurrentNetSpeed = 1000000;
	ServerConnection->State = USOCK_Pending;
	FileAr = GFileManager->CreateFileReader( *DemoFilename );
	if( !FileAr )
	{
		Error = FString::Printf( TEXT("Couldn't open demo file %s for reading"), *DemoFilename );
		return 0;
	}
	ClientThirdPerson = ConnectURL.HasOption(TEXT("3rdperson"));
	TimeBased         = ConnectURL.HasOption(TEXT("timebased"));
	NoFrameCap        = ConnectURL.HasOption(TEXT("noframecap"));
	return 1;
	unguard;
}

// Recording: this machine is the server, the file a client.
UBOOL UDemoRecDriver::InitListen( FNetworkNotify* InNotify, FURL& ConnectURL, FString& Error )
{
	guard(UDemoRecDriver::InitListen);
	if( !Super::InitListen( InNotify, ConnectURL, Error ) )
		return 0;
	if( !InitBase( 0, InNotify, ConnectURL, Error ) )
		return 0;

	UDemoRecConnection* Connection = new UDemoRecConnection( this, ConnectURL );
	Connection->CurrentNetSpeed = 1000000;
	Connection->State           = USOCK_Open;
	Connection->InitOut();

	FileAr = GFileManager->CreateFileWriter( *DemoFilename );
	ClientConnections.AddItem( Connection );
	if( !FileAr )
	{
		Error = FString::Printf( TEXT("Couldn't open demo file %s for writing"), *DemoFilename );
		return 0;
	}

	// The packages: a client passes on its server's.
	UGameEngine* GameEngine = CastChecked<UGameEngine>( GetLevel()->Engine );
	if( GetLevel()->GetLevelInfo()->NetMode == NM_Client )
		MasterMap->CopyLinkers( GetLevel()->NetDriver->ServerConnection->PackageMap );
	else
	{
		SpawnDemoRecSpectator(Connection);
		GameEngine->BuildServerMasterMap( this, GetLevel() );
	}

	Connection->CreateChannel( CHTYPE_Control, 1, 0 );
	GetLevel()->WelcomePlayer( Connection, (TCHAR*) ((GetLevel()->GetLevelInfo()->NetMode == NM_Client || GetLevel()->GetLevelInfo()->NetMode == NM_Standalone) ? TEXT("CLIENTDEMO") : TEXT("SERVERDEMO")) );
	return 1;
	unguard;
}

void UDemoRecDriver::StaticConstructor()
{
	guard(UDemoRecDriver::StaticConstructor);
	new(GetClass(),TEXT("DemoSpectatorClass"), RF_Public)UStrProperty(CPP_PROPERTY(DemoSpectatorClass), TEXT("Client"), CPF_Config);
	unguard;
}

void UDemoRecDriver::LowLevelDestroy()
{
	guard(UDemoRecDriver::LowLevelDestroy);
	debugf( TEXT("Closing down demo driver.") );

	guard(CloseFile);
	if( FileAr )
	{
		delete FileAr;
		FileAr = NULL;
	}
	unguard;
	unguard;
}

// Plays what is due.
void UDemoRecDriver::TickDispatch( FLOAT DeltaTime )
{
	guard(UDemoRecDriver::TickDispatch);
	Super::TickDispatch( DeltaTime );
	FrameNum++;

	BYTE Data[PACKETSIZE + 8];
	if
	(	ServerConnection
	&&	(ServerConnection->State==USOCK_Pending || ServerConnection->State==USOCK_Open) )
	{
		DWORD PacketBytes;
		INT PlayedThisTick = 0;
		for( ; ; )
		{
			if( FileAr->AtEnd() || FileAr->IsError() )
			{
			AtEnd:
				ServerConnection->State = USOCK_Closed;
				return;
			}

			INT ServerFrameNum;
			FTime ServerPacketTime;
			*FileAr << ServerFrameNum;
			*FileAr << ServerPacketTime;
			if( (!TimeBased && ServerFrameNum > FrameNum) || (TimeBased && ServerPacketTime > Time) )
			{
				// Not yet: read it again next time.
				FileAr->Seek( FileAr->Tell() - sizeof(ServerFrameNum) - sizeof(ServerPacketTime) );
				break;
			}
			if( !NoFrameCap && !TimeBased && ServerPacketTime > Time )
			{
				// Wait for it.
				FTime t = appSeconds() + (ServerPacketTime - Time);
				while( appSeconds()<t );
			}
			*FileAr << PacketBytes;

			FileAr->Serialize( Data, PacketBytes );
			if( FileAr->IsError() )
			{
				debugf( NAME_DevNet, TEXT("Failed to read demo file packet") );
				goto AtEnd;
			}
			if( PacketBytes )
				PlayedThisTick++;
			ServerConnection->ReceivedRawPacket( Data, PacketBytes );

			// One packet a tick until connected, as in a real log-in.
			if( ServerConnection->State == USOCK_Pending )
				break;
		}
	}
	unguard;
}

FString UDemoRecDriver::LowLevelGetNetworkNumber()
{
	guard(UDemoRecDriver::LowLevelGetNetworkNumber);
	return TEXT("");
	unguard;
}

INT UDemoRecDriver::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UDemoRecDriver::Exec);
	if( ParseCommand(&Cmd,TEXT("DEMOREC")) || ParseCommand(&Cmd,TEXT("DEMOPLAY")) )
	{
		if( ServerConnection )
			Ar.Logf( TEXT("Demo playback currently active: %s"), *DemoFilename );
		else
			Ar.Logf( TEXT("Demo recording currently active: %s"), *DemoFilename );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("STOPDEMO")) )
	{
		Ar.Logf( TEXT("Demo %s stopped"), *DemoFilename );
		if( !ServerConnection )
		{
			GetLevel()->DemoRecDriver=NULL;
			delete this;
		}
		else
			ServerConnection->State = USOCK_Closed;
		return 1;
	}
	else return 0;
	unguard;
}

ULevel* UDemoRecDriver::GetLevel()
{
	guard(UDemoRecDriver::GetLevel);
	check(Notify->NotifyGetLevel());
	return Notify->NotifyGetLevel();
	unguard;
}

// The actor whose view is recorded.
void UDemoRecDriver::SpawnDemoRecSpectator( UNetConnection* Connection )
{
	guard(UDemoRecDriver::SpawnDemoRecSpectator);
	UClass* C = StaticLoadClass( AActor::StaticClass(), NULL, TEXT("Engine.DemoRecSpectator"), NULL, LOAD_NoFail, NULL );
	APlayerPawn* Spectator = CastChecked<APlayerPawn>(GetLevel()->SpawnActor( C ));
	unguard;
}
IMPLEMENT_CLASS(UDemoRecDriver);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
