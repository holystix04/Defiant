/*=============================================================================
	LaunchPrivate.h: The game launcher's private header.

	DS9.exe is built from one source file, Launch.cpp, which includes this.
=============================================================================*/

// The system's memory functions, for the allocator (FMallocWindows.h).
#if _WIN32
	#include <windows.h>
#else
	#include <sys/mman.h>
	#include <unistd.h>
#endif
#include "Engine.h"
#include "UnRender.h"
#include "Platform.h"

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
