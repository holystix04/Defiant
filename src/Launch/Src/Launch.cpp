/*=============================================================================
	Launch.cpp: The game launcher, DS9.exe.

	Build 338's launcher with The Collective's intro movie, on SDL's main
	(PLAN.md M11). What was Windows-only went with Window.dll: the log
	window (the log goes to a file and to standard output), the splash
	screen, the first-run and safe-mode wizards (the settings are in the ini
	and on the command line), the hand-over to a running copy, and
	DirectDraw's video memory detection, which only the wizard used. (The
	Collective's CD check went earlier: M30.)
=============================================================================*/

// SDL's main first, so that Core's macros can't reach into its headers. It
// is the program's entry point on every platform (WinMain on Windows).
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL.h>
#include "LaunchPrivate.h"
#include "SDLDrv.h"
#include "Install.h"
#include <stdio.h>

/*-----------------------------------------------------------------------------
	Global variables.
-----------------------------------------------------------------------------*/

extern "C" {TCHAR GPackage[64]=TEXT("Launch");}

/*-----------------------------------------------------------------------------
	The engine's subsystems.
-----------------------------------------------------------------------------*/

// Memory allocators: the C runtime's when memory is short, else Unreal's own.
#include "FMallocAnsi.h"
FMallocAnsi AnsiMalloc;
#include "FMallocWindows.h"
FMallocWindows Malloc;

// Log file.
#include "FOutputDeviceFile.h"
FOutputDeviceFile Log;

// Error handler: a message box.
#include "FOutputDeviceDialogError.h"
FOutputDeviceDialogError Error;

// Feedback: message boxes.
#include "FFeedbackContextDialog.h"
FFeedbackContextDialog Warn;

// File manager.
#include "FFileManagerStd.h"
FFileManagerStd FileManager;

// Config.
#include "FConfigCacheIni.h"

/*-----------------------------------------------------------------------------
	The command line.
-----------------------------------------------------------------------------*/

//
// The command line as one string, as the engine parses it: the program's
// name, then the arguments, each quoted if it has a space, in the game's
// encoding.
//
static const TCHAR* MakeCommandLine( int argc, char* argv[] )
{
	static TCHAR CmdLine[4096];
	CmdLine[0] = 0;
	for( int i=0; i<argc; i++ )
	{
		TCHAR Arg[1024];
		appFromUtf8( argv[i], Arg, ARRAY_COUNT(Arg) );
		UBOOL Quote = appStrchr(Arg,' ')!=NULL || i==0;
		if( i>0 )
			appStrncat( CmdLine, TEXT(" "), ARRAY_COUNT(CmdLine) );
		if( Quote )
			appStrncat( CmdLine, TEXT("\""), ARRAY_COUNT(CmdLine) );
		appStrncat( CmdLine, Arg, ARRAY_COUNT(CmdLine) );
		if( Quote )
			appStrncat( CmdLine, TEXT("\""), ARRAY_COUNT(CmdLine) );
	}
	return CmdLine;
}

/*-----------------------------------------------------------------------------
	Startup and shutdown.
-----------------------------------------------------------------------------*/

