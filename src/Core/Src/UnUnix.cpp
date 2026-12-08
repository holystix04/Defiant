/*=============================================================================
	UnUnix.cpp: Core's Unix platform file (PLAN.md M11).

	The counterpart of UnWindows.cpp: what the portable platform code
	(UnPlatform.cpp) can't get from SDL or the standard library, here from
	POSIX and Linux. The program's own path, the computer's and the user's
	names and the system's version.
=============================================================================*/

// The system's headers first, so that Core's macros can't reach into them.
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>
#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	Identity.
-----------------------------------------------------------------------------*/

// The full path of the running program.
const TCHAR* appExecutablePath()
{
	guard(appExecutablePath);
	static TCHAR Result[1024]=TEXT("");
	if( !Result[0] )
	{
		char Utf8[PATH_MAX];
		ssize_t Length = readlink( "/proc/self/exe", Utf8, sizeof(Utf8)-1 );
		if( Length>0 )
		{
			Utf8[Length] = 0;
			appFromUtf8( Utf8, Result, ARRAY_COUNT(Result) );
		}
	}
	return Result;
	unguard;
}

// Keeps only the letters and digits of a name.
static void KeepAlnum( TCHAR* Name )
{
	TCHAR* d = Name;
	for( TCHAR* c=Name; *c!=0; c++ )
		if( appIsAlnum(*c) )
			*d++ = *c;
	*d = 0;
}

CORE_API const TCHAR* appComputerName()
{
	guard(appComputerName);
	static TCHAR Result[256]=TEXT("");
	if( !Result[0] )
	{
		char Name[256];
		if( gethostname( Name, sizeof(Name) )==0 )
		{
			Name[sizeof(Name)-1] = 0;
			appFromUtf8( Name, Result, ARRAY_COUNT(Result) );
		}
		KeepAlnum( Result );
	}
	return Result;
	unguard;
}

CORE_API const TCHAR* appUserName()
{
	guard(appUserName);
	static TCHAR Result[256]=TEXT("");
	if( !Result[0] )
	{
		const passwd* User = getpwuid( geteuid() );
		const char* Name = User && User->pw_name ? User->pw_name : getenv("USER");
		if( Name )
			appFromUtf8( Name, Result, ARRAY_COUNT(Result) );
		KeepAlnum( Result );
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting up.
-----------------------------------------------------------------------------*/

// Logs the system's name and version, and the processor's name.
void appPlatformPreInit()
{
	guard(appPlatformPreInit);
	utsname Name;
	if( uname( &Name )==0 )
		debugf( NAME_Init, TEXT("Detected: %s %s (%s)"), Name.sysname, Name.release, Name.machine );
	if( FILE* CpuInfo = fopen( "/proc/cpuinfo", "r" ) )
	{
		char Line[512];
		while( fgets( Line, sizeof(Line), CpuInfo ) )
		{
			char* Colon = strchr( Line, ':' );
			if( strncmp( Line, "model name", 10 )==0 && Colon )
			{
				char* Value = Colon + 1;
				while( *Value==' ' )
					Value++;
				Value[strcspn( Value, "\r\n" )] = 0;
				debugf( NAME_Init, TEXT("CPU: %s"), Value );
				break;
			}
		}
		fclose( CpuInfo );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
