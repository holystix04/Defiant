/*=============================================================================
	CrashUnix.cpp: crash reporting on Linux (PLAN.md M16).

	The counterpart of CrashWindows.cpp. A fault (a segmentation fault, a
	bus error, an illegal instruction, a floating-point trap, an abort) is
	caught by a signal handler, on a stack of its own so that a stack
	overflow can be reported too, while the faulting stack is still there.
	The handler logs what the fault was, where, and a backtrace whose frames
	name their functions (the executable exports its symbols, -rdynamic),
	with each frame's offset into its module for addr2line.

	Then, for a fault on the main thread inside the launcher's guarded code,
	it puts the description in GErrorHist and ends as the launcher does
	after appErrorf: the error dialog, the log closed, exit status 1.
	Windows throws out of the fault into the launcher's catch; that can't be
	done from a signal handler, so the handler does what the catch would.
	A fault anywhere else goes on to the system's default action, a core
	dump, once it is reported.
=============================================================================*/

// The system's headers first, so that Core's macros can't reach into them.
#include <cxxabi.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#include "Core.h"
#include "Platform.h"

// The signals that mean a fault, and their names.
static const struct { int Signal; const char* Name; } GFaults[] =
{
	{ SIGSEGV, "Segmentation fault" },
	{ SIGBUS,  "Bus error"          },
	{ SIGILL,  "Illegal instruction" },
	{ SIGFPE,  "Floating-point exception" },
	{ SIGABRT, "Abort" },
};

// The thread that runs the launcher, whose guarded code ends with the error
// dialog.
static pthread_t GMainThread;

// The stack the handler runs on.
static char GSignalStack[64*1024];

/*-----------------------------------------------------------------------------
	Reporting.
-----------------------------------------------------------------------------*/

// A frame's address as its function and its place: "Name+0x12 (DS9+0x1234)",
// the second part what addr2line takes.
static void DescribeAddress( void* Address, char* Out, size_t OutSize )
{
	Dl_info Info;
	if( !dladdr( Address, &Info ) || !Info.dli_fname )
	{
		snprintf( Out, OutSize, "%p", Address );
		return;
	}
	const char* Module = strrchr( Info.dli_fname, '/' );
	Module = Module ? Module+1 : Info.dli_fname;
	size_t ModuleOffset = (size_t)((char*)Address - (char*)Info.dli_fbase);
	if( Info.dli_sname )
	{
		int Status = -1;
		char* Demangled = abi::__cxa_demangle( Info.dli_sname, NULL, NULL, &Status );
		snprintf( Out, OutSize, "%s+0x%zx (%s+0x%zx)", Status==0 && Demangled ? Demangled : Info.dli_sname,
			(size_t)((char*)Address - (char*)Info.dli_saddr), Module, ModuleOffset );
		free( Demangled );
	}
	else snprintf( Out, OutSize, "%s+0x%zx", Module, ModuleOffset );
}

// A line describing the fault: what it was, what it touched, and where.
static void DescribeFault( int Signal, const siginfo_t* Info, void* Where, char* Out, size_t OutSize )
{
	const char* What = "Signal";
	for( size_t i=0; i<ARRAY_COUNT(GFaults); i++ )
		if( GFaults[i].Signal==Signal )
			What = GFaults[i].Name;
	char Place[512];
	DescribeAddress( Where, Place, sizeof(Place) );
	if( Signal==SIGSEGV || Signal==SIGBUS )
		snprintf( Out, OutSize, "%s at address %p, in %s", What, Info->si_addr, Place );
	else
		snprintf( Out, OutSize, "%s (signal %i, code %i) in %s", What, Signal, Info->si_code, Place );
}

// Logs a line to the log and to standard error.
static void Report( const char* Line )
{
	fprintf( stderr, "%s\n", Line );
	if( GLog )
		debugf( NAME_Critical, TEXT("%s"), Line );
}

static void HandleFault( int Signal, siginfo_t* Info, void* Context )
{
	// The faulting instruction: the first frame of the backtrace.
	void* Where = Info->si_addr;
#if defined(__x86_64__)
	Where = (void*)((ucontext_t*)Context)->uc_mcontext.gregs[REG_RIP];
#endif

	// One report: two threads faulting at once would interleave them, and a
	// fault while reporting would never end.
	static volatile sig_atomic_t Reporting = 0;
	if( Reporting )
	{
		signal( Signal, SIG_DFL );
		return;
	}
	Reporting = 1;

	char Description[1024];
	DescribeFault( Signal, Info, Where, Description, sizeof(Description) );
	char Line[1100];
	snprintf( Line, sizeof(Line), "%s: %s", GIsCriticalError ? "General protection fault while handling an error" : "General protection fault", Description );
	Report( Line );

	// The backtrace, from the handler's caller up; the frames before the
	// faulting one are the signal's own.
	void* Frames[64];
	int Count = backtrace( Frames, ARRAY_COUNT(Frames) );
	int First = 0;
	for( int i=0; i<Count; i++ )
		if( Frames[i]==Where )
			First = i;
	Report( "Backtrace:" );
	char Detail[1024];
	if( First==0 )
	{
		DescribeAddress( Where, Detail, sizeof(Detail) );
		snprintf( Line, sizeof(Line), "  %s", Detail );
		Report( Line );
	}
	for( int i=First; i<Count; i++ )
	{
		// A return address is one past its call: the call is what the
		// frame was doing.
		DescribeAddress( i==First ? Frames[i] : (char*)Frames[i]-1, Detail, sizeof(Detail) );
		snprintf( Line, sizeof(Line), "  %s", Detail );
		Report( Line );
	}

	if( pthread_equal( pthread_self(), GMainThread ) && GIsGuarded && !GIsCriticalError && GError )
	{
		// The launcher's catch: the error dialog, then the end.
		snprintf( GErrorHist, ARRAY_COUNT(GErrorHist), "General protection fault!\n\n%s", Description );
		GError->HandleError();
		appExit();
		_exit( 1 );
	}

	// The system's own action, once the handler returns: the fault happens
	// again, without the handler (SA_RESETHAND).
}

void appInstallCrashHandler()
{
	GMainThread = pthread_self();

	stack_t Stack;
	Stack.ss_sp    = GSignalStack;
	Stack.ss_size  = sizeof(GSignalStack);
	Stack.ss_flags = 0;
	sigaltstack( &Stack, NULL );

	// backtrace() loads libgcc the first time; do it now, not in a fault.
	void* Warm[1];
	backtrace( Warm, 1 );

	struct sigaction Action;
	memset( &Action, 0, sizeof(Action) );
	Action.sa_sigaction = HandleFault;
	Action.sa_flags     = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND | SA_NODEFER;
	sigemptyset( &Action.sa_mask );
	for( size_t i=0; i<ARRAY_COUNT(GFaults); i++ )
		sigaction( GFaults[i].Signal, &Action, NULL );
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
