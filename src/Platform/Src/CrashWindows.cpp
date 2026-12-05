/*=============================================================================
	CrashWindows.cpp: crash reporting on Windows (PLAN.md M16).

	The guard macros used to catch every fault on its way out of each
	function and build a call history from the names. They are empty now;
	instead, a fault is caught where it happens, while its stack is still
	there, and written to a minidump that a debugger can open with the
	executable's PDB.

	Two hooks do it:
	- a structured exception translator on the main thread. With /EHa, the
	  C++ runtime calls it for a fault inside a try block before any stack
	  unwinds. It reports the fault and throws, as appErrorf does, so the
	  launcher's catch shows the usual error dialog;
	- the process's unhandled exception filter, for faults outside any try
	  block or on other threads. It writes the dump and lets the system end
	  the process as it would have.
=============================================================================*/

#pragma pack(push, 8)
#include <windows.h>
#include <dbghelp.h>
#pragma pack(pop)
#include <eh.h>
#include <stdio.h>
#include <string.h>
#include "Core.h"
#include "Platform.h"

// The dump goes beside the executable, named after it (DS9.dmp), and is
// replaced on the next fault, as the log is on the next run. The path is
// worked out in advance, so nothing needs to happen at fault time but the
// write.
static char GDumpPath[MAX_PATH];

/*-----------------------------------------------------------------------------
	Reporting.
-----------------------------------------------------------------------------*/

// A line describing the fault: what it was, and where, as a module and an
// offset into it, which the map or the PDB turns into a function.
static void DescribeFault( const EXCEPTION_RECORD* Record, char* Out, size_t OutSize )
{
	const char* What;
	switch( Record->ExceptionCode )
	{
		case EXCEPTION_ACCESS_VIOLATION:		What = "Access violation";				break;
		case EXCEPTION_IN_PAGE_ERROR:			What = "Page fault";					break;
		case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:	What = "Array bounds exceeded";			break;
		case EXCEPTION_DATATYPE_MISALIGNMENT:	What = "Misaligned data";				break;
		case EXCEPTION_FLT_DENORMAL_OPERAND:	What = "Floating-point denormal";		break;
		case EXCEPTION_FLT_DIVIDE_BY_ZERO:		What = "Floating-point divide by zero";	break;
		case EXCEPTION_FLT_INEXACT_RESULT:		What = "Floating-point inexact result";	break;
		case EXCEPTION_FLT_INVALID_OPERATION:	What = "Floating-point invalid operation"; break;
		case EXCEPTION_FLT_OVERFLOW:			What = "Floating-point overflow";		break;
		case EXCEPTION_FLT_STACK_CHECK:			What = "Floating-point stack check";	break;
		case EXCEPTION_FLT_UNDERFLOW:			What = "Floating-point underflow";		break;
		case EXCEPTION_ILLEGAL_INSTRUCTION:		What = "Illegal instruction";			break;
		case EXCEPTION_PRIV_INSTRUCTION:		What = "Privileged instruction";		break;
		case EXCEPTION_INT_DIVIDE_BY_ZERO:		What = "Integer divide by zero";		break;
		case EXCEPTION_INT_OVERFLOW:			What = "Integer overflow";				break;
		case EXCEPTION_STACK_OVERFLOW:			What = "Stack overflow";				break;
		default:								What = "Exception";						break;
	}

	// The module the faulting instruction is in.
	char ModuleName[MAX_PATH] = "unknown module";
	const char* ModuleBase = NULL;
	HMODULE Module = NULL;
	if( GetModuleHandleExA( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)Record->ExceptionAddress, &Module ) )
	{
		char Path[MAX_PATH];
		if( GetModuleFileNameA( Module, Path, sizeof(Path) ) )
		{
			const char* Name = strrchr( Path, '\\' );
			snprintf( ModuleName, sizeof(ModuleName), "%s", Name ? Name+1 : Path );
		}
		ModuleBase = (const char*)Module;
	}
	char Where[MAX_PATH+64];
	if( ModuleBase )
		snprintf( Where, sizeof(Where), "%s+0x%zx", ModuleName, (size_t)((const char*)Record->ExceptionAddress - ModuleBase) );
	else
		snprintf( Where, sizeof(Where), "%p", Record->ExceptionAddress );

	// For an access violation, also what was touched and how.
	if( Record->ExceptionCode==EXCEPTION_ACCESS_VIOLATION && Record->NumberParameters>=2 )
	{
		const char* How = Record->ExceptionInformation[0]==0 ? "reading" : Record->ExceptionInformation[0]==8 ? "executing" : "writing";
		snprintf( Out, OutSize, "%s %s %p at %s", What, How, (void*)Record->ExceptionInformation[1], Where );
	}
	else snprintf( Out, OutSize, "%s (0x%08lX) at %s", What, (unsigned long)Record->ExceptionCode, Where );
}

