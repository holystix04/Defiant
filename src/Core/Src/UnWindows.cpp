/*=============================================================================
	UnWindows.cpp: Core's Windows platform file.

	What the portable platform code (UnPlatform.cpp) can't get from SDL or
	the standard library: the program's own path, the computer's and the
	user's names and the Windows version.
	Phase 6 adds the Unix counterpart.
=============================================================================*/

// The Windows headers want their default packing, not the engine's /Zp4.
#pragma pack(push, 8)
#include <windows.h>
#pragma pack(pop)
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
		WCHAR Wide[1024];
		char Utf8[3*ARRAY_COUNT(Wide)];
		DWORD Length = GetModuleFileNameW( NULL, Wide, ARRAY_COUNT(Wide) );
		if( Length && Length<ARRAY_COUNT(Wide) && WideCharToMultiByte( CP_UTF8, 0, Wide, -1, Utf8, sizeof(Utf8), NULL, NULL ) )
			appFromUtf8( Utf8, Result, ARRAY_COUNT(Result) );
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
		DWORD Size=ARRAY_COUNT(Result);
		GetComputerNameA( Result, &Size );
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
		DWORD Size=ARRAY_COUNT(Result);
		GetUserNameA( Result, &Size );
		KeepAlnum( Result );
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting up.
-----------------------------------------------------------------------------*/

// Logs the version of Windows.
void appPlatformPreInit()
{
	guard(appPlatformPreInit);
	OSVERSIONINFOA Version;
	Version.dwOSVersionInfoSize = sizeof(Version);
#pragma warning(suppress : 4996)
	GetVersionExA( &Version );
	if( Version.dwPlatformId==VER_PLATFORM_WIN32_NT )
	{
		debugf( NAME_Init, TEXT("Detected: Microsoft Windows NT %u.%u (Build: %u)"), Version.dwMajorVersion, Version.dwMinorVersion, Version.dwBuildNumber );
		GUnicodeOS = 1;
	}
	else debugf( NAME_Init, TEXT("Detected: Windows %u.%u (Build: %u)"), Version.dwMajorVersion, Version.dwMinorVersion, Version.dwBuildNumber );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
