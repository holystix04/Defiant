/*=============================================================================
	TcpNetDriver.cpp: the Internet network driver: the game's own client/server
	traffic, sent as UDP packets.
=============================================================================*/

#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	Declarations.
-----------------------------------------------------------------------------*/

// Size of a network packet.
#define MAX_PACKET_SIZE 512

// What a packet costs on top of its data.
#define PACKET_OVERHEAD 32

// Room for a received packet.
#define RECEIVE_BUFFER 576

// Whether WinSock is running.
UBOOL GWinSockRunning;

/*-----------------------------------------------------------------------------
	UTcpipConnection.
-----------------------------------------------------------------------------*/

//
// A connection to one remote machine. All of a driver's connections share the
// driver's socket.
//
class DLL_EXPORT UTcpipConnection : public UNetConnection
{
	DECLARE_CLASS(UTcpipConnection,UNetConnection,CLASS_Config|CLASS_Transient,IpDrv)
	NO_DEFAULT_CONSTRUCTOR(UTcpipConnection)

	// Variables.
	sockaddr_in		RemoteAddr;
	SOCKET			Socket;
	UBOOL			OpenedLocally;
	FResolveInfo*	ResolveInfo;

	// Constructors.
	UTcpipConnection( SOCKET InSocket, UNetDriver* InDriver, sockaddr_in InRemoteAddr, EConnectionState InState, UBOOL InOpenedLocally, const FURL& InURL )
	:	UNetConnection	( InDriver, InURL )
	,	RemoteAddr		( InRemoteAddr )
	,	Socket			( InSocket )
	,	OpenedLocally	( InOpenedLocally )
	{
		guard(UTcpipConnection::UTcpipConnection);
		State          = InState;
		MaxPacket      = MAX_PACKET_SIZE;
		PacketOverhead = PACKET_OVERHEAD;
		InitOut();

		// Find the host's address when it's us who connects.
		if( InOpenedLocally )
		{
			const TCHAR* s = *InURL.Host;
			INT i;
			for( i=0; i<4 && s!=NULL && *s>='0' && *s<='9'; i++ )
			{
				s = appStrchr( s, '.' );
				if( s )
					s++;
			}
			if( i==4 && s==NULL )
			{
				// It's given as numbers.
				IntToAddress( RemoteAddr.sin_addr, inet_addr( appToAnsi(*InURL.Host) ) );
			}
			else
			{
				// It's a name, to be looked up.
				ResolveInfo = new FResolveInfo( *InURL.Host );
			}
		}
		unguard;
	}

	// UNetConnection interface.
	void LowLevelSend( void* Data, INT Count )
	{
		guard(UTcpipConnection::LowLevelSend);
		if( ResolveInfo )
		{
			// Nothing can be sent until the address is known.
			if( !ResolveInfo->Resolved() )
			{
				return;
			}
			else if( ResolveInfo->GetError() )
			{
				debugf( NAME_Log, TEXT("%s"), ResolveInfo->GetError() );
				Driver->ServerConnection->State = USOCK_Closed;
				delete ResolveInfo;
				ResolveInfo = NULL;
				return;
			}
			else
			{
				RemoteAddr.sin_addr = ResolveInfo->GetAddr();
				debugf( TEXT("Resolved %s (%s)"), ResolveInfo->GetHostName(), *IpString( ResolveInfo->GetAddr() ) );
				delete ResolveInfo;
				ResolveInfo = NULL;
			}
		}
		clock(Driver->SendCycles);
		if( sendto( Socket, (char*)Data, Count, 0, (sockaddr*)&RemoteAddr, sizeof(RemoteAddr) )!=Count )
			debugf( NAME_DevNet, TEXT("Failed to send UDP packet") );
		unclock(Driver->SendCycles);
		unguard;
	}
	FString LowLevelGetRemoteAddress()
	{
		guard(UTcpipConnection::LowLevelGetRemoteAddress);
		return IpString( RemoteAddr.sin_addr, ntohs(RemoteAddr.sin_port) );
		unguard;
	}
	FString LowLevelDescribe()
	{
		guard(UTcpipConnection::LowLevelDescribe);
		return FString::Printf
		(
			TEXT("%s %s state: %s"),
			*URL.Host,
			*IpString( RemoteAddr.sin_addr, ntohs(RemoteAddr.sin_port) ),
			State==USOCK_Pending ? TEXT("Pending")
			: State==USOCK_Open ? TEXT("Open")
			: State==USOCK_Closed ? TEXT("Closed")
			: TEXT("Invalid")
		);
		unguard;
	}
};
IMPLEMENT_CLASS(UTcpipConnection);