// Writes the minidump: every thread's stack, and the memory the stacks
// point into, which is usually enough to see the locals.
static UBOOL WriteDump( EXCEPTION_POINTERS* Info )
{
	if( !GDumpPath[0] )
		return 0;

	// A stack overflow leaves too little stack to write a dump with.
	if( Info->ExceptionRecord->ExceptionCode==EXCEPTION_STACK_OVERFLOW )
		return 0;

	HANDLE File = CreateFileA( GDumpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
	if( File==INVALID_HANDLE_VALUE )
		return 0;
	MINIDUMP_EXCEPTION_INFORMATION Exception;
	Exception.ThreadId          = GetCurrentThreadId();
	Exception.ExceptionPointers = Info;
	Exception.ClientPointers    = FALSE;
	MINIDUMP_TYPE Type = (MINIDUMP_TYPE)( MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo );
	BOOL Written = MiniDumpWriteDump( GetCurrentProcess(), GetCurrentProcessId(), File, Type, &Exception, NULL, NULL );
	CloseHandle( File );
	return Written!=0;
}

// Writes the dump and logs the fault; the description goes in Out. Returns
// whether the dump was written.
static UBOOL ReportFault( EXCEPTION_POINTERS* Info, char* Out, size_t OutSize )
{
	DescribeFault( Info->ExceptionRecord, Out, OutSize );
	UBOOL Dumped = WriteDump( Info );
	if( GLog )
	{
		debugf( NAME_Critical, TEXT("General protection fault: %s"), Out );
		if( Dumped )
			debugf( NAME_Critical, TEXT("Crash dump: %s"), GDumpPath );
		else
			debugf( NAME_Critical, TEXT("No crash dump could be written") );
	}
	return Dumped;
}

/*-----------------------------------------------------------------------------
	The hooks.
-----------------------------------------------------------------------------*/

//
// A fault inside a try block on the main thread. The dump and the error
// dialog's text are only taken for the first fault of an error: one while
// the engine shuts down after another error would replace them with a
// consequence. Either way, it carries on as appErrorf's throw does.
//
// Code that catches every exception and carries on (some of the render
// devices' probing does) still gets a dump and a logged fault, as the guard
// macros logged one before; the next fault replaces the dump.
//
static void __cdecl TranslateFault( unsigned int Code, EXCEPTION_POINTERS* Info )
{
	// Only errors are faults; anything else goes on as it was raised.
	if( (Code & 0xC0000000)!=0xC0000000 )
		return;

	if( !GIsCriticalError )
	{
		char Description[1024];
		UBOOL Dumped = ReportFault( Info, Description, sizeof(Description) );
		snprintf
		(
			GErrorHist, ARRAY_COUNT(GErrorHist),
			"General protection fault!\r\n\r\n%s%s%s",
			Description,
			Dumped ? "\r\n\r\nCrash dump: " : "",
			Dumped ? GDumpPath : ""
		);
	}
	else if( GLog )
	{
		char Description[1024];
		DescribeFault( Info->ExceptionRecord, Description, sizeof(Description) );
		debugf( NAME_Critical, TEXT("General protection fault while handling an error: %s"), Description );
	}
	throw 1;
}

// A fault no try block catches, on any thread.
static LONG WINAPI UnhandledFault( EXCEPTION_POINTERS* Info )
{
	// One report: two threads faulting at once would write the same file.
	static LONG Reported = 0;
	if( InterlockedExchange( &Reported, 1 )==0 )
	{
		char Description[1024];
		ReportFault( Info, Description, sizeof(Description) );
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

void appInstallCrashHandler()
{
	char Path[MAX_PATH];
	DWORD Length = GetModuleFileNameA( NULL, Path, sizeof(Path) );
	if( Length && Length<sizeof(Path) )
	{
		char* Dot = strrchr( Path, '.' );
		char* Slash = strrchr( Path, '\\' );
		if( Dot && (!Slash || Dot>Slash) )
			*Dot = 0;
		snprintf( GDumpPath, sizeof(GDumpPath), "%s.dmp", Path );
	}
	_set_se_translator( TranslateFault );
	SetUnhandledExceptionFilter( UnhandledFault );
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