//
// The video options' Change button (UMenu's video page) restarts the game
// with -changevideo, for which the retail launcher showed its device
// wizard. This asks which of the game's render devices to use, and puts
// the answer in the ini; Cancel keeps the one there.
//
static FString DeviceCaption( const FString& Device )
{
	// What the options menu calls a device: its class's ClassCaption.
	INT Dot = Device.InStr( TEXT(".") );
	if( Dot<0 )
		return Device;
	return Localize( *Device.Mid(Dot+1), TEXT("ClassCaption"), *Device.Left(Dot) );
}
static void ChooseRenderDevice()
{
	guard(ChooseRenderDevice);
	FString Current = GConfig->GetStr( TEXT("Engine.Engine"), TEXT("GameRenderDevice") );
	SDL_MessageBoxButtonData Buttons[ARRAY_COUNT(GHardwareRenderDevices)+1];
	FString Captions[ARRAY_COUNT(GHardwareRenderDevices)];
	INT NumButtons = 0;
	for( INT i=0; i<ARRAY_COUNT(GHardwareRenderDevices); i++ )
	{
		Captions[i] = DeviceCaption( GHardwareRenderDevices[i] );
		SDL_MessageBoxButtonData& Button = Buttons[NumButtons++];
		Button.flags	= appStricmp(*Current,GHardwareRenderDevices[i])==0 ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0;
		Button.buttonID	= i;
		Button.text		= *Captions[i];
	}
	SDL_MessageBoxButtonData& Cancel = Buttons[NumButtons++];
	Cancel.flags	= SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
	Cancel.buttonID	= INDEX_NONE;
	Cancel.text		= "Cancel";

	FString Message = FString::Printf( TEXT("Which graphics driver should the game draw with? It uses %s now."), *DeviceCaption(Current) );
	SDL_MessageBoxData Data;
	appMemzero( &Data, sizeof(Data) );
	Data.flags		= SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
	Data.title		= "Video Driver";
	Data.message	= *Message;
	Data.numbuttons	= NumButtons;
	Data.buttons	= Buttons;
	int Chosen = INDEX_NONE;
	if( !SDL_ShowMessageBox( &Data, &Chosen ) )
		debugf( NAME_Init, TEXT("Can't ask for the render device: %s"), SDL_GetError() );
	else if( Chosen>=0 && Chosen<ARRAY_COUNT(GHardwareRenderDevices) )
	{
		debugf( NAME_Init, TEXT("Render device chosen: %s"), GHardwareRenderDevices[Chosen] );
		GConfig->SetString( TEXT("Engine.Engine"), TEXT("GameRenderDevice"), GHardwareRenderDevices[Chosen] );
		GConfig->SetString( TEXT("Engine.Engine"), TEXT("WindowedRenderDevice"), GHardwareRenderDevices[Chosen] );
	}
	unguard;
}