/*-----------------------------------------------------------------------------
	UTcpNetDriver.
-----------------------------------------------------------------------------*/

//
// The Internet network driver.
//
class DLL_EXPORT UTcpNetDriver : public UNetDriver
{
	DECLARE_CLASS(UTcpNetDriver,UNetDriver,CLASS_Config|CLASS_Transient,IpDrv)

	// Variables.
	sockaddr_in	LocalAddr;
	SOCKET		Socket;

	// UNetDriver interface.
	UBOOL InitConnect( FNetworkNotify* InNotify, FURL& ConnectURL, FString& Error )
	{
		guard(UTcpNetDriver::InitConnect);
		if( !Super::InitConnect( InNotify, ConnectURL, Error ) )
			return 0;
		if( !InitBase( 1, InNotify, ConnectURL, Error ) )
			return 0;

		// Connect to the server. Its address is set once it's known.
		sockaddr_in ServerAddr;
		ServerAddr.sin_family = AF_INET;
		ServerAddr.sin_port   = htons( ConnectURL.Port );
		BytesToAddress( ServerAddr.sin_addr, 0, 0, 0, 0 );
		ServerConnection = new UTcpipConnection( Socket, this, ServerAddr, USOCK_Pending, 1, ConnectURL );
		debugf( NAME_DevNet, TEXT("Game client on port %i, rate %i"), ntohs(LocalAddr.sin_port), ServerConnection->CurrentNetSpeed );

		// The first channel carries the control messages.
		GetServerConnection()->CreateChannel( CHTYPE_Control, 1, 0 );

		return 1;
		unguard;
	}
	UBOOL InitListen( FNetworkNotify* InNotify, FURL& LocalURL, FString& Error )
	{
		guard(UTcpNetDriver::InitListen);
		if( !Super::InitListen( InNotify, LocalURL, Error ) )
			return 0;
		if( !InitBase( 0, InNotify, LocalURL, Error ) )
			return 0;

		// Tell the caller where we are.
		LocalURL.Host = IpString( LocalAddr.sin_addr );
		LocalURL.Port = ntohs( LocalAddr.sin_port );
		debugf( NAME_DevNet, TEXT("TcpNetDriver on port %i"), LocalURL.Port );

		return 1;
		unguard;
	}
	void TickDispatch( FLOAT DeltaTime )
	{
		guard(UTcpNetDriver::TickDispatch);
		Super::TickDispatch( DeltaTime );

		// Handle every packet that has arrived.
		for( ; ; )
		{
			// Get the next one, if any.
			BYTE Data[RECEIVE_BUFFER];
			sockaddr_in FromAddr;
			clock(RecvCycles);
			fd_set SocketSet;
			FD_ZERO( &SocketSet );
			FD_SET( Socket, &SocketSet );
			timeval SelectTime = {0,0};
			INT Result = select( Socket+1, &SocketSet, NULL, NULL, &SelectTime );
			if( Result==0 || Result==SOCKET_ERROR )
				break;
			SOCKLEN FromSize = sizeof(FromAddr);
			INT Size = recvfrom( Socket, (char*)Data, sizeof(Data), 0, (sockaddr*)&FromAddr, &FromSize );
			unclock(RecvCycles);
			if( Size==SOCKET_ERROR )
			{
				if( WSAGetLastError()!=WSAEWOULDBLOCK )
				{
					static UBOOL FirstError=1;
					if( FirstError )
						debugf( TEXT("UDP recvfrom error: %i"), WSAGetLastError() );
					FirstError = 0;
				}
				break;
			}

			// Find the connection it's for.
			UTcpipConnection* Connection = NULL;
			if( GetServerConnection() && SameSocketAddress( GetServerConnection()->RemoteAddr, FromAddr ) )
				Connection = GetServerConnection();
			for( INT i=0; i<ClientConnections.Num() && !Connection; i++ )
				if( SameSocketAddress( ((UTcpipConnection*)ClientConnections(i))->RemoteAddr, FromAddr ) )
					Connection = (UTcpipConnection*)ClientConnections(i);

			// Nobody we know: perhaps a new client.
			if( !Connection && Notify->NotifyAcceptingConnection()==ACCEPTC_Accept )
			{
				Connection = new UTcpipConnection( Socket, this, FromAddr, USOCK_Open, 0, FURL() );
				Connection->URL.Host = IpString( FromAddr.sin_addr );
				Notify->NotifyAcceptedConnection( Connection );
				ClientConnections.AddItem( Connection );
			}

			// Hand it over.
			if( Connection )
				Connection->ReceivedRawPacket( Data, Size );
		}
		unguard;
	}
	FString LowLevelGetNetworkNumber()
	{
		guard(UTcpNetDriver::LowLevelGetNetworkNumber);
		return IpString( LocalAddr.sin_addr );
		unguard;
	}
	void LowLevelDestroy()
	{
		guard(UTcpNetDriver::LowLevelDestroy);
		if( Socket )
		{
			if( closesocket( Socket ) )
				debugf( NAME_Exit, TEXT("WinSock closesocket error (%i)"), WSAGetLastError() );
			Socket = 0;
			debugf( NAME_Exit, TEXT("WinSock shut down") );
		}
		unguard;
	}

