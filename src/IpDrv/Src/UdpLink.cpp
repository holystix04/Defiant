/*=============================================================================
	UdpLink.cpp: Script's connectionless Internet sockets.
=============================================================================*/

#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	AUdpLink implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(AUdpLink);

//
// Constructor.
//
AUdpLink::AUdpLink()
{
	guard(AUdpLink::AUdpLink);
	unguard;
}

//
// Destroy: Close the socket.
//
void AUdpLink::Destroy()
{
	guard(AUdpLink::Destroy);
	if( GetSocket() )
		closesocket( GetSocket() );
	Super::Destroy();
	unguard;
}

//
// Bind the socket to a port, or to the first free one from there on.
//
void AUdpLink::execBindPort( FFrame& Stack, RESULT_DECL )
{
	guard(AUdpLink::execBindPort);
	P_GET_INT(InPort);
	P_GET_UBOOL(bUseNextAvailable);
	P_FINISH;
	if( GWinSockRunning )
	{
		if( GetSocket()==INVALID_SOCKET )
		{
			GetSocket() = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
			if( GetSocket()!=INVALID_SOCKET )
			{
				UBOOL TrueBuffer = 1;
				if( setsockopt( GetSocket(), SOL_SOCKET, SO_BROADCAST, (char*)&TrueBuffer, sizeof(TrueBuffer) )==0 )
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
							*(INT*)Result = BoundPort;
							Port = ntohs( Addr.sin_port );
							return;
						}
						else Stack.Logf( TEXT("BindPort: ioctlsocket failed") );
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
	unguard;
}

//
// Send a string.
//
void AUdpLink::execSendText( FFrame& Stack, RESULT_DECL )
{
	guard(AUdpLink::execSendText);
	P_GET_STRUCT(FIpAddr,IpAddr);
	P_GET_STR(Str);
	P_FINISH;
	if( GetSocket() )
	{
		sockaddr_in Addr;
		Addr.sin_family      = AF_INET;
		Addr.sin_port        = htons( IpAddr.Port );
		Addr.sin_addr.s_addr = htonl( IpAddr.Addr );
		INT Sent = sendto( GetSocket(), appToAnsi(*Str), Str.Len(), 0, (sockaddr*)&Addr, sizeof(Addr) );
		if( !Sent )
		{
			Stack.Logf( TEXT("SentText: sendto failed") );
			*(UBOOL*)Result = 0;
			return;
		}
	}
	*(UBOOL*)Result = 1;
	unguard;
}

//
// Send bytes. Returns 1 if nothing was sent, and 0 otherwise, also after a
// socket error.
//
void AUdpLink::execSendBinary( FFrame& Stack, RESULT_DECL )
{
	guard(AUdpLink::execSendBinary);
	P_GET_STRUCT(FIpAddr,IpAddr);
	P_GET_INT(Count);
	P_GET_ARRAY_REF(BYTE,B);
	P_FINISH;
	if( GetSocket() )
	{
		sockaddr_in Addr;
		Addr.sin_family      = AF_INET;
		Addr.sin_port        = htons( IpAddr.Port );
		Addr.sin_addr.s_addr = htonl( IpAddr.Addr );
		INT Sent = sendto( GetSocket(), (char*)B, Count, 0, (sockaddr*)&Addr, sizeof(Addr) );
		if( !Sent )
		{
			Stack.Logf( TEXT("SendBinary: sendto failed") );
			*(UBOOL*)Result = 1;
			return;
		}
	}
	*(UBOOL*)Result = 0;
	unguard;
}

//
// Tick: Receive data, or see whether there is any.
//
UBOOL AUdpLink::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	guard(AUdpLink::Tick);
	UBOOL Result = Super::Tick( DeltaTime, TickType );
	if( GetSocket() )
	{
		if( ReceiveMode==RMODE_Event )
		{
			BYTE Buffer[4096];
			sockaddr_in FromAddr;
			SOCKLEN FromSize = sizeof(FromAddr);
			INT Count = recvfrom( GetSocket(), (char*)Buffer, sizeof(Buffer)-1, 0, (sockaddr*)&FromAddr, &FromSize );
			if( Count!=SOCKET_ERROR )
			{
				FIpAddr Addr;
				Addr.Addr = ntohl( FromAddr.sin_addr.s_addr );
				Addr.Port = ntohs( FromAddr.sin_port );
				if( LinkMode==MODE_Text )
				{
					Buffer[Count] = 0;
					eventReceivedText( Addr, appFromAnsi((ANSICHAR*)Buffer) );
				}
				else if( LinkMode==MODE_Line )
				{
					Buffer[Count] = 0;
					eventReceivedLine( Addr, appFromAnsi((ANSICHAR*)Buffer) );
				}
				else if( LinkMode==MODE_Binary )
				{
					eventReceivedBinary( Addr, Count, Buffer );
				}
			}
		}
		else if( ReceiveMode==RMODE_Manual )
		{
			fd_set SocketSet;
			TIMEVAL SelectTime = {0,0};
			FD_ZERO( &SocketSet );
			FD_SET( (SOCKET)Socket, &SocketSet );
			INT Error = select( Socket+1, &SocketSet, 0, 0, &SelectTime );
			if( Error==0 || Error==SOCKET_ERROR )
				DataPending = 0;
			else
				DataPending = 1;
		}
	}
	return Result;
	unguard;
}

//
// Receive a string.
//
void AUdpLink::execReadText( FFrame& Stack, RESULT_DECL )
{
	guard(AUdpLink::execReadText);
	P_GET_STRUCT_REF(FIpAddr,Addr);
	P_GET_STR_REF(Str);
	P_FINISH;
	*Str = TEXT("");
	if( GetSocket() )
	{
		BYTE Buffer[4096];
		sockaddr_in FromAddr;
		SOCKLEN FromSize = sizeof(FromAddr);
		INT Count = recvfrom( GetSocket(), (char*)Buffer, sizeof(Buffer), 0, (sockaddr*)&FromAddr, &FromSize );
		if( Count!=SOCKET_ERROR )
		{
			Addr->Addr = ntohl( FromAddr.sin_addr.s_addr );
			Addr->Port = ntohs( FromAddr.sin_port );
			*Str = appFromAnsi( (ANSICHAR*)Buffer );
			*(INT*)Result = Count;
		}
		else
		{
			*(INT*)Result = 0;
			if( WSAGetLastError()!=WSAEWOULDBLOCK )
				debugf( NAME_Log, TEXT("ReadText: Error reading text.") );
			return;
		}
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

//
// Receive bytes.
//
void AUdpLink::execReadBinary( FFrame& Stack, RESULT_DECL )
{
	guard(AUdpLink::execReadBinary);
	P_GET_STRUCT_REF(FIpAddr,Addr);
	P_GET_INT(Count);
	P_GET_ARRAY_REF(BYTE,B);
	P_FINISH;
	if( GetSocket() )
	{
		sockaddr_in FromAddr;
		SOCKLEN FromSize = sizeof(FromAddr);
		INT Received = recvfrom( GetSocket(), (char*)B, Min(Count,255), 0, (sockaddr*)&FromAddr, &FromSize );
		if( Received!=SOCKET_ERROR )
		{
			Addr->Addr = ntohl( FromAddr.sin_addr.s_addr );
			Addr->Port = ntohs( FromAddr.sin_port );
			*(INT*)Result = Received;
		}
		else
		{
			*(INT*)Result = 0;
			if( WSAGetLastError()!=WSAEWOULDBLOCK )
				debugf( NAME_Log, TEXT("ReadBinary: Error reading text.") );
			return;
		}
		return;
	}
	*(INT*)Result = 0;
	unguardexec;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
