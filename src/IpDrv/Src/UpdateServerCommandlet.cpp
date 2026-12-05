/*=============================================================================
	UpdateServerCommandlet.cpp: the auto update server, a small server that
	answers keys with responses out of its config file.
=============================================================================*/

#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	UUpdateServerCommandlet.
-----------------------------------------------------------------------------*/

//
// The update server.
//
class UUpdateServerCommandlet : public UCommandlet
{
	DECLARE_CLASS(UUpdateServerCommandlet,UCommandlet,CLASS_Transient,IpDrv);

	// Variables.
	sockaddr_in				LocalAddr;
	INT						Port;
	SOCKET					Socket;
	INT						MessagesServiced;
	INT						BytesReceived;
	INT						BytesSent;
	TMap<FString,FString>	KeyResponses;
	FArchive*				Log;

	//
	// Run until the operator asks to quit.
	//
	INT Main( const TCHAR* Parms )
	{
		guard(UUpdateServerCommandlet::Main);

		// Load the settings.
		FString ConfigFile = FString::Printf( TEXT("UpdateServer.ini") );
		TCHAR Token[256];
		if( ParseToken( Parms, Token, ARRAY_COUNT(Token), 0 ) )
			ConfigFile = Token;
		GWarn->Logf( TEXT("Init: Config File: %s"), *ConfigFile );

		// Open the log.
		FString LogFile;
		GConfig->GetString( TEXT("UpdateServer"), TEXT("LogFile"), LogFile, *ConfigFile );
		Log = GFileManager->CreateFileWriter( *LogFile, FILEWRITE_Unbuffered|FILEWRITE_Append, GNull );

		// Service messages.
		ReadKeyResponses( *ConfigFile );
		InitSockets( *ConfigFile );
		GWarn->Logf( TEXT("Status: Listening for and servicing messages.") );
		while( ConsoleReadInput( *ConfigFile ) )
			ListenSockets();

		CleanUp();
		delete Log;
		return 1;
		unguard;
	}

	//
	// Open the socket requests arrive on.
	//
	void InitSockets( const TCHAR* ConfigFile )
	{
		guard(InitSockets);
		GWarn->Logf( TEXT("Init: Initializing sockets.") );
		GConfig->GetInt( TEXT("UpdateServer"), TEXT("Port"), Port, ConfigFile );
		Socket = INVALID_SOCKET;

		FString Error;
		::InitSockets( Error );

		// Create.
		Socket = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
		if( Socket==INVALID_SOCKET )
		{
			GWarn->Logf( TEXT("  Failed to create UDP socket.") );
			return;
		}

		// Bind.
		LocalAddr.sin_family = AF_INET;
		LocalAddr.sin_port = htons( Port );
		IntToAddress( LocalAddr.sin_addr, INADDR_ANY );
		if( bind( Socket, (sockaddr*)&LocalAddr, sizeof(LocalAddr) )==SOCKET_ERROR )
		{
			GWarn->Logf( TEXT("  Failed to bind UDP socket.") );
			Socket = INVALID_SOCKET;
			return;
		}
		GWarn->Logf( TEXT("  UDP socket bound at port %i"), Port );
		unguard;
	}

	//
	// Handle the operator's keys: Q quits, R reloads the settings. Returns
	// whether to go on.
	//
	UBOOL ConsoleReadInput( const TCHAR* ConfigFile )
	{
		guard(ConsoleReadInput);
		if( ANSICHAR Key = ReadConsoleKey() )
		{
			switch( Key )
			{
				case 'q':
				case 'Q':
					return 0;
				case 'r':
				case 'R':
					ReloadSettings( ConfigFile );
					break;
			}
		}
		return 1;
		unguard;
	}

	//
	// Wait up to a second for a message.
	//
	void ListenSockets()
	{
		guard(ListenSockets);
		sockaddr_in FromAddr;
		SOCKLEN FromSize = sizeof(FromAddr);
		timeval SelectTime = { 1, 0 };
		fd_set SocketSet;
		FD_ZERO( &SocketSet );
		FD_SET( Socket, &SocketSet );
		if( select( 0, &SocketSet, NULL, NULL, &SelectTime )==1 )
		{
			ANSICHAR Buffer[1024];
			INT Bytes = recvfrom( Socket, Buffer, sizeof(Buffer), 0, (sockaddr*)&FromAddr, &FromSize );
			if( Bytes!=SOCKET_ERROR )
			{
				BytesReceived += Bytes;
				Buffer[Bytes] = 0;
				FString Message = appFromAnsi( Buffer );
				ServiceMessage( Message, &FromAddr );
			}
			else GWarn->Logf( TEXT("!! Error while polling socket: %i"), WinSockErrorName() );
		}
		unguard;
	}

