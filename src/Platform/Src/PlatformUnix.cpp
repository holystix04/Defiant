/*=============================================================================
	PlatformUnix.cpp: what the launcher needs from Unix itself, the
	counterpart of PlatformWindows.cpp.

	- hInstance, which nothing on Unix uses;
	- the console log: standard output.
=============================================================================*/

#include <stdio.h>
#include "Core.h"
#include "Platform.h"

// The executable's module (UnGnuG.h): Windows' alone.
extern "C" {HINSTANCE hInstance = NULL;}

/*-----------------------------------------------------------------------------
	The console log.
-----------------------------------------------------------------------------*/

//
// Each line as the log file has it, "Name: text", to standard output, which
// is where the test tools read the log while the game runs.
//
class FOutputDeviceConsole : public FOutputDevice
{
public:
	void Serialize( const TCHAR* Data, EName Event )
	{
		// A title was the log window's caption, not a line.
		if( Event==NAME_Title )
			return;
		fprintf( stdout, "%s: %s\n", FName::SafeString(Event), Data );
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