	// UTcpNetDriver interface.
	UBOOL InitBase( UBOOL Connect, FNetworkNotify* InNotify, FURL& URL, FString& Error )
	{
		guard(UTcpNetDriver::UTcpNetDriver);

		// Start WinSock.
		if( !InitSockets( Error ) )
			return 0;

		// Make the socket.
		Socket = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
		if( Socket==INVALID_SOCKET )
		{
			Socket = 0;
			Error = FString::Printf( TEXT("WinSock: socket failed (%i)"), WinSockErrorName() );
			return 0;
		}
		UBOOL AllowBroadcast=1;
		if( setsockopt( Socket, SOL_SOCKET, SO_BROADCAST, (char*)&AllowBroadcast, sizeof(AllowBroadcast) ) )
		{
			Error = FString::Printf( TEXT("%s: setsockopt SO_BROADCAST failed (%i)"), TEXT("WinSock"), WinSockErrorName() );
			return 0;
		}
		UBOOL ReuseAddr=1;
		if( setsockopt( Socket, SOL_SOCKET, SO_REUSEADDR, (char*)&ReuseAddr, sizeof(ReuseAddr) ) )
			debugf( TEXT("setsockopt with SO_REUSEADDR failed") );

		// A server takes more traffic, so it needs longer queues.
		INT ReceiveQueue = Connect ? 0x8000 : 0x20000;
		INT SendQueue = Connect ? 0x8000 : 0x20000;
		SOCKLEN OptLen = sizeof(ReceiveQueue);
		setsockopt( Socket, SOL_SOCKET, SO_RCVBUF, (char*)&ReceiveQueue, OptLen );
		getsockopt( Socket, SOL_SOCKET, SO_RCVBUF, (char*)&ReceiveQueue, &OptLen );
		setsockopt( Socket, SOL_SOCKET, SO_SNDBUF, (char*)&SendQueue, OptLen );
		getsockopt( Socket, SOL_SOCKET, SO_SNDBUF, (char*)&SendQueue, &OptLen );
		debugf( NAME_Init, TEXT("%s: Socket queue %i / %i"), TEXT("WinSock"), ReceiveQueue, SendQueue );

		// Bind it to our port.
		LocalAddr.sin_family = AF_INET;
		LocalAddr.sin_addr   = getlocalbindaddr( *GLog );
		LocalAddr.sin_port   = 0;
		UBOOL PortGiven      = 0;
		if( !Connect )
		{
			// A server's port comes from the command line or the URL.
			PortGiven          = Parse( appCmdLine(), TEXT("PORT="), URL.Port );
			LocalAddr.sin_port = htons( URL.Port );
		}
		INT FirstPort = ntohs( LocalAddr.sin_port );
		INT BoundPort = BindFirstFreePort( Socket, &LocalAddr, PortGiven ? 1 : 20, 1 );
		if( BoundPort==0 )
		{
			Error = FString::Printf( TEXT("%s: binding to port %i failed (%i)"), TEXT("WinSock"), FirstPort, WinSockErrorName() );
			return 0;
		}
		if( !SetNonBlocking( Socket ) )
		{
			Error = FString::Printf( TEXT("%s: ioctlsocket failed (%i)"), TEXT("WinSock"), WinSockErrorName() );
			return 0;
		}

		return 1;
		unguard;
	}
	UTcpipConnection* GetServerConnection()
	{
		return (UTcpipConnection*)ServerConnection;
	}
};
IMPLEMENT_CLASS(UTcpNetDriver);

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
