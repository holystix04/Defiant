/*=============================================================================
	MasterServerCommandlet.cpp: the master server, which keeps the list of game
	servers that announce themselves by heartbeats.
=============================================================================*/

#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	GameSpy validation (InternetLink.cpp).
-----------------------------------------------------------------------------*/

void GetGameSpyKey( ANSICHAR* Key, const TCHAR* GameName );
void EncryptBuffer( BYTE* Buffer, INT Len, BYTE* Key );
void EncodeBuffer( BYTE* Buffer, INT Len, BYTE* Out );

/*-----------------------------------------------------------------------------
	UMasterServerCommandlet.
-----------------------------------------------------------------------------*/

#define MAX_TCP_CONNECTIONS 100

//
// The master server.
//
class UMasterServerCommandlet : public UCommandlet
{
	DECLARE_CLASS(UMasterServerCommandlet,UCommandlet,CLASS_Transient,IpDrv);

	// The socket servers send heartbeats to.
	sockaddr_in				LocalAddr;
	INT						ListenPort;
	SOCKET					Socket;

	// Statistics.
	INT						MessagesServiced;
	INT						BytesReceived;
	INT						BytesSent;

	// Settings.
	INT						HeartbeatTimeout;
	FString					GameName;
	FString					OperationMode;
	FString					OutputFileName;
	INT						TCPPort;

	// The socket clients ask for the list on, and their connections.
	sockaddr_in				TCPAddr;
	INT						TCPListenPort;
	SOCKET					TCPSocket;
	INT						Connections[MAX_TCP_CONNECTIONS];
	INT						ConnectionTimes[MAX_TCP_CONNECTIONS];
	INT						NextConnection;

	// Servers that have yet to answer their challenge, and those that did.
	TMap<FString,FString>	ValidationMap;
	TMap<FString,FString>	MasterMap;
	INT						Approved;
	DOUBLE					LastMasterPurge;
	DOUBLE					LastValidationPurge;
	INT						Ignored;
	INT						Rejected;

	//
	// Run until the operator asks to quit.
	//
	INT Main( const TCHAR* Parms )
	{
		guard(UMasterServerCommandlet::Main);
		GWarn->Logf( TEXT("UMasterServerCommandlet: Unreal Engine Master Server") );
		GWarn->Logf( TEXT("Copyright 1999 Epic Games, Inc.\n\r") );

		// Load the settings.
		FString ConfigFile = FString::Printf( TEXT("MasterServer.ini") );
		TCHAR Token[256];
		if( ParseToken( Parms, Token, ARRAY_COUNT(Token), 0 ) )
			ConfigFile = Token;
		GWarn->Logf( TEXT("!! Loading Config: %s"), *ConfigFile );
		GConfig->GetString( TEXT("MasterServer"), TEXT("GameName"), GameName, *ConfigFile );
		GWarn->Logf( TEXT("   GameName: %s"), *GameName );
		GConfig->GetString( TEXT("MasterServer"), TEXT("OperationMode"), OperationMode, *ConfigFile );
		GWarn->Logf( TEXT("   Operation Mode: %s"), *OperationMode );
		GWarn->Logf( TEXT("!! Loading TextFile Operation Mode Defaults") );
		GConfig->GetString( TEXT("TextFile"), TEXT("OutputFile"), OutputFileName, *ConfigFile );
		GWarn->Logf( TEXT("   TextFile Mode Output: %s"), *OutputFileName );
		GWarn->Logf( TEXT("!! Loading TCPLink Operation Mode Defaults") );
		GConfig->GetInt( TEXT("TCPLink"), TEXT("TCPPort"), TCPPort, *ConfigFile );
		GWarn->Logf( TEXT("   TCPLink Mode Service Port: %i"), TCPPort );

		// Service messages.
		InitSockets( *ConfigFile );
		LastMasterPurge = appSeconds();
		LastValidationPurge = appSeconds();
		HeartbeatTimeout = 600;
		GWarn->Logf( TEXT("!! Listening for and servicing messages.") );
		Approved = 0;
		while( ConsoleReadInput() )
		{
			ListenSockets();
			DOUBLE Now = appSeconds();
			if( Now-LastValidationPurge > 300.0 )
			{
				PurgeValidationMap();
				LastValidationPurge = Now;
			}
			if( Now-LastMasterPurge > 10.0 )
			{
				PurgeMasterMap();
				LastMasterPurge = Now;

				// Show the statistics.
				INT Pending = 0;
				for( TMap<FString,FString>::TIterator It(ValidationMap); It; ++It )
					Pending++;
				GWarn->Serialize( *FString::Printf( TEXT("Approved: %i Pending: %i Ignored: %i Rejected: %i        "), Approved, Pending, Ignored, Rejected ), NAME_Progress );

				if( OperationMode==TEXT("TextFile") )
					WriteMasterMap();

				// Close the connections that take too long.
				for( INT i=0; i<MAX_TCP_CONNECTIONS; i++ )
				{
					if( Connections[i]!=0 )
					{
						ConnectionTimes[i] += 10;
						if( ConnectionTimes[i]>20 )
						{
							closesocket( Connections[i] );
							Connections[i] = 0;
							ConnectionTimes[i] = 0;
						}
					}
				}
			}
			if( OperationMode==TEXT("TCPLink") )
				PollConnections();
		}

		CleanUp();
		return 1;
		unguard;
	}

