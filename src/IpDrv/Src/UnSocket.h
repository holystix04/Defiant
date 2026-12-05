/*=============================================================================
	UnSocket.h: the sockets API under the same names on every platform.

	The driver was written against WinSock, whose calls are those of
	Berkeley sockets with a few names of its own. On Windows this includes
	WinSock 2; elsewhere it gives the Unix sockets WinSock's names, so that
	the driver's code is the same on both (phase 6 builds that side).

	Included before the engine's headers, whose macros would reach into the
	system's.
=============================================================================*/

#ifndef _INC_UNSOCKET
#define _INC_UNSOCKET

#ifdef _WIN32

// inet_addr and gethostname are deprecated in WinSock 2; they stay.
#define _WINSOCK_DEPRECATED_NO_WARNINGS
// The Windows headers want their default packing, not the engine's /Zp4.
#pragma pack(push, 8)
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma pack(pop)

// The type of a socket address's length.
typedef int SOCKLEN;

#else

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>

typedef int			SOCKET;
typedef socklen_t	SOCKLEN;
typedef struct linger	LINGER;
typedef struct timeval	TIMEVAL;

#define INVALID_SOCKET		-1
#define SOCKET_ERROR		-1
#define closesocket			close
#define ioctlsocket			ioctl
#define WSAGetLastError()	errno

// The errors the driver tests for.
#define WSAEWOULDBLOCK		EWOULDBLOCK
#define WSAENOTSOCK			ENOTSOCK

#endif

//
// Makes a socket's operations return at once. Returns whether that worked.
//
inline bool SetNonBlocking( SOCKET S )
{
#ifdef _WIN32
	u_long NoBlock = 1;
#else
	int NoBlock = 1;
#endif
	return ioctlsocket( S, FIONBIO, &NoBlock )==0;
}

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
