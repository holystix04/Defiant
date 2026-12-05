/*=============================================================================
	TcpLink.cpp: Script's TCP connections.
=============================================================================*/

#include "IpDrvPrivate.h"

// Sizes.
#define MAX_SEND_SIZE    512  /* Most bytes handed to a socket in one go. */
#define POLL_BUFFER_SIZE 1000 /* Buffer that polled data is read into. */

IMPLEMENT_CLASS(ATcpLink);

/*-----------------------------------------------------------------------------
	ATcpLink.
-----------------------------------------------------------------------------*/

//
// Constructor.
//
ATcpLink::ATcpLink()
{
	guard(ATcpLink::ATcpLink);
	LinkState = STATE_Initialized;
	unguard;
}

//
// Close the sockets.
//
void ATcpLink::Destroy()
{
	guard(ATcpLink::Destroy);
	if( GetSocket() )
		closesocket( GetSocket() );
	if( RemoteSocket!=INVALID_SOCKET )
		closesocket( RemoteSocket );
	Super::Destroy();
	unguard;
}

//
// Make the socket and bind it to a port. Returns the port, or 0.
//
void ATcpLink::execBindPort( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execBindPort);
	P_GET_INT_OPTX(InPort,0);
	P_GET_UBOOL_OPTX(bUseNextAvailable,0);
	P_FINISH;
	if( GWinSockRunning )
	{
		if( GetSocket()==INVALID_SOCKET )
		{
			GetSocket() = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
			UBOOL ReuseAddr = 1;
			setsockopt( GetSocket(), SOL_SOCKET, SO_REUSEADDR, (char*)&ReuseAddr, sizeof(ReuseAddr) );
			if( GetSocket()!=INVALID_SOCKET )
			{
				LINGER Linger;
				Linger.l_onoff  = 1;
				Linger.l_linger = 0;
				if( setsockopt( GetSocket(), SOL_SOCKET, SO_LINGER, (char*)&Linger, sizeof(Linger) )==0 )
				{
					sockaddr_in Addr;
					Addr.sin_family = AF_INET;
					Addr.sin_addr   = getlocalbindaddr( Stack );
					Addr.sin_port   = htons( InPort );
					INT BoundPort = BindFirstFreePort( GetSocket(), &Addr, bUseNextAvailable ? 20 : 1, 1 );
					if( BoundPort )
					{
						if( SetNonBlocking( GetSocket() ) )
						{
							Port = ntohs( Addr.sin_port );
							LinkState = STATE_Ready;
							*(INT*)Result = BoundPort;
							return;
						}
						else Stack.Logf( TEXT("BindPort: ioctlsocket or fcntl failed") );
					}
					else Stack.Logf( TEXT("BindPort: bind failed") );
				}
				else Stack.Logf( TEXT("BindPort: setsockopt failed") );
			}
			else Stack.Logf( TEXT("BindPort: socket failed") );
			closesocket( GetSocket() );
			GetSocket() = 0;
		}
		else Stack.Logf( TEXT("BindPort: already bound") );
	}
	else Stack.Logf( TEXT("BindPort: winsock failed") );
	*(INT*)Result = 0;
	unguardexec;
}

//
// Whether there's a connection.
//
void ATcpLink::execIsConnected( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execIsConnected);
	P_FINISH;
	timeval SelectTime = {0,0};
	fd_set SocketSet;
	if( LinkState==STATE_Initialized )
	{
		*(DWORD*)Result = 0;
		return;
	}
	if( LinkState==STATE_Listening && GetSocket() )
	{
		FD_ZERO( &SocketSet );
		FD_SET( (SOCKET)RemoteSocket, &SocketSet );
		INT Error = select( RemoteSocket+1, NULL, &SocketSet, NULL, &SelectTime );
		if( Error!=SOCKET_ERROR && Error!=0 )
		{
			*(DWORD*)Result = 1;
			return;
		}
	}
	if( GetSocket() )
	{
		FD_ZERO( &SocketSet );
		FD_SET( GetSocket(), &SocketSet );
		INT Error = select( GetSocket()+1, NULL, &SocketSet, NULL, &SelectTime );
		if( Error!=SOCKET_ERROR && Error!=0 )
		{
			*(DWORD*)Result = 1;
			return;
		}
	}
	*(DWORD*)Result = 0;
	unguardexec;
}

