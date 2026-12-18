/*=============================================================================
	Platform.h: what the platform layer (src/Platform) gives the launcher.
=============================================================================*/

//
// Sets up crash reporting for the process, and for faults on the calling
// thread inside the launcher's guarded code (PLAN.md M16).
//
// A fault there (an access violation, a division by zero and so on) writes
// a minidump beside the executable, logs the fault, puts its description in
// GErrorHist and continues as appErrorf would, so the launcher's error
// dialog reports it. A fault anywhere else writes the dump and is left to
// the system.
//
void appInstallCrashHandler();

//
// The log's second destination, besides the log file: standard output and,
// on Windows, the debugger (OutputDebugString). The test tools read the log
// from there while the game runs (tools/smoke_test). The launcher makes it
// GLogHook.
//
FOutputDevice* appConsoleLog();

//
// Plays a movie, an AVI file of Cinepak video and PCM sound, to its end or
// until a key or a mouse button is pressed: the intro, before the engine
// starts. It has a window of its own, the whole screen if the game starts
// in one, on the display the client's Monitor setting names. Returns 0 if
// it could not be played. (Movie.cpp.)
//
UBOOL appPlayMovie( const TCHAR* Filename );

//
// Handles the window system's events: input for the viewports, focus,
// resizing, closing. The main loop calls it once a frame. A request to
// quit sets GIsRequestingExit. (The client, SDLClient.cpp.)
//
void appPumpMessages();

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
