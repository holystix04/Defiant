/*=============================================================================
	UnSocket.cpp: the sockets' startup, error names and the Internet address
	helpers all of the driver's files share.
=============================================================================*/

// The standard library first, before the engine's macros.
#include <string.h>
#include <thread>
#ifdef _WIN32
#include <conio.h>
#else
#include <poll.h>
#endif
#include "IpDrvPrivate.h"

/*-----------------------------------------------------------------------------
	Host name lookup.
-----------------------------------------------------------------------------*/

//
// Looks a host name up: its first Internet (IPv4) address. Returns whether
// it has one. (getaddrinfo, unlike the gethostbyname it replaces, may be
// called on any thread, on every platform.)
//
UBOOL LookUpHost( const TCHAR* HostName, in_addr& Addr )
{
	addrinfo Hints;
	memset( &Hints, 0, sizeof(Hints) );
	Hints.ai_family = AF_INET;
	addrinfo* Found = NULL;
	if( getaddrinfo( appToAnsi(HostName), NULL, &Hints, &Found )!=0 || !Found )
		return 0;
	Addr = ((sockaddr_in*)Found->ai_addr)->sin_addr;
	freeaddrinfo( Found );
	return 1;
}

//
// Starts looking a host name up on a thread of its own; Resolved() says
// when it is done.
//
FResolveInfo::FResolveInfo( const TCHAR* InHostName )
:	Done( 0 )
{
	debugf( TEXT("Resolving %s..."), InHostName );
	appStrncpy( HostName, InHostName, ARRAY_COUNT(HostName) );
	*Error = 0;
	Addr.s_addr = 0;
	std::thread( [this]()
	{
		if( !LookUpHost( HostName, Addr ) )
			appSprintf( Error, TEXT("Can't find host %s"), HostName );
		Done = 1;
	}).detach();
}

/*-----------------------------------------------------------------------------
	Startup.
-----------------------------------------------------------------------------*/

//
// Register the driver's names and, the first time, start WinSock. Returns
// whether WinSock is running; Error receives what went wrong.
//
UBOOL InitSockets( FString& Error )
{
	guard(InitSockets);

	// Names.
	#define NAMES_ONLY
	#define AUTOGENERATE_NAME(name) IPDRV_##name = FName(TEXT(#name),FNAME_Intrinsic);
	#define AUTOGENERATE_FUNCTION(cls,idx,name)
	#include "IpDrvClasses.h"
	#undef AUTOGENERATE_FUNCTION
	#undef AUTOGENERATE_NAME
	#undef NAMES_ONLY

	// WinSock; the sockets of other systems need no starting.
	static UBOOL Tried = 0;
	if( !Tried )
	{
		Tried = 1;
#ifdef _WIN32
		WSADATA WSAData;
		INT Code = WSAStartup( 0x0202, &WSAData );
		if( Code==0 )
		{
			GWinSockRunning = 1;
			debugf
			(
				NAME_Init,
				TEXT("WinSock: version %i.%i (%i.%i), MaxSocks=%i, MaxUdp=%i"),
				WSAData.wVersion>>8, WSAData.wVersion&255,
				WSAData.wHighVersion>>8, WSAData.wHighVersion&255,
				WSAData.iMaxSockets, WSAData.iMaxUdpDg
			);
		}
		else
		{
			TCHAR Tmp[256];
			appSprintf( Tmp, TEXT("WSAStartup failed (%s)"), WinSockErrorName(Code) );
			Error = FString::Printf( TEXT("%s"), Tmp );
		}
#else
		GWinSockRunning = 1;
#endif
	}
	return GWinSockRunning;
	unguard;
}

/*-----------------------------------------------------------------------------
	Errors.
-----------------------------------------------------------------------------*/