//
// Wait for connections.
//
void ATcpLink::execListen( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execListen);
	P_FINISH;
	if( GWinSockRunning && GetSocket() )
	{
		if( LinkState!=STATE_ListenClosing )
		{
			if( LinkState!=STATE_Ready )
			{
				*(DWORD*)Result = 0;
				return;
			}
			INT Error = listen( GetSocket(), 1 );
			if( Error==SOCKET_ERROR )
			{
				Stack.Logf( TEXT("Listen: listen failed") );
				*(DWORD*)Result = 0;
				return;
			}
		}
		LinkState = STATE_Listening;
		SendFIFO.Empty();
		*(DWORD*)Result = 1;
		return;
	}
	*(DWORD*)Result = 1;
	unguardexec;
}

//
// Keep the connection going.
//
UBOOL ATcpLink::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	guard(ATcpLink::Tick);
	UBOOL Result = Super::Tick( DeltaTime, TickType );
	if( GetSocket() )
	{
		switch( LinkState )
		{
			case STATE_Listening:
				CheckConnectionQueue();
				// Fall through.
			case STATE_Connected:
				PollConnections();
				FlushSendBuffer();
				break;
			case STATE_Connecting:
				CheckConnectionAttempt();
				PollConnections();
				break;
			case STATE_ListenClosePending:
			case STATE_ConnectClosePending:
				PollConnections();
				if( !FlushSendBuffer() )
					ShutdownConnection();
				break;
		}
	}

	// See if the other side hung up.
	SOCKET* CheckSocket;
	switch( LinkState )
	{
		case STATE_Listening:
		case STATE_ListenClosePending:
		case STATE_ListenClosing:
			CheckSocket = (SOCKET*)&RemoteSocket;
			break;
		case STATE_Connected:
		case STATE_ConnectClosePending:
		case STATE_ConnectClosing:
			CheckSocket = &GetSocket();
			break;
		default:
			return Result;
	}
	if( *CheckSocket!=INVALID_SOCKET )
	{
		ANSICHAR Buffer[256];
		timeval SelectTime = {0,0};
		fd_set SocketSet;
		FD_ZERO( &SocketSet );
		FD_SET( *CheckSocket, &SocketSet );
		INT Error = select( *CheckSocket+1, &SocketSet, NULL, NULL, &SelectTime );
		if( Error!=SOCKET_ERROR && Error!=0 )
		{
			INT Count = recv( *CheckSocket, Buffer, 1, MSG_PEEK );
			if( Count==0 )
			{
				if( LinkState!=STATE_Listening )
					LinkState = STATE_Initialized;
				closesocket( *CheckSocket );
				*CheckSocket = INVALID_SOCKET;
				eventClosed();
			}
			if( Count==SOCKET_ERROR )
			{
				if( WSAGetLastError()!=WSAEWOULDBLOCK )
				{
					if( LinkState!=STATE_Listening )
						LinkState = STATE_Initialized;
					closesocket( *CheckSocket );
					*CheckSocket = INVALID_SOCKET;
					eventClosed();
				}
			}
		}
	}
	return Result;
	unguard;
}