	//
	// Open the sockets.
	//
	void InitSockets( const TCHAR* ConfigFile )
	{
		guard(InitSockets);
		GWarn->Logf( TEXT("!! Initializing sockets.") );
		Ignored = 0;
		Rejected = 0;
		NextConnection = 0;
		for( INT i=0; i<MAX_TCP_CONNECTIONS; i++ )
		{
			ConnectionTimes[i] = 0;
		}
		GConfig->GetInt( TEXT("MasterServer"), TEXT("ListenPort"), ListenPort, ConfigFile );
		Socket = INVALID_SOCKET;

		FString Error;
		::InitSockets( Error );

		// Create.
		Socket = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
		if( Socket==INVALID_SOCKET )
		{
			GWarn->Logf( TEXT("   Failed to create UDP socket.") );
			return;
		}
		else
		{
			// Bind.
			LocalAddr.sin_family = AF_INET;
			LocalAddr.sin_port = htons( ListenPort );
			IntToAddress( LocalAddr.sin_addr, INADDR_ANY );
			INT Result = bind( Socket, (sockaddr*)&LocalAddr, sizeof(LocalAddr) );
			if( Result==SOCKET_ERROR )
			{
				GWarn->Logf( TEXT("   Failed to bind UDP socket.") );
				Socket = INVALID_SOCKET;
				return;
			}
			else
			{
				GWarn->Logf( TEXT("   UDP socket bound at port %i"), ListenPort );
			}
		}

		// The list's socket.
		if( OperationMode==TEXT("TCPLink") )
		{
			TCPSocket = INVALID_SOCKET;
			TCPListenPort = TCPPort;
			TCPSocket = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
			if( TCPSocket==INVALID_SOCKET )
			{
				GWarn->Logf( TEXT("   Failed to create TCP socket.") );
				return;
			}
			else
			{
				TCPAddr.sin_family = AF_INET;
				TCPAddr.sin_port = htons( TCPListenPort );
				IntToAddress( TCPAddr.sin_addr, INADDR_ANY );
				INT Result = bind( TCPSocket, (sockaddr*)&TCPAddr, sizeof(TCPAddr) );
				if( Result==SOCKET_ERROR )
				{
					GWarn->Logf( TEXT("   Failed to bind TCP socket.") );
					TCPSocket = INVALID_SOCKET;
					return;
				}
				else
				{
					GWarn->Logf( TEXT("   TCP socket bound at port %i"), TCPListenPort );
				}
				Result = listen( TCPSocket, SOMAXCONN );
				if( Result==SOCKET_ERROR )
				{
					GWarn->Logf( TEXT("  Failed to listen on TCP socket.") );
					TCPSocket = INVALID_SOCKET;
					return;
				}
				else
				{
					GWarn->Logf( TEXT("   Listening on TCP socket.") );
				}
			}
		}
		unguard;
	}

	//
	// Handle the operator's keys: Q quits. Returns whether to go on.
	//
	UBOOL ConsoleReadInput()
	{
		guard(ConsoleReadInput);
		if( ANSICHAR Key = ReadConsoleKey() )
		{
			if( Key=='Q' || Key=='q' )
				return 0;
		}
		return 1;
		unguard;
	}

