/*=============================================================================
	Core.cpp: Core's global variables, the stand-in subsystems they point
	at until appInit replaces them, and the package itself. Being the first
	file of the package, it also emits most of the headers' inline code.
=============================================================================*/

#include "CorePrivate.h"
#include <stdio.h>
#include <math.h>

/*-----------------------------------------------------------------------------
	Stand-ins used before the real subsystems exist.
-----------------------------------------------------------------------------*/

// Any allocation before appInit sets up the real allocator is an error.
class FMallocError : public FMalloc
{
	void Called( const TCHAR* Str )
		{appErrorf( TEXT("Called %s before memory init"), Str );}
	void* Malloc( DWORD Count, const TCHAR* Tag )
		{Called(TEXT("appMalloc")); return NULL;}
	void* Realloc( void* Original, DWORD Count, const TCHAR* Tag )
		{Called(TEXT("appRealloc")); return NULL;}
	void Free( void* Original )
		{Called(TEXT("appFree"));}
	void DumpAllocs()
		{Called(TEXT("appDumpAllocs"));}
	void HeapCheck()
		{Called(TEXT("appHeapCheck"));}
	void Init()
		{Called(TEXT("FMallocError::Init"));}
	void Exit()
		{Called(TEXT("FMallocError::Exit"));}
	INT GetCurrentUsed()
		{Called(TEXT("FMallocError::GetCurrentUsed")); return 0;}
} MallocError;