//
// The name of a socket error; -1 means the last one. (Elsewhere than on
// Windows, the system's description of it.)
//
TCHAR* WinSockErrorName( INT Code )
{
	if( Code==-1 )
		Code = WSAGetLastError();
#ifndef _WIN32
	static TCHAR Result[256];
	appFromUtf8( strerror(Code), Result, ARRAY_COUNT(Result) );
	return Result;
#else
	#define CASE(n) case n: return TEXT(#n);
	switch( Code )
	{
		CASE(WSAEINTR)
		CASE(WSAEBADF)
		CASE(WSAEACCES)
		CASE(WSAEFAULT)
		CASE(WSAEINVAL)
		CASE(WSAEMFILE)
		CASE(WSAEWOULDBLOCK)
		CASE(WSAEINPROGRESS)
		CASE(WSAEALREADY)
		CASE(WSAENOTSOCK)
		CASE(WSAEDESTADDRREQ)
		CASE(WSAEMSGSIZE)
		CASE(WSAEPROTOTYPE)
		CASE(WSAENOPROTOOPT)
		CASE(WSAEPROTONOSUPPORT)
		CASE(WSAESOCKTNOSUPPORT)
		CASE(WSAEOPNOTSUPP)
		CASE(WSAEPFNOSUPPORT)
		CASE(WSAEAFNOSUPPORT)
		CASE(WSAEADDRINUSE)
		CASE(WSAEADDRNOTAVAIL)
		CASE(WSAENETDOWN)
		CASE(WSAENETUNREACH)
		CASE(WSAENETRESET)
		CASE(WSAECONNABORTED)
		CASE(WSAECONNRESET)
		CASE(WSAENOBUFS)
		CASE(WSAEISCONN)
		CASE(WSAENOTCONN)
		CASE(WSAESHUTDOWN)
		CASE(WSAETOOMANYREFS)
		CASE(WSAETIMEDOUT)
		CASE(WSAECONNREFUSED)
		CASE(WSAELOOP)
		CASE(WSAENAMETOOLONG)
		CASE(WSAEHOSTDOWN)
		CASE(WSAEHOSTUNREACH)
		CASE(WSAENOTEMPTY)
		CASE(WSAEPROCLIM)
		CASE(WSAEUSERS)
		CASE(WSAEDQUOT)
		CASE(WSAESTALE)
		CASE(WSAEREMOTE)
		CASE(WSAEDISCON)
		CASE(WSASYSNOTREADY)
		CASE(WSAVERNOTSUPPORTED)
		CASE(WSANOTINITIALISED)
		CASE(WSAHOST_NOT_FOUND)
		CASE(WSATRY_AGAIN)
		CASE(WSANO_RECOVERY)
		CASE(WSANO_DATA)
		case 0: return TEXT("WSANO_ERROR");
		default: return TEXT("WSA_Unknown");
	}
	#undef CASE
#endif
}

/*-----------------------------------------------------------------------------
	The console.
-----------------------------------------------------------------------------*/

//
// A key typed at the console, if there is one waiting, for the server
// commandlets; else 0. (Elsewhere than on Windows the console hands its
// input over by the line, after Enter.)
//
ANSICHAR ReadConsoleKey()
{
#ifdef _WIN32
	return _kbhit() ? (ANSICHAR)_getch() : 0;
#else
	pollfd Input = { 0, POLLIN, 0 };
	char Key = 0;
	if( poll( &Input, 1, 0 )==1 && read( 0, &Key, 1 )==1 )
		return Key;
	return 0;
#endif
}

/*-----------------------------------------------------------------------------
	Addresses.
-----------------------------------------------------------------------------*/

//
// Whether two socket addresses are the same.
//
UBOOL SameSocketAddress( sockaddr_in& A, sockaddr_in& B )
{
	return A.sin_addr.s_addr==B.sin_addr.s_addr
	&&	A.sin_port==B.sin_port
	&&	A.sin_family==B.sin_family;
}

//
// Split an address into its four bytes.
//
void AddressToBytes( in_addr Addr, BYTE& Ip1, BYTE& Ip2, BYTE& Ip3, BYTE& Ip4 )
{
	BYTE* Bytes = (BYTE*)&Addr.s_addr;
	Ip1 = Bytes[0];
	Ip2 = Bytes[1];
	Ip3 = Bytes[2];
	Ip4 = Bytes[3];
}

//
// Make an address from its four bytes.
//
void BytesToAddress( in_addr& Addr, BYTE Ip1, BYTE Ip2, BYTE Ip3, BYTE Ip4 )
{
	BYTE* Bytes = (BYTE*)&Addr.s_addr;
	Bytes[0] = Ip1;
	Bytes[1] = Ip2;
	Bytes[2] = Ip3;
	Bytes[3] = Ip4;
}

//
// An address as one number, in network byte order.
//
void AddressToInt( in_addr Addr, DWORD& Ip )
{
	Ip = Addr.s_addr;
}

//
// Make an address from one number, in network byte order.
//
void IntToAddress( in_addr& Addr, DWORD Ip )
{
	Addr.s_addr = Ip;
}

//
// An address in dotted form, with the port unless it's zero.
//
FString IpString( in_addr Addr, INT Port )
{
	guard(IpString);
	BYTE Ip1, Ip2, Ip3, Ip4;
	AddressToBytes( Addr, Ip1, Ip2, Ip3, Ip4 );
	FString Result = FString::Printf( TEXT("%i.%i.%i.%i"), Ip1, Ip2, Ip3, Ip4 );
	if( Port )
		Result += FString::Printf( TEXT(":%i"), Port );
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
