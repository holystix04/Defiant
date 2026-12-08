/*=============================================================================
	UnPlatform.cpp: Core's platform code, on SDL3 and the standard library
	(PLAN.md M11).

	Exiting, the system object, the clipboard, time, launching other
	programs, the download cache and the program's identity. The little
	that SDL and the standard library don't offer is in the platform files
	(UnWindows.cpp).
=============================================================================*/

// SDL first, so that Core's macros can't reach into its headers.
#include <SDL3/SDL.h>
#include <signal.h>
#include <stdlib.h>
#include <time.h>
#include <float.h>
#include <random>
#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	Exiting.
-----------------------------------------------------------------------------*/

// Asks the main loop to end, or ends the process at once if Force.
// (338 names this guard appForceExit.)
CORE_API void appRequestExit( UBOOL Force )
{
	guard(appForceExit);
	debugf( TEXT("appRequestExit(%i)"), Force );
	if( Force )
	{
		// Nothing is flushed: not the config, not the log.
		_Exit( 1 );
	}
	else
	{
		GIsRequestingExit = 1;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Launching other programs.
-----------------------------------------------------------------------------*/

//
// Starts a program with a command line of arguments, each split off at a
// space unless quoted, and doesn't wait for it. Returns whether it started.
//
static UBOOL StartProcess( const TCHAR* Program, const TCHAR* Parms )
{
	TArray<FString> Args;
	new(Args)FString( Program );
	FString Arg;
	while( Parms && ParseToken( Parms, Arg, 0 ) )
		new(Args)FString( Arg );

	// SDL takes UTF-8.
	TArray<char*> Argv;
	for( INT i=0; i<Args.Num(); i++ )
	{
		INT Size = Args(i).Len()*3 + 1;
		char* Utf8 = (char*)appMalloc( Size, TEXT("ProcessArg") );
		appToUtf8( *Args(i), Utf8, Size );
		Argv.AddItem( Utf8 );
	}
	Argv.AddItem( NULL );
	SDL_Process* Process = SDL_CreateProcess( (const char* const*)&Argv(0), false );
	for( INT i=0; Argv(i); i++ )
		appFree( Argv(i) );
	if( !Process )
	{
		debugf( NAME_Log, TEXT("Could not start %s: %s"), Program, SDL_GetError() );
		return 0;
	}

	// It runs on without the handle.
	SDL_DestroyProcess( Process );
	return 1;
}

/*-----------------------------------------------------------------------------
	USystem.
-----------------------------------------------------------------------------*/

// For DEBUG RECURSE: overflows the stack. The volatile local, touched after
// the call, keeps every call's frame, so that no optimizer makes a loop of it.
#ifdef _MSC_VER
#pragma warning (disable : 4717)
#else
#pragma GCC diagnostic ignored "-Winfinite-recursion"
#endif
static void Recurse()
{
	volatile INT Depth = 0;
	Recurse();
	Depth = Depth + 1;
}

USystem::USystem()
:	SavePath		( E_NoInit )
,	MP3Path			( E_NoInit )
,	CachePath		( E_NoInit )
,	CacheExt		( E_NoInit )
,	Paths			( E_NoInit )
,	DebugFilters	( E_NoInit )
,	Suppress		( E_NoInit )
{}

void USystem::StaticConstructor()
{
	guard(USystem::StaticConstructor);
	new(GetClass(),TEXT("PurgeCacheDays"),      RF_Public)UIntProperty   (CPP_PROPERTY(PurgeCacheDays    ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("SavePath"),            RF_Public)UStrProperty   (CPP_PROPERTY(SavePath          ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("MP3Path"),             RF_Public)UStrProperty   (CPP_PROPERTY(MP3Path           ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("CachePath"),           RF_Public)UStrProperty   (CPP_PROPERTY(CachePath         ), TEXT("Options"), CPF_Config );
	new(GetClass(),TEXT("CacheExt"),            RF_Public)UStrProperty   (CPP_PROPERTY(CacheExt          ), TEXT("Options"), CPF_Config );

	UArrayProperty* A = new(GetClass(),TEXT("Paths"),RF_Public)UArrayProperty( CPP_PROPERTY(Paths), TEXT("Options"), CPF_Config );
	A->Inner = new(A,TEXT("StrProperty0"),RF_Public)UStrProperty;

	UArrayProperty* D = new(GetClass(),TEXT("DebugFilters"),RF_Public)UArrayProperty( CPP_PROPERTY(DebugFilters), TEXT("Options"), CPF_Config );
	D->Inner = new(D,TEXT("StrProperty0"),RF_Public)UStrProperty;

	UArrayProperty* B = new(GetClass(),TEXT("Suppress"),RF_Public)UArrayProperty( CPP_PROPERTY(Suppress), TEXT("Options"), CPF_Config );
	B->Inner = new(B,TEXT("NameProperty0"),RF_Public)UNameProperty;
	unguard;
}

UBOOL USystem::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	if( ParseCommand(&Cmd,TEXT("MEMSTAT")) )
	{
		// SDL knows the total only; Windows' figures for what was free are
		// gone with GlobalMemoryStatus.
		Ar.Logf( TEXT("Memory total: Phys=%iK"), SDL_GetSystemRAM()*1024 );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("CONFIGHASH")) )
	{
		GConfig->Dump( Ar );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("EXIT")) || ParseCommand(&Cmd,TEXT("QUIT")) )
	{
		Ar.Log( TEXT("Closing by request") );
		appRequestExit( 0 );
		return 1;
	}
	else if( ParseCommand( &Cmd, TEXT("RELAUNCH") ) )
	{
		debugf( TEXT("Relaunch: %s"), Cmd );
		GConfig->Flush( 0 );
		StartProcess( appExecutablePath(), Cmd );
		appRequestExit( 0 );
		return 1;
	}
	else if( ParseCommand( &Cmd, TEXT("DEBUG") ) )
	{
		if( ParseCommand(&Cmd,TEXT("CRASH")) )
		{
			appErrorf( TEXT("%s"), TEXT("Unreal crashed at your request") );
			return 1;
		}
		else if( ParseCommand( &Cmd, TEXT("GPF") ) )
		{
			Ar.Log( TEXT("Unreal crashing with voluntary GPF") );
			*(volatile int*)NULL = 123;
			return 1;
		}
		else if( ParseCommand( &Cmd, TEXT("RECURSE") ) )
		{
			Ar.Logf( TEXT("Recursing") );
			Recurse();
			return 1;
		}
		else if( ParseCommand( &Cmd, TEXT("EATMEM") ) )
		{
			Ar.Log( TEXT("Eating up all available memory") );
			while( 1 )
			{
				void* Eat = appMalloc(65536,TEXT("EatMem"));
				memset( Eat, 0, 65536 );
			}
			return 1;
		}
		else return 0;
	}
	else return 0;
}

IMPLEMENT_CLASS(USystem);

/*-----------------------------------------------------------------------------
	Clipboard.
-----------------------------------------------------------------------------*/

CORE_API void appClipboardCopy( const TCHAR* Str )
{
	guard(appClipboardCopy);
	INT Size = appStrlen(Str)*3 + 1;
	char* Utf8 = (char*)appMalloc( Size, TEXT("Clipboard") );
	appToUtf8( Str, Utf8, Size );
	if( !SDL_SetClipboardText( Utf8 ) )
		debugf( NAME_Log, TEXT("Could not copy to the clipboard: %s"), SDL_GetError() );
	appFree( Utf8 );
	unguard;
}

CORE_API FString appClipboardPaste()
{
	guard(appClipboardPaste);
	FString Result;
	char* Utf8 = SDL_GetClipboardText();
	if( Utf8 )
	{
		// A character of the game's never takes more bytes than in UTF-8.
		INT Size = (INT)SDL_strlen(Utf8) + 1;
		TArray<TCHAR> Text( Size );
		appFromUtf8( Utf8, &Text(0), Size );
		Result = &Text(0);
		SDL_free( Utf8 );
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Messages.
-----------------------------------------------------------------------------*/

//
// Shows a message box and waits for it to be closed. The text is logged
// first, as a warning, so that a run without a screen (tools/smoke_test)
// sees it. A question box returns whether the answer was yes; the others
// return 1.
//
CORE_API UBOOL appMessageBox( EMessageBox Type, const TCHAR* Title, const TCHAR* Text )
{
	if( GLog )
		debugf( NAME_Warning, TEXT("Message box: %s: %s"), Title, Text );

	// SDL takes UTF-8.
	INT TitleSize = appStrlen(Title)*3 + 1, TextSize = appStrlen(Text)*3 + 1;
	char* Utf8Title = (char*)appMalloc( TitleSize, TEXT("MessageBox") );
	char* Utf8Text  = (char*)appMalloc( TextSize,  TEXT("MessageBox") );
	appToUtf8( Title, Utf8Title, TitleSize );
	appToUtf8( Text,  Utf8Text,  TextSize  );

	UBOOL Result = 1;
	if( Type==MESSAGEBOX_YesNo )
	{
		// Yes is the default and No the escape, as Windows' were.
		char Yes[64], No[64];
		appToUtf8( GConfig ? LocalizeGeneral("Yes",TEXT("Core")) : TEXT("Yes"), Yes, sizeof(Yes) );
		appToUtf8( GConfig ? LocalizeGeneral("No", TEXT("Core")) : TEXT("No"),  No,  sizeof(No)  );
		SDL_MessageBoxButtonData Buttons[2];
		SDL_zero( Buttons );
		Buttons[0].flags    = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
		Buttons[0].buttonID = 1;
		Buttons[0].text     = Yes;
		Buttons[1].flags    = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
		Buttons[1].buttonID = 0;
		Buttons[1].text     = No;
		SDL_MessageBoxData Data;
		SDL_zero( Data );
		Data.flags      = SDL_MESSAGEBOX_INFORMATION;
		Data.title      = Utf8Title;
		Data.message    = Utf8Text;
		Data.numbuttons = 2;
		Data.buttons    = Buttons;
		int Button = 0;
		Result = SDL_ShowMessageBox( &Data, &Button ) && Button==1;
	}
	else
	{
		SDL_ShowSimpleMessageBox( Type==MESSAGEBOX_Error ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, Utf8Title, Utf8Text, NULL );
	}
	appFree( Utf8Title );
	appFree( Utf8Text );
	return Result;
}

CORE_API void appDebugMessagef( const TCHAR* Fmt, ... )
{
	TCHAR TempStr[4096]=TEXT("");
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), Fmt );
	guard(appDebugMessagef);
	appMessageBox( MESSAGEBOX_Info, TEXT("appDebugMessagef"), TempStr );
	unguard;
}

/*-----------------------------------------------------------------------------
	Time.
-----------------------------------------------------------------------------*/

CORE_API void appSleep( FLOAT Seconds )
{
	guard(appSleep);
	// To the microsecond, so that a frame rate limit keeps to its rate.
	if( Seconds>0.f )
		SDL_DelayPrecise( (Uint64)(Seconds * 1000000000.0) );
	unguard;
}

CORE_API void appSystemTime( INT& Year, INT& Month, INT& DayOfWeek, INT& Day, INT& Hour, INT& Min, INT& Sec, INT& MSec )
{
	guard(appSystemTime);
	if( GTestClock )
	{
		// A test run: a fixed date, with the virtual clock as the time of day.
		INT Millis = (INT)(GTestSeconds * 1000.0) % (24*60*60*1000);
		Year		= 2002;
		Month		= 11;
		DayOfWeek	= 5;
		Day			= 1;
		Hour		= Millis / (60*60*1000);
		Min			= Millis / (60*1000) % 60;
		Sec			= Millis / 1000 % 60;
		MSec		= Millis % 1000;
		return;
	}

	// The local time. The day of the week counts from Sunday, 0, and the
	// month from January, 1, as Windows' did.
	SDL_Time Now = 0;
	SDL_DateTime Date;
	SDL_zero( Date );
	if( !SDL_GetCurrentTime( &Now ) || !SDL_TimeToDateTime( Now, &Date, true ) )
		SDL_TimeToDateTime( 0, &Date, false );
	Year		= Date.year;
	Month		= Date.month;
	DayOfWeek	= Date.day_of_week;
	Day			= Date.day;
	Hour		= Date.hour;
	Min			= Date.minute;
	Sec			= Date.second;
	MSec		= Date.nanosecond / 1000000;
	unguard;
}

/*-----------------------------------------------------------------------------
	Launching.
-----------------------------------------------------------------------------*/

// Opens a URL with its program, returning at once. (The game passes no
// parameters; SDL can't.)
CORE_API void appLaunchURL( const TCHAR* URL, const TCHAR* Parms, FString* Error )
{
	guard(appLaunchURL);
	debugf( NAME_Log, TEXT("LaunchURL %s %s"), URL, Parms?Parms:TEXT("") );
	INT Size = appStrlen(URL)*3 + 1;
	char* Utf8 = (char*)appMalloc( Size, TEXT("LaunchURL") );
	UBOOL Opened = SDL_OpenURL( appToUtf8(URL,Utf8,Size) );
	appFree( Utf8 );
	if( Error )
		*Error = Opened ? TEXT("") : LocalizeError("UrlFailed");
	unguard;
}

CORE_API void appCreateProc( const TCHAR* URL, const TCHAR* Parms )
{
	guard(appCreateProc);
	debugf( NAME_Log, TEXT("CreateProc %s %s"), URL, Parms );
	StartProcess( URL, Parms );
	unguard;
}

/*-----------------------------------------------------------------------------
	The download cache.
-----------------------------------------------------------------------------*/

// How many whole days ago a file was last written; 0 if there is no such
// file.
static INT GetFileAgeDays( const TCHAR* Filename )
{
	guard(GetFileAgeDays);
	char Utf8[1024];
	SDL_PathInfo Info;
	SDL_Time Now;
	if( SDL_GetPathInfo( appToUtf8(Filename,Utf8,sizeof(Utf8)), &Info ) && SDL_GetCurrentTime( &Now ) )
		return (INT)((Now - Info.modify_time) / (SDL_NS_PER_SECOND * 60 * 60 * 24));
	return 0;
	unguard;
}

// Deletes temporary files, and cached ones older than PurgeCacheDays.
CORE_API void appCleanFileCache()
{
	guard(appCleanFileCache);

	guard(DeleteTemps);
	FString Temp = FString::Printf( TEXT("%s") PATH_SEPARATOR TEXT("*.tmp"), *GSys->CachePath );
	TArray<FString> Found = GFileManager->FindFiles( *Temp, 1, 0 );
	for( INT i=0; i<Found.Num(); i++ )
	{
		Temp = FString::Printf( TEXT("%s") PATH_SEPARATOR TEXT("%s"), *GSys->CachePath, *Found(i) );
		debugf( TEXT("Deleting temporary file: %s"), *Temp );
		GFileManager->Delete( *Temp );
	}
	unguard;

	guard(DeleteExpired);
	TArray<FString> Found = GFileManager->FindFiles( *(GSys->CachePath * TEXT("*") + GSys->CacheExt), 1, 0 );
	if( GSys->PurgeCacheDays )
	{
		for( INT i=0; i<Found.Num(); i++ )
		{
			FString Temp = FString::Printf( TEXT("%s") PATH_SEPARATOR TEXT("%s"), *GSys->CachePath, *Found(i) );
			INT DiffDays = GetFileAgeDays( *Temp );
			if( DiffDays > GSys->PurgeCacheDays )
			{
				debugf( TEXT("Purging outdated file from cache: %s (%i days old)"), *Temp, DiffDays );
				GFileManager->Delete( *Temp );
			}
		}
	}
	unguard;

	unguard;
}

/*-----------------------------------------------------------------------------
	Identity.
-----------------------------------------------------------------------------*/

// A new random GUID. (Windows' CoCreateGuid also set version bits, which
// nothing here reads.)
CORE_API FGuid appCreateGuid()
{
	guard(appCreateGuid);
	std::random_device Random;
	FGuid Result;
	Result.A = Random();
	Result.B = Random();
	Result.C = Random();
	Result.D = Random();
	return Result;
	unguard;
}

// The directory the program was started from, with its separator.
CORE_API const TCHAR* appBaseDir()
{
	guard(appBaseDir);
	static TCHAR Result[1024]=TEXT("");
	if( !Result[0] )
	{
		const char* Base = SDL_GetBasePath();
		if( Base )
			appFromUtf8( Base, Result, ARRAY_COUNT(Result) );
	}
	return Result;
	unguard;
}

// The program's base name ("Unreal" for the editors).
CORE_API const TCHAR* appPackage()
{
	guard(appPackage);
	static TCHAR Result[256]=TEXT("");
	if( !Result[0] )
	{
		TCHAR Tmp[1024], *End=Tmp;
		appStrncpy( Tmp, appExecutablePath(), ARRAY_COUNT(Tmp) );
		while( appStrchr(End,'\\') )
			End = appStrchr(End,'\\')+1;
		while( appStrchr(End,'/') )
			End = appStrchr(End,'/')+1;
		if( appStrchr(End,'.') )
			*appStrchr(End,'.') = 0;
		const TCHAR* Name = End;
		if( appStricmp(End,TEXT("UnrealEd"))==0 || appStricmp(End,TEXT("NewEd"))==0 )
			Name = TEXT("Unreal");
		appStrncpy( Result, Name, ARRAY_COUNT(Result) );
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Starting up and shutting down.
-----------------------------------------------------------------------------*/

// Ctrl+C asks to exit; a second one ends the program. (On Windows the
// handler runs on a thread of its own, so it only sets the flag.)
static void CtrlCHandler( int Signal )
{
	if( !GIsRequestingExit )
	{
		GIsRequestingExit = 1;
		signal( SIGINT, CtrlCHandler );
	}
	else
	{
		_Exit( 1 );
	}
}

//
// SDL's own messages, which are errors unless SDL_LOGGING asks for more, go
// in the log too.
//
static void SDLCALL SDLLogOutput( void* User, int Category, SDL_LogPriority Priority, const char* Message )
{
	static const TCHAR* Priorities[] = { TEXT("?"), TEXT("trace"), TEXT("verbose"), TEXT("debug"), TEXT("info"), TEXT("warning"), TEXT("error"), TEXT("critical") };
	TCHAR Text[1024];
	appFromUtf8( Message ? Message : "", Text, ARRAY_COUNT(Text) );
	debugf( NAME_Log, TEXT("SDL %s: %s"), Priorities[ Clamp( (INT)Priority, 0, (INT)ARRAY_COUNT(Priorities)-1 ) ], Text );
}

void appPlatformInit()
{
	guard(appPlatformInit);
	SDL_SetLogOutputFunction( SDLLogOutput, NULL );

	GSys = new USystem;
	GSys->AddToRoot();
	for( INT i=0; i<GSys->Suppress.Num(); i++ )
		GSys->Suppress(i).SetFlags( RF_Suppress );

	signal( SIGINT, CtrlCHandler );
	appSRand( (DWORD)time( NULL ) );

	debugf( NAME_Init, TEXT("Computer: %s"), appComputerName() );
	debugf( NAME_Init, TEXT("User: %s"), appUserName() );

	// The memory, at most 2 GB as a 32-bit Windows program was told; the
	// log has the true amount as well.
	INT MegaBytes = Clamp( SDL_GetSystemRAM(), 16, 2047 );
	GPhysicalMemory = (DWORD)MegaBytes * 1024 * 1024;
	debugf( NAME_Init, TEXT("Memory total: Phys=%iK"), MegaBytes*1024 );
	debugf( NAME_Init, TEXT("Memory: %i MB in the system"), SDL_GetSystemRAM() );

	// Build 338: machines with 65 MB or less (or -lowmem) run in low-memory mode.
	if( GPhysicalMemory<=0x4100000 || ParseParam(appCmdLine(),TEXT("lowmem")) )
		GIsLowMemory = 1;
	else
		GIsLowMemory = 0;
	debugf( TEXT("Memory System: %s"), GIsLowMemory ? TEXT("Low") : TEXT("High") );

	GProcessorCount = Max( SDL_GetNumLogicalCPUCores(), 1 );
	debugf( NAME_Init, TEXT("Processors=%i"), GProcessorCount );
	unguard;
}

void appPlatformPreExit()
{
	guard(appPlatformPreExit);
	unguard;
}

void appPlatformExit()
{
	SDL_SetLogOutputFunction( SDL_GetDefaultLogOutputFunction(), NULL );
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