//
// Take a connection that is waiting, if any.
//
void ATcpLink::CheckConnectionQueue()
{
	guard(ATcpLink::CheckConnectionQueue);

	// See if there is one.
	timeval SelectTime = {0,0};
	fd_set SocketSet;
	FD_ZERO( &SocketSet );
	FD_SET( GetSocket(), &SocketSet );
	INT Error = select( GetSocket()+1, &SocketSet, NULL, NULL, &SelectTime );
	if( Error==SOCKET_ERROR )
	{
		debugf( NAME_Log, TEXT("CheckConnectionQueue: Error while checking socket status. %i"), WSAGetLastError() );
		return;
	}
	if( Error==0 )
		return;

	// Accept it.
	sockaddr_in ForeignHost;
	SOCKLEN HostSize = sizeof(ForeignHost);
	SOCKET NewSocket = accept( GetSocket(), (sockaddr*)&ForeignHost, &HostSize );
	if( NewSocket==INVALID_SOCKET )
	{
		debugf( NAME_Log, TEXT("CheckConnectionQueue: Failed to accept queued connection: %i"), WSAGetLastError() );
		return;
	}
	if( !AcceptClass && RemoteSocket!=INVALID_SOCKET )
	{
		debugf( NAME_Log, TEXT("Discarding redundant connection attempt.") );
		debugf( NAME_Log, TEXT("Current socket handle is %i"), RemoteSocket );
		return;
	}
	SetNonBlocking( NewSocket );
	if( AcceptClass )
	{
		// A child link takes over the connection.
		if( AcceptClass->IsChildOf( ATcpLink::StaticClass() ) )
		{
			ATcpLink* Child = Cast<ATcpLink>( GetLevel()->SpawnActor( AcceptClass, NAME_None, this, Instigator, Location, Rotation ) );
			if( !Child )
				debugf( NAME_Log, TEXT("Could not spawn AcceptClass!") );
			Child->LinkState = STATE_Connected;
			Child->LinkMode  = LinkMode;
			Child->Socket    = NewSocket;
			AddressToInt( ForeignHost.sin_addr, *(DWORD*)&Child->RemoteAddr.Addr );
			Child->RemoteAddr.Addr = htonl( Child->RemoteAddr.Addr );
			Child->RemoteAddr.Port = ForeignHost.sin_port;
			Child->eventAccepted();
		}
		else debugf( NAME_Log, TEXT("AcceptClass is not a TcpLink!") );
	}
	else
	{
		// It's our own.
		RemoteSocket = NewSocket;
		AddressToInt( ForeignHost.sin_addr, *(DWORD*)&RemoteAddr.Addr );
		RemoteAddr.Addr = htonl( RemoteAddr.Addr );
		RemoteAddr.Port = ForeignHost.sin_port;
		eventAccepted();
	}
	unguard;
}