//
// Makes the game engine.
//
static UEngine* InitEngine()
{
	guard(InitEngine);
	FTime LoadTime = appSeconds();

	// The file that says the game is running is still there if the last
	// run crashed or was killed.
	if( GFileManager->FileSize(TEXT("Running.ini"))>=0 )
		debugf( NAME_Init, TEXT("The last run didn't exit cleanly (Running.ini is still there)") );

	// The first run of a version before 220: name the saved games.
	INT FirstRun=0;
	GConfig->GetInt( TEXT("FirstRun"), TEXT("FirstRun"), FirstRun );
	if( ParseParam(appCmdLine(),TEXT("FirstRun")) )
		FirstRun=0;
	if( FirstRun<220 )
	{
		TArray<FString> Saves = GFileManager->FindFiles( TEXT("..\\Save\\*.usa"), 1, 0 );
		for( TArray<FString>::TIterator It(Saves); It; ++It )
		{
			INT Pos = appAtoi(**It+4);
			FString Section = TEXT("UnrealShare.UnrealSlotMenu");
			FString Key     = FString::Printf(TEXT("SlotNames[%i]"),Pos);
			if( appStricmp(GConfig->GetStr(*Section,*Key,TEXT("user")),TEXT(""))==0 )
				GConfig->SetString(*Section,*Key,TEXT("Saved game"),TEXT("user"));
		}
	}

	// The render devices: D3D12Drv on Windows and VulkanDrv draw, and
	// NullDrv draws nothing. The retail ini names the devices that went
	// (software by default, or the one the first-run wizard chose), and an
	// ini from Windows may name D3D12Drv on Linux; those become the
	// platform's default, D3D12Drv on Windows and VulkanDrv elsewhere.
	if( !GIsEditor && GIsClient )
	{
		static const TCHAR* Keys[] = { TEXT("GameRenderDevice"), TEXT("WindowedRenderDevice") };
		for( INT i=0; i<ARRAY_COUNT(Keys); i++ )
		{
			FString Device = GConfig->GetStr( TEXT("Engine.Engine"), Keys[i] );
			UBOOL Known = appStricmp(*Device,TEXT("NullDrv.NullRenderDevice"))==0;
			for( INT j=0; j<ARRAY_COUNT(GHardwareRenderDevices); j++ )
				Known = Known || appStricmp(*Device,GHardwareRenderDevices[j])==0;
			if( !Known )
			{
				debugf( NAME_Init, TEXT("%s: %s in place of %s"), Keys[i], GHardwareRenderDevices[0], *Device );
				GConfig->SetString( TEXT("Engine.Engine"), Keys[i], GHardwareRenderDevices[0] );
			}
		}
		if( ParseParam(appCmdLine(),TEXT("changevideo")) && !GHarness.Active )
			ChooseRenderDevice();

		// Newer settings go in the ini, where the player can find them; a
		// setting the ini has already stays as it is.
		static const TCHAR* Settings[][3] =
		{
			{ TEXT("WinDrv.WindowsClient"),			TEXT("OptionsScale"),	TEXT("0") },
			{ TEXT("WinDrv.WindowsClient"),			TEXT("Monitor"),		TEXT("0") },
			{ TEXT("WinDrv.WindowsClient"),			TEXT("Metrics"),		TEXT("Off") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("UseVSync"),		TEXT("False") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("MultiSamples"),	TEXT("1") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("Anisotropy"),		TEXT("1") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("RayTracedShadows"),TEXT("False") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("RayTracedAO"),	TEXT("False") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("RayTracedSoftShadows"),TEXT("False") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("RayTracedBounce"),TEXT("2") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("UnclampedLightMaps"),TEXT("False") },
			{ TEXT("VulkanDrv.VulkanRenderDevice"),	TEXT("SmoothMaskedEdges"),TEXT("True") },
#if _WIN32
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("UseVSync"),		TEXT("False") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("MultiSamples"),	TEXT("1") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("Anisotropy"),		TEXT("1") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("RayTracedShadows"),TEXT("False") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("RayTracedAO"),	TEXT("False") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("RayTracedSoftShadows"),TEXT("False") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("RayTracedBounce"),TEXT("2") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("UnclampedLightMaps"),TEXT("False") },
			{ TEXT("D3D12Drv.D3D12RenderDevice"),	TEXT("SmoothMaskedEdges"),TEXT("True") },
#endif
		};
		for( INT i=0; i<ARRAY_COUNT(Settings); i++ )
		{
			FString Value;
			if( !GConfig->GetString( Settings[i][0], Settings[i][1], Value ) )
				GConfig->SetString( Settings[i][0], Settings[i][1], Settings[i][2] );
		}

		// The render devices draw in 32-bit color whatever the ini says, but
		// the retail ini says 16, which the video options show. 32 is the
		// default: an ini still at the retail 16 moves to 32 once, noted in
		// [FirstRun], and a depth the player picks after that stays.
		INT Defaults=0;
		GConfig->GetInt( TEXT("FirstRun"), TEXT("DefiantDefaults"), Defaults );
		if( Defaults<1 )
		{
			static const TCHAR* ColorKeys[] = { TEXT("WindowedColorBits"), TEXT("FullscreenColorBits") };
			for( INT i=0; i<ARRAY_COUNT(ColorKeys); i++ )
			{
				INT Bits=0;
				if( GConfig->GetInt( TEXT("WinDrv.WindowsClient"), ColorKeys[i], Bits ) && Bits==16 )
					GConfig->SetInt( TEXT("WinDrv.WindowsClient"), ColorKeys[i], 32 );
			}
			GConfig->SetInt( TEXT("FirstRun"), TEXT("DefiantDefaults"), 1 );
		}

		// Keys the game leaves free get our commands, unless the player has
		// bound them to something: F12 steps through the METRICS overlay's
		// levels, PrintScrn takes a screenshot as F9 does, and F7 and the
		// gamepad's Back button open the settings overlay.
		static const TCHAR* Bindings[][2] =
		{
			{ TEXT("F12"),		TEXT("Metrics") },
			{ TEXT("PrintScrn"),TEXT("SShot") },
			{ TEXT("F7"),		TEXT("Settings") },
			{ TEXT("Joy7"),		TEXT("Settings") },
		};
		for( INT i=0; i<ARRAY_COUNT(Bindings); i++ )
		{
			FString Bound;
			GConfig->GetString( TEXT("Engine.Input"), Bindings[i][0], Bound, TEXT("User") );
			if( Bound==TEXT("") )
				GConfig->SetString( TEXT("Engine.Input"), Bindings[i][0], Bindings[i][1], TEXT("User") );
		}
	}

	// The file that says the game is running.
	FArchive* Ar = GFileManager->CreateFileWriter(TEXT("Running.ini"),0);
	if( Ar )
		delete Ar;

	// Update first-run.
	if( FirstRun<ENGINE_VERSION )
		FirstRun = ENGINE_VERSION;
	GConfig->SetInt( TEXT("FirstRun"), TEXT("FirstRun"), FirstRun );

	// Create the global engine object.
	UClass* EngineClass = UObject::StaticLoadClass( UGameEngine::StaticClass(), NULL, TEXT("ini:Engine.Engine.GameEngine"), NULL, LOAD_NoFail, NULL );
	UEngine* Engine = ConstructObject<UEngine>( EngineClass );
	Engine->Init();
	debugf( TEXT("Startup time: %f seconds"), appSeconds()-LoadTime );

	return Engine;
	unguard;
}