	//
	// Answer every key of a message. A "log" key's value is written to the log
	// file instead.
	//
	void ServiceMessage( FString Message, sockaddr_in* FromAddr )
	{
		guard(ServiceMessage);
		MessagesServiced++;
		FString Key;
		while( GetNextKey( Message, Key ) )
		{
			if( Key.Len()>0 )
			{
				if( Key==TEXT("log") )
				{
					Key.Empty();
					GetNextKey( Message, Key );
					FString Entry;
					Entry = FString::Printf( TEXT("%s"), appTimestamp() ) + FString::Printf( TEXT("|") ) + GetIpAddress( FromAddr ) + FString::Printf( TEXT("|") ) + Key + FString::Printf( TEXT("\r\n") );
					Log->Serialize( (void*)appToAnsi(*Entry), Entry.Len() );
				}
				else BytesSent += SendResponse( Key, FromAddr );
			}
			Key.Empty();
		}
		unguard;
	}

	//
	// Take the next backslash-delimited word off a message.
	//
	UBOOL GetNextKey( FString& Message, FString& Result )
	{
		guard(GetNextKey);
		UBOOL Started = 0;
		FString Rest;
		for( INT i=0; i<Message.Len(); i++ )
		{
			if( Started )
			{
				if( Message.Mid(i,1)==TEXT("\\") )
				{
					Rest = Message.Right( Message.Len()-i );
					Message = Rest;
					return 1;
				}
				else Result = Result + Message.Mid(i,1);
			}
			else
			{
				if( Message.Mid(i,1)==TEXT("\\") )
					Started = 1;
			}
		}
		return 0;
		unguard;
	}

	//
	// Send a key's response, if it has one. Returns what sendto did, or 0.
	//
	INT SendResponse( FString Key, sockaddr_in* FromAddr )
	{
		guard(SendResponse);
		FString* Response = KeyResponses.Find( Key );
		if( Response )
		{
			INT Sent = sendto( Socket, appToAnsi(**Response), Response->Len(), 0, (sockaddr*)FromAddr, sizeof(sockaddr_in) );
			if( !Sent )
				GWarn->Logf( TEXT("Error: Error sending response.") );
			return Sent;
		}
		return 0;
		unguard;
	}

	//
	// A sender's address as text.
	//
	FString GetIpAddress( sockaddr_in* FromAddr )
	{
		guard(GetIpAddress);
		return IpString( FromAddr->sin_addr );
		unguard;
	}

	//
	// Load the keys and their responses.
	//
	void ReadKeyResponses( const TCHAR* ConfigFile )
	{
		guard(ReadKeyResponses);
		GWarn->Logf( TEXT("Init: Reading key/response pairs.") );
		KeyResponses.Empty();
		INT NumPairs = 0;
		GConfig->GetInt( TEXT("KeyResponsePairs"), TEXT("NumPairs"), NumPairs, ConfigFile );
		GWarn->Logf( TEXT("Init: Reading %i pairs."), NumPairs );
		for( INT i=0; i<NumPairs; i++ )
		{
			FString Key, Response;
			TCHAR Temp[256];
			appSprintf( Temp, TEXT("Key(%i)"), i );
			GConfig->GetString( TEXT("KeyResponsePairs"), Temp, Key, ConfigFile );
			appSprintf( Temp, TEXT("Response(%i)"), i );
			GConfig->GetString( TEXT("KeyResponsePairs"), Temp, Response, ConfigFile );
			KeyResponses.Set( *Key, *Response );
		}
		unguard;
	}

	//
	// Close up and print the statistics.
	//
	void CleanUp()
	{
		guard(CleanUp);
		GWarn->Logf( TEXT("Status: Cleaning up and exiting.") );
		closesocket( Socket );
		GWarn->Logf( TEXT("===================") );
		GWarn->Logf( TEXT("Session statistics.") );
		GWarn->Logf( TEXT("  Messages Serviced: %i"), MessagesServiced );
		GWarn->Logf( TEXT("  Bytes Received:    %i"), BytesReceived );
		GWarn->Logf( TEXT("  Bytes Sent:        %i"), BytesSent );
		unguard;
	}

	//
	// Load the settings that may change while running.
	//
	void ReloadSettings( const TCHAR* ConfigFile )
	{
		guard(ReloadSettings);
		GWarn->Logf( TEXT("Status: Reloading settings.") );
		ReadKeyResponses( ConfigFile );
		unguard;
	}
};
IMPLEMENT_CLASS(UUpdateServerCommandlet);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