//
// Look for incoming data.
//
void ATcpLink::PollConnections()
{
	guard(ATcpLink::PollConnections);
	if( ReceiveMode==RMODE_Manual )
	{
		// Only note whether there is any.
		timeval SelectTime = {0,0};
		fd_set SocketSet;
		SOCKET CheckSocket;
		FD_ZERO( &SocketSet );
		if( RemoteSocket!=INVALID_SOCKET )
		{
			FD_SET( (SOCKET)RemoteSocket, &SocketSet );
			CheckSocket = RemoteSocket;
		}
		else
		{
			FD_SET( (SOCKET)Socket, &SocketSet );
			CheckSocket = Socket;
		}
		INT Error = select( CheckSocket+1, &SocketSet, NULL, NULL, &SelectTime );
		if( Error!=0 && Error!=SOCKET_ERROR )
			DataPending = 1;
		else
			DataPending = 0;
	}
	else if( ReceiveMode==RMODE_Event )
	{
		if( LinkMode==MODE_Text )
		{
			ANSICHAR Buffer[POLL_BUFFER_SIZE];
			for( INT i=0; i<POLL_BUFFER_SIZE; i++ )
				Buffer[i] = 0;
			INT Count;
			if( RemoteSocket!=INVALID_SOCKET )
				Count = recv( RemoteSocket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			else
				Count = recv( Socket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			if( Count!=SOCKET_ERROR )
			{
				Buffer[Count] = 0;
				eventReceivedText( appFromAnsi(Buffer) );
			}
		}
		else if( LinkMode==MODE_Line )
		{
			ANSICHAR Buffer[POLL_BUFFER_SIZE];
			for( INT i=0; i<POLL_BUFFER_SIZE; i++ )
				Buffer[i] = 0;
			INT Count;
			if( RemoteSocket!=INVALID_SOCKET )
				Count = recv( RemoteSocket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			else
				Count = recv( Socket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			if( Count!=SOCKET_ERROR )
			{
				Buffer[Count] = 0;
				eventReceivedLine( appFromAnsi(Buffer) );
			}
		}
		else if( LinkMode==MODE_Binary )
		{
			ANSICHAR Buffer[POLL_BUFFER_SIZE];
			for( INT i=0; i<POLL_BUFFER_SIZE; i++ )
				Buffer[i] = 0;
			INT Count;
			if( RemoteSocket!=INVALID_SOCKET )
				Count = recv( RemoteSocket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			else
				Count = recv( Socket, Buffer, POLL_BUFFER_SIZE-1, 0 );
			if( Count!=SOCKET_ERROR )
			{
				eventReceivedBinary( Count, (BYTE*)Buffer );
			}
		}
	}
	unguard;
}

//
// Connect to a remote machine.
//
void ATcpLink::execOpen( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execOpen);
	P_GET_STRUCT(FIpAddr,IpAddr);
	P_FINISH;
	if( GWinSockRunning && GetSocket() )
	{
		sockaddr_in Addr;
		Addr.sin_family      = AF_INET;
		Addr.sin_port        = htons( IpAddr.Port );
		Addr.sin_addr.s_addr = htonl( IpAddr.Addr );
		INT Error = connect( GetSocket(), (sockaddr*)&Addr, sizeof(Addr) );
		if( Error==SOCKET_ERROR && WSAGetLastError()!=WSAEWOULDBLOCK )
		{
			debugf( NAME_Log, TEXT("Open: An error occured while attempting to connect: %i"), WSAGetLastError() );
			*(DWORD*)Result = 0;
			return;
		}
		LinkState = STATE_Connecting;
		SendFIFO.Empty();
	}
	*(DWORD*)Result = 1;
	unguardexec;
}

//
// See if the connection we asked for has been made.
//
void ATcpLink::CheckConnectionAttempt()
{
	guard(ATcpLink::CheckConnectionAttempt);
	timeval SelectTime = {0,0};
	if( GetSocket()==INVALID_SOCKET )
		return;
	fd_set SocketSet;
	FD_ZERO( &SocketSet );
	FD_SET( GetSocket(), &SocketSet );
	INT Error = select( GetSocket()+1, NULL, &SocketSet, NULL, &SelectTime );
	if( Error==SOCKET_ERROR )
	{
		debugf( NAME_Log, TEXT("CheckConnectionAttempt: Error while checking socket status.") );
		return;
	}
	if( Error==0 )
		return;
	LinkState = STATE_Connected;
	eventOpened();
	unguard;
}

//
// Close the connection, once everything is sent.
//
void ATcpLink::execClose( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execClose);
	P_FINISH;
	if( GWinSockRunning && GetSocket() )
	{
		if( LinkState==STATE_Listening )
		{
			// Without a connection there is nothing to send.
			if( RemoteSocket!=INVALID_SOCKET )
				LinkState = STATE_ListenClosePending;
			else
				LinkState = STATE_ListenClosing;
		}
		else LinkState = STATE_ConnectClosePending;
	}
	*(DWORD*)Result = 1;
	unguardexec;
}

//
// Shut the connection down.
//
void ATcpLink::ShutdownConnection()
{
	guard(ATcpLink::ShutdownConnection);
	if( GWinSockRunning && GetSocket() )
	{
		INT Error = 0;
		if( LinkState==STATE_ListenClosePending )
		{
			Error = shutdown( RemoteSocket, 2 );
			if( Error!=SOCKET_ERROR )
				LinkState = STATE_ListenClosing;
		}
		else if( LinkState==STATE_ConnectClosePending )
		{
			Error = shutdown( GetSocket(), 2 );
			if( Error!=SOCKET_ERROR )
				LinkState = STATE_ConnectClosing;
		}
		if( Error==SOCKET_ERROR )
		{
			debugf( NAME_Log, TEXT("Close: Error while attempting to close socket.") );
			if( WSAGetLastError()==WSAENOTSOCK )
				debugf( NAME_Log, TEXT("Close: Tried to close an invalid socket.") );
		}
	}
	unguard;
}

//
// Read text. Returns its length.
//
void ATcpLink::execReadText( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execReadText);
	P_GET_STR_REF(Str);
	P_FINISH;
	if( GWinSockRunning && GetSocket() && (LinkState==STATE_Listening || LinkState==STATE_Connected) )
	{
		ANSICHAR Buffer[256];
		appMemset( Buffer, 0, sizeof(Buffer) );
		INT Count;
		if( RemoteSocket!=INVALID_SOCKET )
			Count = recv( RemoteSocket, Buffer, sizeof(Buffer)-1, 0 );
		else
			Count = recv( GetSocket(), Buffer, sizeof(Buffer)-1, 0 );
		if( Count==SOCKET_ERROR )
		{
			*(INT*)Result = 0;
			if( WSAGetLastError()!=WSAEWOULDBLOCK )
				debugf( NAME_Log, TEXT("ReadText: Error reading text.") );
			return;
		}
		*Str = appFromAnsi( Buffer );
		*(INT*)Result = Count;
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

//
// Send what is waiting to be sent. Returns whether some is left.
//
UBOOL ATcpLink::FlushSendBuffer()
{
	guard(ATcpLink::FlushSendBuffer);
	if
	(	LinkState==STATE_Listening
	||	LinkState==STATE_Connected
	||	LinkState==STATE_ConnectClosePending
	||	LinkState==STATE_ListenClosePending )
	{
		INT Count = Min<INT>( SendFIFO.Num(), MAX_SEND_SIZE );
		while( Count>0 )
		{
			INT Sent;
			if( RemoteSocket!=INVALID_SOCKET )
				Sent = send( RemoteSocket, (char*)&SendFIFO(0), Count, 0 );
			else
				Sent = send( GetSocket(), (char*)&SendFIFO(0), Count, 0 );
			if( Sent==SOCKET_ERROR )
				return 1;
			SendFIFO.Remove( 0, Sent );
			Count = Min<INT>( SendFIFO.Num(), MAX_SEND_SIZE );
		}
	}
	return 0;
	unguard;
}

//
// Send data. Returns the number of bytes taken.
//
void ATcpLink::execSendBinary( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execSendBinary);
	P_GET_INT(Count);
	P_GET_ARRAY_REF(BYTE,B);
	P_FINISH;
	if( GWinSockRunning && GetSocket() )
	{
		INT Index = SendFIFO.Add( Count );
		for( INT i=0; i<Count; i++ )
			SendFIFO(Index+i) = B[i];
		*(INT*)Result = Count;
		FlushSendBuffer();
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

//
// Send text, as a line in line mode. Returns the number of characters taken.
//
void ATcpLink::execSendText( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execSendText);
	P_GET_STR(Str);
	P_FINISH;
	*(INT*)Result = 0;
	if( GWinSockRunning && GetSocket() )
	{
		if( LinkMode==MODE_Line )
			Str += TEXT("\r\n");
		const ANSICHAR* Text = appToAnsi( *Str );
		INT Count = Str.Len();
		INT Index = SendFIFO.Add( Count );
		for( INT i=0; i<Count; i++ )
			SendFIFO(Index+i) = Text[i];
		*(INT*)Result = Count;
		FlushSendBuffer();
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

//
// Read data. Returns the number of bytes read.
//
void ATcpLink::execReadBinary( FFrame& Stack, RESULT_DECL )
{
	guard(ATcpLink::execReadBinary);
	P_GET_INT(Count);
	P_GET_ARRAY_REF(BYTE,B);
	P_FINISH;
	if( GWinSockRunning && GetSocket() && (LinkState==STATE_Listening || LinkState==STATE_Connected) )
	{
		INT BytesRead;
		if( RemoteSocket!=INVALID_SOCKET )
			BytesRead = recv( RemoteSocket, (char*)B, Count, 0 );
		else
			BytesRead = recv( GetSocket(), (char*)B, Count, 0 );
		if( BytesRead==SOCKET_ERROR )
		{
			*(INT*)Result = 0;
			if( WSAGetLastError()!=WSAEWOULDBLOCK )
				debugf( NAME_Log, TEXT("ReadBinary: Error reading bytes.") );
			return;
		}
		*(INT*)Result = BytesRead;
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