// Opening a file before appInit is an error; everything else quietly fails.
class FFileManagerError : public FFileManager
{
public:
	FArchive* CreateFileReader( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
		{appErrorf(TEXT("Called FFileManagerError::CreateFileReader")); return 0;}
	FArchive* CreateFileWriter( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
		{appErrorf(TEXT("Called FFileManagerError::CreateFileWriter")); return 0;}
	INT FileSize( const TCHAR* Filename )
		{return -1;}
	UBOOL Delete( const TCHAR* Filename, UBOOL RequireExists=0, UBOOL EvenReadOnly=0 )
		{return 0;}
	UBOOL Copy( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace=1, UBOOL EvenIfReadOnly=0, UBOOL Attributes=0, void (*Progress)(FLOAT Fraction)=NULL )
		{return 0;}
	UBOOL Move( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace=1, UBOOL EvenIfReadOnly=0, UBOOL Attributes=0 )
		{return 0;}
	SQWORD GetGlobalTime( const TCHAR* Filename )
		{return 0;}
	UBOOL SetGlobalTime( const TCHAR* Filename )
		{return 0;}
	UBOOL MakeDirectory( const TCHAR* Path, UBOOL Tree=0 )
		{return 0;}
	UBOOL DeleteDirectory( const TCHAR* Path, UBOOL RequireExists=0, UBOOL Tree=0 )
		{return 0;}
	TArray<FString> FindFiles( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
		{return TArray<FString>();}
	UBOOL SetDefaultDirectory( const TCHAR* Filename )
		{return 0;}
	FString GetDefaultDirectory()
		{return TEXT("");}
	TArray<FString> FindFilesSortedByDate( const TCHAR* Filename, UBOOL Files, UBOOL Directories )
		{return TArray<FString>();}
} FileError;

// Error output before appInit: dropped.
class CORE_API FErrorOutError : public FOutputDeviceError
{
public:
	void Serialize( const TCHAR* V, EName Event )
	{}
	void HandleError()
	{}
} ErrorOutError;

// Log output before appInit: dropped.
class CORE_API FLogOutError : public FOutputDevice
{
public:
	void Serialize( const TCHAR* V, EName Event )
	{}
} LogOutError;

// Turns output into an exception carrying the text (GThrow).
class CORE_API FThrowOut : public FOutputDevice
{
public:
	void Serialize( const TCHAR* V, EName Event )
	{
		throw( V );
	}
} ThrowOut;

// Output that goes nowhere (GNull).
class CORE_API FNullOutError : public FOutputDevice
{
public:
	void Serialize( const TCHAR* V, enum EName Event )
	{}
} NullOutError;

// A saving archive that writes nothing (GDummySave).
class CORE_API FArchiveDummySave : public FArchive
{
public:
	FArchiveDummySave() { ArIsSaving = 1; }
} GArchiveDummySave;

/*-----------------------------------------------------------------------------
	Global variables.
-----------------------------------------------------------------------------*/

CORE_API FMemStack				GMem;
CORE_API FOutputDevice*			GLog=&LogOutError;
CORE_API FOutputDeviceError*	GError=&ErrorOutError;
CORE_API FOutputDevice*			GNull=&NullOutError;
CORE_API FOutputDevice*			GThrow=&ThrowOut;
CORE_API FFeedbackContext*		GWarn=NULL;
CORE_API FConfigCache*			GConfig=NULL;
CORE_API FTransactionBase*		GUndo=NULL;
CORE_API FOutputDevice*			GLogHook=NULL;
CORE_API FExec*					GExec=NULL;
CORE_API FMalloc*				GMalloc=&MallocError;
CORE_API FFileManager*			GFileManager=&FileError;
CORE_API USystem*				GSys=NULL;
CORE_API UProperty*				GProperty;
CORE_API BYTE*					GPropAddr;
CORE_API USubsystem*			GWindowManager=NULL;
CORE_API TCHAR					GErrorHist[4096]=TEXT("");

/*-----------------------------------------------------------------------------
	The global operators new and delete (UnFile.h).
-----------------------------------------------------------------------------*/

void* operator new( size_t Size )
{
	return appMalloc( (DWORD)Size, TEXT("new") );
}
void* operator new[]( size_t Size )
{
	return appMalloc( (DWORD)Size, TEXT("new") );
}
void operator delete( void* Ptr ) noexcept
{
	appFree( Ptr );
}
void operator delete[]( void* Ptr ) noexcept
{
	appFree( Ptr );
}
void operator delete( void* Ptr, size_t Size ) noexcept
{
	appFree( Ptr );
}
void operator delete[]( void* Ptr, size_t Size ) noexcept
{
	appFree( Ptr );
}
CORE_API TCHAR					GYes[64]=TEXT("Yes");
CORE_API TCHAR					GNo[64]=TEXT("No");
CORE_API TCHAR					GTrue[64]=TEXT("True");
CORE_API TCHAR					GFalse[64]=TEXT("False");
CORE_API TCHAR					GNone[64]=TEXT("None");
CORE_API DOUBLE					GSecondsPerCycle=1e-9;
CORE_API DOUBLE					GTempDouble=0.0;
CORE_API void					(*GTempFunc)(void*)=NULL;
CORE_API SQWORD					GTicks=1;
CORE_API INT					GScriptCycles;
CORE_API DWORD					GPageSize=4096;
CORE_API DWORD					GProcessorCount=1;
CORE_API DWORD					GPhysicalMemory=16384*1024;
CORE_API INT					GVideoMemory=16;
CORE_API INT					GMinVideoMemory=8;
CORE_API UBOOL					GIsLowMemory=0;
CORE_API DWORD					GUglyHackFlags=0;
CORE_API UBOOL					GIsScriptable=0;
CORE_API UBOOL					GIsEditor=0;
CORE_API UBOOL					GIsClient=0;
CORE_API UBOOL					GIsServer=0;
CORE_API UBOOL					GIsCriticalError=0;
CORE_API UBOOL					GIsStarted=0;
CORE_API UBOOL					GIsGuarded=0;
CORE_API UBOOL					GIsRunning=0;
CORE_API UBOOL					GIsSlowTask=0;
CORE_API UBOOL					GIsRequestingExit=0;
CORE_API UBOOL					GIsStrict=0;
CORE_API UBOOL					GScriptEntryTag=0;
CORE_API UBOOL					GLazyLoad=0;
CORE_API FGlobalMath			GMath;
CORE_API URenderDevice*			GRenderDevice=NULL;
CORE_API FArchive*				GDummySave=&GArchiveDummySave;
CORE_API INT					GFlicTextureMem=0;
CORE_API INT					GTextureMem=0;
CORE_API INT					GTextureMips=0;
CORE_API INT					GSoundMem=0;
CORE_API INT					GMeshMem=0;
CORE_API INT					GAnimMem=0;
CORE_API INT					GRenderMem=0;
CORE_API INT					GActorMem=0;
CORE_API INT					GObjectMem=0;
CORE_API FCoreStats				GCoreStat;

// An 8-bit build.
CORE_API UBOOL GUnicode=0;
CORE_API UBOOL GUnicodeOS=0;

// The virtual clock of a test run (UnHarness.h): while GTestClock is set,
// appSeconds returns GTestSeconds and appSystemTime a fixed date.
CORE_API UBOOL GTestClock=0;
CORE_API DOUBLE GTestSeconds=0.0;

// Object system switches set from the command line.
UBOOL GNoGC=0;
UBOOL GCheckConflicts=0;
UBOOL GExitPurge=0;

/*-----------------------------------------------------------------------------
	C runtime wrappers Core exports in build 338.
-----------------------------------------------------------------------------*/

CORE_API INT appFeof( FILE* File )
{
	return feof( File );
}
CORE_API DOUBLE appAsin( DOUBLE Value )
{
	return asin( Value );
}
CORE_API DOUBLE appAcos( DOUBLE Value )
{
	return acos( Value );
}

/*-----------------------------------------------------------------------------
	The package.
-----------------------------------------------------------------------------*/

IMPLEMENT_PACKAGE(Core);
