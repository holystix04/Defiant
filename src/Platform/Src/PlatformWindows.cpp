/*=============================================================================
	PlatformWindows.cpp: what the launcher still needs from Windows itself.

	- hInstance, the executable's module, which Core's Windows file uses;
	- the console log: standard output and the debugger.
=============================================================================*/

// The Windows headers want their default packing, not the engine's /Zp4.
#pragma pack(push, 8)
#include <windows.h>
#pragma pack(pop)
#include <stdio.h>
#include "Core.h"
#include "Platform.h"

// The executable's module (UnVcWin32.h).
extern "C" {HINSTANCE hInstance = GetModuleHandleA( NULL );}

/*-----------------------------------------------------------------------------
	The console log.
-----------------------------------------------------------------------------*/

//
// Each line as the log file has it, "Name: text", to standard output and to
// the debugger. Wine shows the debugger's (+debugstr), which is where the
// test tools read the log while the game runs, as they read the log
// window's before.
//
class FOutputDeviceConsole : public FOutputDevice
{
public:
	void Serialize( const TCHAR* Data, EName Event )
	{
		// A title was the log window's caption, not a line.
		if( Event==NAME_Title )
			return;
		TCHAR Line[1024];
		snprintf( Line, ARRAY_COUNT(Line), "%s: %s\r\n", FName::SafeString(Event), Data );
		::OutputDebugStringA( Line );
		fputs( Line, stdout );
		fflush( stdout );
	}
};

FOutputDevice* appConsoleLog()
{
	static FOutputDeviceConsole Console;
	return &Console;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