//
// The main loop: tick, keep to the tick rate, handle the window system's
// events.
//
static void MainLoop( UEngine* Engine )
{
	guard(MainLoop);
	check(Engine);

	// Loop while running.
	GIsRunning = 1;
	FTime OldTime = appSeconds();
	FTime SecondStartTime = OldTime;
	INT TickCount = 0;
	while( GIsRunning && !GIsRequestingExit )
	{
		// Update the world.
		guard(UpdateWorld);
		// A test run ticks by a fixed length, on a virtual clock that
		// BeginFrame moves on.
		FLOAT HarnessDelta = GHarness.Active ? GHarness.BeginFrame( Engine ) : 0.f;
		FTime NewTime   = appSeconds();
		FLOAT DeltaTime;
		if( GHarness.Active )
			DeltaTime = HarnessDelta;
		else if( Engine->bFastForward )
			DeltaTime = 0.5f;
		else
			DeltaTime = NewTime - OldTime;
		Engine->Tick( DeltaTime );
		if( GWindowManager )
			GWindowManager->Tick( DeltaTime );
		OldTime = NewTime;
		TickCount++;
		if( OldTime > SecondStartTime + 1 )
		{
			Engine->CurrentTickRate = (FLOAT)TickCount / (OldTime - SecondStartTime);
			SecondStartTime = OldTime;
			TickCount = 0;
		}
		unguard;

		// Enforce the maximum tick rate: the engine's or the player's
		// (MaxFrameRate), and never more than the world can tick by.
		guard(EnforceTickRate);
		FLOAT MaxTickRate = Engine->GetMaxTickRate();
		if( MaxTickRate<=0.0 || MaxTickRate>MAX_WORLD_TICK_RATE )
			MaxTickRate = MAX_WORLD_TICK_RATE;
		if( GHarness.Active )
			GHarness.Pace();
		else if( MaxTickRate>0.0 && !Engine->bFastForward )
		{
			FLOAT Delta = (1.0/MaxTickRate) - (appSeconds()-OldTime);
			appSleep( Max(0.f,Delta) );
		}
		unguard;

		// The input, from a test run's recording or the window system.
		guard(MessagePump);
		GHarness.PumpInput( Engine );
		appPumpMessages();
		unguard;

		// The test harness's end of the frame.
		guard(HarnessEndFrame);
		GHarness.EndFrame( Engine );
		unguard;
	}
	GIsRunning = 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	main.
-----------------------------------------------------------------------------*/

int main( int argc, char* argv[] )
{
	// Faults are reported from here on.
	appInstallCrashHandler();

	// The windows' icon is the executable's (Res/DS9.rc).
	SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON, "1" );
	SDL_SetHint( SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "1" );

	INT ErrorLevel = 0;
	GIsStarted     = 1;
	const TCHAR* CmdLine = MakeCommandLine( argc, argv );
	appStrcpy( GPackage, appPackage() );

	// The allocator, the C runtime's when memory is short. It starts here,
	// not in appInit, because the installer before appInit allocates too.
	FMalloc* MemoryAllocator = &Malloc;
	if( SDL_GetSystemRAM()<65 || appStrfind(CmdLine,TEXT("lowmem")) )
		MemoryAllocator = &AnsiMalloc;
	GMalloc = MemoryAllocator;
	GMalloc->Init();

	// The game's data, from the player's disc, the first time (PLAN.md §7).
	if( !appInstallData( argc, argv ) )
		return 1;

	// Begin guarded code.
	try
	{
		// Init core.
		GIsClient = GIsGuarded = 1;
		appInit( GPackage, CmdLine, MemoryAllocator, &Log, &Error, &Warn, &FileManager, FConfigCacheIni::Factory, 1 );
		if( ParseParam(appCmdLine(),TEXT("MAKE")) )
			appErrorf( TEXT("'Unreal -make' is obsolete, use 'ucc make' now") );

		// A test run, if the command line asks for one.
		GHarness.Init( appCmdLine() );

		// Init mode.
		GIsServer     = 1;
		GIsClient     = !ParseParam(appCmdLine(),TEXT("SERVER"));
		GIsEditor     = 0;
		GIsScriptable = 1;
		GLazyLoad     = !GIsClient || ParseParam(appCmdLine(),TEXT("LAZY"));
		UBOOL ShowLog = ParseParam(CmdLine,TEXT("LOG"));
		appStrcpy( GPackage, appPackage() );

		// The intro movie, unless the game is already running or this is a
		// test run.
		if( GFileManager->FileSize(TEXT("Running.ini"))<0 && !ShowLog && !ParseParam(CmdLine,TEXT("server")) && !GHarness.Active )
		{
			FString MoviePath = FString(appBaseDir()) + TEXT("..\\movies\\intro.avi");
			if( GFileManager->FileSize(*MoviePath)>=0 )
				appPlayMovie( *MoviePath );
		}

		// The log goes to the console too from here, where the log window
		// used to open.
		GLogHook = appConsoleLog();

		// Init engine.
		UEngine* Engine = InitEngine();
		if( Engine )
		{
			// Optionally Exec an exec file
			FString Temp;
			if( Parse(CmdLine, TEXT("EXEC="), Temp) )
			{
				Temp = FString(TEXT("exec ")) + Temp;
				if( Engine->Client && Engine->Client->Viewports.Num() && Engine->Client->Viewports(0) )
					Engine->Client->Viewports(0)->Exec( *Temp, *GLog );
			}

			// Start main engine loop.
			if( !GIsRequestingExit )
				MainLoop( Engine );
		}
		GHarness.Exit();

		// Clean shutdown.
		GFileManager->Delete( TEXT("Running.ini"), 0, 0 );
		GLogHook = NULL;
		appPreExit();
		GIsGuarded = 0;
	}
	catch( ... )
	{
		// Crashed.
		ErrorLevel = 1;
		Error.HandleError();
	}

	// Final shut down.
	appExit();
	GIsStarted = 0;
	return ErrorLevel;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
