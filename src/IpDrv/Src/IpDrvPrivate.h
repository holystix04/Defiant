/*=============================================================================
	IpDrvPrivate.h: what IpDrv's own source files share.

	Every file of IpDrv.dll includes this first; IpDrv.cpp makes the
	project's precompiled header from it.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Dependencies.
-----------------------------------------------------------------------------*/

// The system's sockets, and the standard library's threads, before the
// engine's macros.
#include "UnSocket.h"
#include <atomic>

// Unreal.
#include "Engine.h"
#include "UnNet.h"

/*-----------------------------------------------------------------------------
	Socket functions (UnSocket.cpp).
-----------------------------------------------------------------------------*/

// An Internet address as script sees it.
struct FIpAddr
{
	INT Addr;
	INT Port;
};

// Whether the sockets are running (on Windows, WinSock).
extern UBOOL GWinSockRunning;

UBOOL InitSockets( FString& Error );
TCHAR* WinSockErrorName( INT Code=-1 );
UBOOL SameSocketAddress( sockaddr_in& A, sockaddr_in& B );
void AddressToBytes( in_addr Addr, BYTE& Ip1, BYTE& Ip2, BYTE& Ip3, BYTE& Ip4 );
void BytesToAddress( in_addr& Addr, BYTE Ip1, BYTE Ip2, BYTE Ip3, BYTE Ip4 );
void AddressToInt( in_addr Addr, DWORD& Ip );
void IntToAddress( in_addr& Addr, DWORD Ip );
FString IpString( in_addr Addr, INT Port=0 );
UBOOL LookUpHost( const TCHAR* HostName, in_addr& Addr );
ANSICHAR ReadConsoleKey();

/*-----------------------------------------------------------------------------
	FResolveInfo.
-----------------------------------------------------------------------------*/

//
// A host name being looked up on a thread of its own.
//
class FResolveInfo
{
public:
	// Variables.
	in_addr				Addr;
	std::atomic<UBOOL>	Done;		// Set by the lookup's thread when it ends.
	TCHAR				HostName[256];
	TCHAR				Error[256];

	// Functions.
	FResolveInfo( const TCHAR* InHostName );
	UBOOL Resolved()
	{
		return Done;
	}
	const TCHAR* GetError()
	{
		return *Error ? Error : NULL;
	}
	const in_addr GetAddr()
	{
		return Addr;
	}
	const TCHAR* GetHostName()
	{
		return HostName;
	}
};

/*-----------------------------------------------------------------------------
	Script classes.
-----------------------------------------------------------------------------*/

#include "IpDrvClasses.h"

/*-----------------------------------------------------------------------------
	Host addresses.
-----------------------------------------------------------------------------*/

//
// Find this machine's address. Returns whether a socket may be bound to every
// address of the machine, rather than to this one only.
//
inline UBOOL getlocalhostaddr( FOutputDevice& Out, in_addr& HostAddr )
{
	guard(getlocalhostaddr);
	UBOOL AnyAddress = 0;
	IntToAddress( HostAddr, INADDR_ANY );
	TCHAR Home[256]=TEXT(""), HostName[256]=TEXT("");
	ANSICHAR RawName[256]="";
	if( gethostname( RawName, ARRAY_COUNT(RawName) ) )
		Out.Logf( TEXT("%s: gethostname failed (%s)"), TEXT("WinSock"), WinSockErrorName() );
	appStrcpy( HostName, appFromAnsi(RawName) );
	if( Parse( appCmdLine(), TEXT("MULTIHOME="), Home, ARRAY_COUNT(Home) ) )
	{
		TCHAR *A, *B, *C, *D;
		A = Home;
		if
		(	A
		&&	((B=appStrchr(A,'.'))!=NULL)
		&&	((C=appStrchr(B+1,'.'))!=NULL)
		&&	((D=appStrchr(C+1,'.'))!=NULL) )
		{
			BytesToAddress( HostAddr, appAtoi(A), appAtoi(B+1), appAtoi(C+1), appAtoi(D+1) );
		}
		else Out.Logf( TEXT("Invalid multihome IP address %s"), Home );
	}
	else
	{
		if( !LookUpHost( HostName, HostAddr ) )
		{
			Out.Logf( TEXT("getaddrinfo failed for %s"), HostName );
		}
		else
		{
			if( !ParseParam(appCmdLine(),TEXT("PRIMARYNET")) )
				AnyAddress = 1;
			static UBOOL First=0;
			if( !First )
			{
				First = 1;
				debugf( NAME_Init, TEXT("%s: I am %s (%s)"), TEXT("WinSock"), HostName, *IpString( HostAddr ) );
			}
		}
	}
	return AnyAddress;
	unguard;
}

//
// Bind a socket to a port, or failing that to the first free one of PortCount
// ports PortInc apart. Returns the port, or 0 if none could be had.
//
inline INT BindFirstFreePort( SOCKET s, sockaddr_in* Addr, INT PortCount, INT PortInc )
{
	guard(BindFirstFreePort);
	for( INT i=0; i<PortCount; i++ )
	{
		if( !bind( s, (sockaddr*)Addr, sizeof(sockaddr_in) ) )
		{
			if( ntohs(Addr->sin_port)!=0 )
			{
				return ntohs(Addr->sin_port);
			}
			else
			{
				// The system chose the port.
				sockaddr_in NewAddr;
				SOCKLEN AddrSize = sizeof(NewAddr);
				getsockname( s, (sockaddr*)&NewAddr, &AddrSize );
				return ntohs(NewAddr.sin_port);
			}
		}
		if( Addr->sin_port==0 )
			break;
		Addr->sin_port = htons( ntohs(Addr->sin_port) + PortInc );
	}
	return 0;
	unguard;
}

//
// The address to bind sockets to.
//
inline in_addr getlocalbindaddr( FOutputDevice& Out )
{
	guard(getlocalbindaddr);
	in_addr BindAddr;
	if( getlocalhostaddr( Out, BindAddr ) )
		IntToAddress( BindAddr, INADDR_ANY );
	return BindAddr;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
