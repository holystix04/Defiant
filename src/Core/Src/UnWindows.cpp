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

// Logs the version of Windows, and Wine's if it runs on Wine, and the
// processor's name.
void appPlatformPreInit()
{
	guard(appPlatformPreInit);
	OSVERSIONINFOA Version;
	Version.dwOSVersionInfoSize = sizeof(Version);
#pragma warning(suppress : 4996)
	GetVersionExA( &Version );

	// GetVersionEx gives a program without a manifest that names Windows
	// 10 the version of Windows 8 (6.2, build 9200); ntdll's RtlGetVersion
	// gives the true one.
	typedef LONG (WINAPI* FRtlGetVersion)( OSVERSIONINFOW* );
	HMODULE Ntdll = GetModuleHandleA( "ntdll.dll" );
	FRtlGetVersion RtlGetVersion = Ntdll ? (FRtlGetVersion)(void*)GetProcAddress( Ntdll, "RtlGetVersion" ) : NULL;
	OSVERSIONINFOW True;
	True.dwOSVersionInfoSize = sizeof(True);
	if( RtlGetVersion && RtlGetVersion( &True )==0 )
	{
		Version.dwMajorVersion	= True.dwMajorVersion;
		Version.dwMinorVersion	= True.dwMinorVersion;
		Version.dwBuildNumber	= True.dwBuildNumber;
	}
	if( Version.dwPlatformId==VER_PLATFORM_WIN32_NT )
	{
		debugf( NAME_Init, TEXT("Detected: Microsoft Windows NT %u.%u (Build: %u)"), Version.dwMajorVersion, Version.dwMinorVersion, Version.dwBuildNumber );
		GUnicodeOS = 1;
	}
	else debugf( NAME_Init, TEXT("Detected: Windows %u.%u (Build: %u)"), Version.dwMajorVersion, Version.dwMinorVersion, Version.dwBuildNumber );

	// Wine says so through an export of its ntdll.
	typedef const char* (CDECL* FWineGetVersion)();
	FWineGetVersion WineGetVersion = Ntdll ? (FWineGetVersion)(void*)GetProcAddress( Ntdll, "wine_get_version" ) : NULL;
	if( WineGetVersion )
		debugf( NAME_Init, TEXT("Detected: Wine %s"), WineGetVersion() );

	// The processor, as Windows names it.
	char Cpu[256];
	DWORD Size = sizeof(Cpu);
	if( RegGetValueA( HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString", RRF_RT_REG_SZ, NULL, Cpu, &Size )==ERROR_SUCCESS )
		debugf( NAME_Init, TEXT("CPU: %s"), Cpu );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