	//
	// Service all waiting messages, and accept a waiting connection.
	//
	void ListenSockets()
	{
		guard(ListenSockets);
		sockaddr_in FromAddr;
		fd_set SocketSet;
		INT Status = 1;
		while( Status==1 )
		{
			SOCKLEN FromSize = sizeof(FromAddr);
			timeval SelectTime = { 0, 0 };
			FD_ZERO( &SocketSet );
			FD_SET( Socket, &SocketSet );
			Status = select( 0, &SocketSet, NULL, NULL, &SelectTime );
			if( Status==1 )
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
				else GWarn->Logf( TEXT("!! Error while polling socket: %i"), WSAGetLastError() );
			}
		}
		if( OperationMode==TEXT("TCPLink") )
		{
			timeval SelectTime = { 1, 0 };
			FD_ZERO( &SocketSet );
			FD_SET( TCPSocket, &SocketSet );
			INT Waiting = select( 0, &SocketSet, NULL, NULL, &SelectTime );
			if( Waiting==SOCKET_ERROR )
			{
				GWarn->Logf( TEXT("!! Error checking socket status: %i"), WSAGetLastError() );
			}
			else if( Waiting!=0 )
			{
				SOCKLEN FromSize = sizeof(FromAddr);
				SOCKET NewSocket = accept( TCPSocket, (sockaddr*)&FromAddr, &FromSize );
				if( NewSocket==INVALID_SOCKET )
				{
					GWarn->Logf( TEXT("!! Failed to accept queued connection: %i"), WSAGetLastError() );
				}
				else
				{
					// Make room for the whole list.
					INT Count = 0;
					for( TMap<FString,FString>::TIterator It(MasterMap); It; ++It )
						Count++;
					INT BufferSize = 1024 + Count*30;
					setsockopt( NewSocket, SOL_SOCKET, SO_SNDBUF, (char*)&BufferSize, sizeof(BufferSize) );

					Connections[NextConnection] = NewSocket;
					NextConnection++;
					// The last slot it can reach is past the end of Connections.
					if( NextConnection>MAX_TCP_CONNECTIONS )
						NextConnection = 0;

					FString Challenge = FString::Printf( TEXT("\\basic\\\\secure\\wookie") );
					send( NewSocket, appToAnsi(*Challenge), Challenge.Len(), 0 );
				}
			}
		}
		unguard;
	}

	//
	// Service a server's message.
	//
	void ServiceMessage( FString& Message, sockaddr_in* FromAddr )
	{
		guard(ServiceMessage);
		MessagesServiced++;
		FString Key;
		while( GetNextKey( Message, Key ) )
		{
			if( Key.Len()>0 )
			{
				if( Key==TEXT("heartbeat") )
				{
					FString Port;
					GetNextKey( Message, Port );
					DoHeartbeat( FromAddr, Port );
				}
				else if( Key==TEXT("gamename") )
				{
				}
				else if( Key==TEXT("validate") )
				{
					FString Validation;
					GetNextKey( Message, Validation );
					DoValidate( FromAddr, Validation );
				}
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
	// A server is up: renew its entry, or challenge it if it's new.
	//
	void DoHeartbeat( sockaddr_in* FromAddr, FString& Port )
	{
		guard(DoHeartbeat);
		INT FromPort = FromAddr->sin_port;
		FString Address = IpString( FromAddr->sin_addr ) + TEXT(":") + FString::Printf( TEXT("%i"), FromPort );
		if( MasterMap.Find( Address ) )
		{
			FString Value = FString::Printf( TEXT("%s\\%i"), *Port, HeartbeatTimeout );
			MasterMap.Set( *Address, *Value );
			return;
		}
		else
		{
			INT PortNumber = appAtoi( *Port );
			if( PortNumber==0 )
			{
				GWarn->Logf( TEXT("< Unknown Error Processing Port >") );
				return;
			}
		}

		// Make up a challenge.
		FString Message = FString::Printf( TEXT("\\basic\\\\secure\\") );
		FString Challenge;
		for( INT i=0; i<6; i++ )
		{
			INT Char;
			FLOAT Rand = appFrand();
			if( Rand < 0.18 )
			{
				Rand = appFrand();
				Char = '9' - appFloor( Rand*9 );
			}
			else if( Rand < 0.43 )
			{
				Rand = appFrand();
				Char = 'Z' - appFloor( Rand*25 );
			}
			else
			{
				Rand = appFrand();
				Char = '{' - appFloor( Rand*25 );
			}
			TCHAR Temp[2];
			Temp[0] = Char;
			Temp[1] = 0;
			Challenge = Challenge + (const TCHAR*)Temp;
		}

		// Send it.
		sockaddr_in ToAddr;
		appMemcpy( &ToAddr, FromAddr, sizeof(ToAddr) );
		ToAddr.sin_port = FromPort;
		Message = Message + Challenge;
		INT Sent = sendto( Socket, appToAnsi(*Message), Message.Len(), 0, (sockaddr*)&ToAddr, sizeof(ToAddr) );
		if( Sent==SOCKET_ERROR )
		{
			GWarn->Logf( TEXT("ServiceMessage: Failed to send ValidationChallenge.") );
		}
		BytesSent += Sent;
		FString Value = FString::Printf( TEXT("%s\\%s"), *Challenge, *Port );
		ValidationMap.Set( *Address, *Value );
		unguard;
	}

	//
	// A server's answer to its challenge: list it if it's right.
	//
	void DoValidate( sockaddr_in* FromAddr, FString& Validation )
	{
		guard(DoValidate);
		if( Validation.Len()==8 )
		{
			INT FromPort = FromAddr->sin_port;
			FString Address = IpString( FromAddr->sin_addr ) + TEXT(":") + FString::Printf( TEXT("%i"), FromPort );
			FString* Pending = ValidationMap.Find( Address );
			if( !Pending || !Pending->Len() )
			{
				Ignored++;
				return;
			}
			FString Challenge = Pending->Left( 6 );
			FString Port = Pending->Right( Pending->Len()-7 );
			FString Expected;
			GSValidate( Challenge, Expected );
			if( Expected==Validation )
			{
				FString Value = FString::Printf( TEXT("%s\\%i"), *Port, HeartbeatTimeout );
				if( !MasterMap.Find( Address ) )
					Approved++;
				MasterMap.Set( *Address, *Value );
			}
			else Rejected++;
			ValidationMap.Remove( *Address );
		}
		unguard;
	}

	//
	// The right answer to a challenge.
	//
	void GSValidate( FString& Challenge, FString& Result )
	{
		guard(GSValidate);
		ANSICHAR Key[7], Buffer[7], Encoded[10];
		GetGameSpyKey( Key, *GameName );
		ANSICHAR* Dest = Buffer;
		const TCHAR* Src = *Challenge;
		while( *Src )
			*Dest++ = *Src++;
		EncryptBuffer( (BYTE*)Buffer, 6, (BYTE*)Key );
		EncodeBuffer( (BYTE*)Buffer, 6, (BYTE*)Encoded );
		Result = appFromAnsi( Encoded );
		unguard;
	}

	//
	// Read what the connected clients have to say, and forget those that left.
	//
	void PollConnections()
	{
		guard(PollConnections);
		INT NumClosed = 0;
		INT Closed[MAX_TCP_CONNECTIONS];
		INT i;
		for( i=0; i<MAX_TCP_CONNECTIONS; i++ )
			Closed[i] = 0;
		for( i=0; i<MAX_TCP_CONNECTIONS; i++ )
		{
			if( Connections[i]!=0 )
			{
				ANSICHAR Buffer[240];
				appMemset( Buffer, 0, sizeof(Buffer) );
				timeval SelectTime = { 0, 0 };
				fd_set SocketSet;
				FD_ZERO( &SocketSet );
				FD_SET( (SOCKET)Connections[i], &SocketSet );
				if( select( 0, &SocketSet, NULL, NULL, &SelectTime )==1 )
				{
					INT Bytes = recv( Connections[i], Buffer, sizeof(Buffer), 0 );
					if( Bytes==0 )
					{
						closesocket( Connections[i] );
						Closed[NumClosed] = i;
						NumClosed++;
					}
					else if( Bytes!=SOCKET_ERROR )
					{
						TCHAR Text[240];
						BytesReceived += Bytes;
						Buffer[Bytes] = 0;
						for( INT j=0; j<240; j++ )
							Text[j] = Buffer[j];
						FString Message = FString::Printf( TEXT("%s"), Text );
						ServiceTCPMessage( Message, i );
					}
					else
					{
						closesocket( Connections[i] );
						Closed[NumClosed] = i;
						NumClosed++;
					}
				}
			}
		}
		// Zero marks the unused entries, so connection 0 is never forgotten.
		for( i=0; i<MAX_TCP_CONNECTIONS; i++ )
			if( Closed[i]>0 )
				Connections[Closed[i]] = 0;
		unguard;
	}

	//
	// Service a client's message.
	//
	void ServiceTCPMessage( FString& Message, INT Index )
	{
		guard(ServiceTCPMessage);
		MessagesServiced++;
		FString Key;
		while( GetNextKey( Message, Key ) )
		{
			if( Key.Len()>0 )
			{
				if( Key==TEXT("list") )
				{
					for( TMap<FString,FString>::TIterator It(MasterMap); It; ++It )
					{
						FString Line = FString::Printf( TEXT("\\ip\\") );
						FString Port = It.Value().Left( It.Value().InStr( TEXT("\\") ) );
						FString Ip = It.Key().Left( It.Key().InStr( TEXT(":") ) );
						Line = Line + Ip + FString::Printf( TEXT(":") ) + Port;
						INT Sent = send( Connections[Index], appToAnsi(*Line), Line.Len(), 0 );
						if( Sent!=SOCKET_ERROR )
							BytesSent += Sent;
					}
					FString Final = FString::Printf( TEXT("\\final\\") );
					send( Connections[Index], appToAnsi(*Final), Final.Len(), 0 );
					closesocket( Connections[Index] );
					Connections[Index] = 0;
				}
			}
			Key.Empty();
		}
		unguard;
	}

	//
	// Forget the servers that never answered their challenge.
	//
	void PurgeValidationMap()
	{
		guard(PurgeValidationMap);
		ValidationMap.Empty();
		unguard;
	}

	//
	// Age the listed servers, and drop those whose heartbeats stopped.
	//
	void PurgeMasterMap()
	{
		guard(PurgeMasterMap);
		TArray<FString> Expired;
		for( TMap<FString,FString>::TIterator It(MasterMap); It; ++It )
		{
			FString Port = It.Value().Left( It.Value().InStr( TEXT("\\") ) );
			FString Time = It.Value().Right( It.Value().Len() - Port.Len() - 1 );
			INT TimeLeft = appAtoi( *Time ) - 10;
			It.Value() = FString::Printf( TEXT("%s\\%i"), *Port, TimeLeft );
			if( TimeLeft<=0 )
				new(Expired)FString( It.Key() );
		}
		for( INT i=0; i<Expired.Num(); i++ )
		{
			MasterMap.Remove( *Expired(i) );
			Approved--;
		}
		unguard;
	}

	//
	// Write the list to a file.
	//
	void WriteMasterMap()
	{
		guard(WriteMasterMap);
		GFileManager->Delete( *OutputFileName );
		FString Text = FString::Printf( TEXT("") );
		for( TMap<FString,FString>::TIterator It(MasterMap); It; ++It )
		{
			FString PortText = It.Value().Left( It.Value().InStr( TEXT("\\") ) );
			INT Port = appAtoi( *PortText );
			Text = FString::Printf( TEXT("%s%s %i %i\r\n"), *Text, *It.Key(), Port, Port+1 );
		}
		appSaveStringToFile( Text, *OutputFileName, GFileManager );
		unguard;
	}

	//
	// Close up and print the statistics.
	//
	void CleanUp()
	{
		guard(CleanUp);
		GWarn->Logf( TEXT("!! Cleaning up and exiting.") );
		closesocket( Socket );
		GWarn->Logf( TEXT("!! Session statistics.") );
		GWarn->Logf( TEXT("   Messages Serviced: %i"), MessagesServiced );
		GWarn->Logf( TEXT("   Bytes Received:    %i"), BytesReceived );
		GWarn->Logf( TEXT("   Bytes Sent:        %i"), BytesSent );
		unguard;
	}
};
IMPLEMENT_CLASS(UMasterServerCommandlet);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
