/*=============================================================================
	SDLClient.cpp: the client over SDL3: its settings, the joystick, its
	viewports, and the window system's events (PLAN.md M11).

	The settings and the console commands are WinDrv's, which this replaces
	(SDLDrv.h).
=============================================================================*/

#include "SDLDrv.h"
#include "Monitors.h"
#include "Platform.h"

/*-----------------------------------------------------------------------------
	Package and class implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_PACKAGE(WinDrv);
IMPLEMENT_CLASS(UWindowsClient);

// A joystick was plugged in or out since the client last looked.
static UBOOL GJoysticksChanged = 0;

/*-----------------------------------------------------------------------------
	Construction.
-----------------------------------------------------------------------------*/

UWindowsClient::UWindowsClient()
{
	guard(UWindowsClient::UWindowsClient);
	Joystick = NULL;
	Gamepad = NULL;
	unguard;
}

//
// Declares the configurable properties.
//
void UWindowsClient::StaticConstructor()
{
	guard(UWindowsClient::StaticConstructor);
	new(GetClass(),TEXT("UseJoystick"),       RF_Public)UBoolProperty ( CPP_PROPERTY(UseJoystick),        TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("StartupFullscreen"), RF_Public)UBoolProperty ( CPP_PROPERTY(StartupFullscreen),  TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("DeadZoneXYZ"),       RF_Public)UBoolProperty ( CPP_PROPERTY(DeadZoneXYZ),        TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("DeadZoneRUV"),       RF_Public)UBoolProperty ( CPP_PROPERTY(DeadZoneRUV),        TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("InvertVertical"),    RF_Public)UBoolProperty ( CPP_PROPERTY(InvertVertical),     TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("ScaleXYZ"),          RF_Public)UFloatProperty( CPP_PROPERTY(ScaleXYZ),           TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("ScaleRUV"),          RF_Public)UFloatProperty( CPP_PROPERTY(ScaleRUV),           TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("UseGamepad"),        RF_Public)UBoolProperty ( CPP_PROPERTY(UseGamepad),         TEXT("Joystick"), CPF_Config );
	new(GetClass(),TEXT("RawMouse"),          RF_Public)UBoolProperty ( CPP_PROPERTY(RawMouse),           TEXT("Display"),  CPF_Config );
	new(GetClass(),TEXT("Monitor"),           RF_Public)UIntProperty  ( CPP_PROPERTY(Monitor),            TEXT("Display"),  CPF_Config );

	// The retail ini has no joystick (UseJoystick=False), but a gamepad
	// plugged in works; the mouse is the mouse's own, as SDL's relative mode
	// has it.
	UseGamepad	= 1;
	RawMouse	= 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Startup and shutdown.
-----------------------------------------------------------------------------*/

//
// Starts the client up, before there are any viewports.
//
void UWindowsClient::Init( UEngine* InEngine )
{
	guard(UWindowsClient::Init);
	UClient::Init( InEngine );

	// SDL's video, which has the events too.
	if( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
		appErrorf( TEXT("SDL could not start its video: %s"), SDL_GetError() );
	INT Version = SDL_GetVersion();
	debugf( NAME_Init, TEXT("SDL %i.%i.%i, video driver %s"), SDL_VERSIONNUM_MAJOR(Version), SDL_VERSIONNUM_MINOR(Version), SDL_VERSIONNUM_MICRO(Version), SDL_GetCurrentVideoDriver() );

	// The displays, as the desktop has them, numbered as Monitor numbers
	// them.
	INT NumDisplays = 0;
	SDL_DisplayID* Displays = SDL_GetDisplays( &NumDisplays );
	SDL_DisplayID Primary = SDL_GetPrimaryDisplay();
	for( INT i=0; i<NumDisplays; i++ )
	{
		TCHAR DisplayName[256];
		appFromUtf8( SDL_GetDisplayName(Displays[i]) ? SDL_GetDisplayName(Displays[i]) : "", DisplayName, ARRAY_COUNT(DisplayName) );
		const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode( Displays[i] );
		if( Mode )
		{
			SDL_Rect Bounds = { 0, 0, 0, 0 };
			SDL_GetDisplayBounds( Displays[i], &Bounds );
			debugf( NAME_Init, TEXT("Display %i: %s, %ix%i at %.2f Hz, scale %.2f, at %i,%i%s"), i+1, DisplayName, Mode->w, Mode->h, Mode->refresh_rate,
				SDL_GetDisplayContentScale(Displays[i]), Bounds.x, Bounds.y, Displays[i]==Primary ? TEXT(", primary") : TEXT("") );
		}
	}
	SDL_free( Displays );

	// Put the configuration to use.
	PostEditChange();
	if( ParseParam(appCmdLine(),TEXT("defaultres")) )
	{
		WindowedViewportX = FullscreenViewportX = 640;
		WindowedViewportY = FullscreenViewportY = 480;
	}

	// The settings that decide how the game looks and plays, for reports
	// of either.
	debugf( NAME_Init, TEXT("Client: %s, windowed %ix%i, full screen %ix%i, brightness %.1f, Monitor=%i HorPlusFOV=%i MenusAt4By3=%i MaxFrameRate=%.0f OptionsScale=%i UseGamepad=%i UseJoystick=%i RawMouse=%i Metrics=%s"),
		StartupFullscreen ? TEXT("full screen") : TEXT("windowed"),
		WindowedViewportX, WindowedViewportY, FullscreenViewportX, FullscreenViewportY, Brightness,
		Monitor, HorPlusFOV, MenusAt4By3, MaxFrameRate, OptionsScale, UseGamepad, UseJoystick, RawMouse,
		Metrics==METRICS_High ? TEXT("High") : Metrics==METRICS_Normal ? TEXT("Normal") : TEXT("Off") );
	debugf( NAME_Init, TEXT("Client initialized") );
	unguard;
}

//
// Opens the first joystick there is that is wanted: a gamepad with
// UseGamepad or UseJoystick, any other with UseJoystick.
//
void UWindowsClient::OpenJoystick()
{
	guard(UWindowsClient::OpenJoystick);
	if( Joystick || !JoysticksStarted )
		return;
	INT Count = 0;
	SDL_JoystickID* Ids = SDL_GetJoysticks( &Count );
	for( INT i=0; i<Count && !Joystick; i++ )
	{
		if( SDL_IsGamepad(Ids[i]) )
		{
			Gamepad = SDL_OpenGamepad( Ids[i] );
			Joystick = Gamepad ? SDL_GetGamepadJoystick( Gamepad ) : NULL;
		}
		else if( UseJoystick )
			Joystick = SDL_OpenJoystick( Ids[i] );
	}
	SDL_free( Ids );
	if( Joystick )
	{
		TCHAR JoyName[256];
		appFromUtf8( SDL_GetJoystickName(Joystick) ? SDL_GetJoystickName(Joystick) : "", JoyName, ARRAY_COUNT(JoyName) );
		debugf( TEXT("Detected joysticks: %i (%s%s)"), Count, JoyName, Gamepad ? TEXT(", as a gamepad") : TEXT("") );
	}
	unguard;
}

//
// Lets the joystick go.
//
void UWindowsClient::CloseJoystick()
{
	guard(UWindowsClient::CloseJoystick);
	if( Gamepad )
		SDL_CloseGamepad( Gamepad );
	else if( Joystick )
		SDL_CloseJoystick( Joystick );
	Gamepad = NULL;
	Joystick = NULL;
	unguard;
}

//
// Shuts the client down.
//
void UWindowsClient::Destroy()
{
	guard(UWindowsClient::Destroy);
	CloseJoystick();
	if( JoysticksStarted )
		SDL_QuitSubSystem( SDL_INIT_GAMEPAD );
	JoysticksStarted = 0;

	// The viewports' render devices go first, while their windows are still
	// there: a device may hold on to its window (Vulkan's surface, say),
	// which SDL's video takes away with it. The viewports themselves go
	// later, with the objects that refer to them.
	for( INT i=0; i<Viewports.Num(); i++ )
	{
		UViewport* Viewport = Viewports(i);
		if( Viewport->RenDev )
		{
			if( GRenderDevice==Viewport->RenDev )
				GRenderDevice = NULL;
			Viewport->RenDev->Exit();
			delete Viewport->RenDev;
			Viewport->RenDev = NULL;
		}
	}
	SDL_QuitSubSystem( SDL_INIT_VIDEO );
	debugf( NAME_Exit, TEXT("SDL client shut down") );
	Super::Destroy();
	unguard;
}

//
// Gives the mouse, the sound and the screen back after a crash, so that the
// error's message can be seen. Not guarded, so that it cannot add to the
// error.
//
void UWindowsClient::ShutdownAfterError()
{
	debugf( NAME_Exit, TEXT("Executing UWindowsClient::ShutdownAfterError") );
	if( Engine && Engine->Audio )
		Engine->Audio->ConditionalShutdownAfterError();
	for( INT i=Viewports.Num()-1; i>=0; i-- )
	{
		UWindowsViewport* Viewport = (UWindowsViewport*)Viewports( i );
		Viewport->ConditionalShutdownAfterError();
	}
	Super::ShutdownAfterError();
}

/*-----------------------------------------------------------------------------
	Settings.
-----------------------------------------------------------------------------*/

//
// Takes over changed settings: the mouse's motion, the display, and the
// first joystick, if one is wanted. Joysticks plugged in later are opened
// then (Tick).
//
void UWindowsClient::PostEditChange()
{
	guard(UWindowsClient::PostEditChange);
	Super::PostEditChange();
	SDL_SetHint( SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, RawMouse ? "0" : "1" );

	// A new Monitor moves the windows there. (At startup there are none
	// yet: each goes there as it opens.)
	if( Monitor!=PlacedMonitor )
	{
		PlacedMonitor = Monitor;
		for( INT i=0; i<Viewports.Num(); i++ )
			((UWindowsViewport*)Viewports(i))->MoveToMonitor();
	}
	CloseJoystick();
	if( (UseJoystick || UseGamepad) && !ParseParam(appCmdLine(),TEXT("NoJoy")) && !GIsEditor )
	{
		if( !JoysticksStarted )
		{
			JoysticksStarted = SDL_InitSubSystem( SDL_INIT_GAMEPAD );
			if( !JoysticksStarted )
				debugf( TEXT("SDL could not start its joysticks: %s"), SDL_GetError() );
		}
		OpenJoystick();
		if( JoysticksStarted && !Joystick )
			debugf( TEXT("No joystick detected") );
	}
	else if( JoysticksStarted )
	{
		SDL_QuitSubSystem( SDL_INIT_GAMEPAD );
		JoysticksStarted = 0;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Commands and ticking.
-----------------------------------------------------------------------------*/

//
// Carries out a console command.
//
UBOOL UWindowsClient::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UWindowsClient::Exec);
	if( ParseCommand(&Cmd,TEXT("GetMonitorCount")) )
	{
		// How many displays Monitor can name, for the settings overlay.
		INT Count = 0;
		SDL_free( SDL_GetDisplays( &Count ) );
		Ar.Logf( TEXT("%i"), Count );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetMonitorName")) )
	{
		// What Monitor N is: its name, size and place on the desktop.
		SDL_DisplayID Display = DisplayOfMonitor( appAtoi(Cmd) );
		TCHAR MonitorName[256];
		appFromUtf8( SDL_GetDisplayName(Display) ? SDL_GetDisplayName(Display) : "", MonitorName, ARRAY_COUNT(MonitorName) );
		if( appStrlen(MonitorName)>40 )
			appStrcpy( MonitorName + 37, TEXT("...") );
		SDL_Rect Bounds = { 0, 0, 0, 0 };
		SDL_GetDisplayBounds( Display, &Bounds );
		const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode( Display );
		FLOAT Density = Mode && Mode->pixel_density>0.f ? Mode->pixel_density : 1.f;
		Ar.Logf( TEXT("%s, %ix%i at %i,%i"), MonitorName, Mode ? appRound(Mode->w*Density) : Bounds.w, Mode ? appRound(Mode->h*Density) : Bounds.h, Bounds.x, Bounds.y );
		return 1;
	}
	return UClient::Exec( Cmd, Ar );
	unguard;
}

//
// Redraws the realtime viewport that has waited longest, and deletes one
// whose window is gone.
//
void UWindowsClient::Tick()
{
	guard(UWindowsClient::Tick);

	// A joystick unplugged is let go, and one plugged in taken up.
	if( GJoysticksChanged )
	{
		GJoysticksChanged = 0;
		if( Joystick && !SDL_JoystickConnected(Joystick) )
		{
			debugf( TEXT("Joystick removed") );
			CloseJoystick();
		}
		OpenJoystick();
	}

	UWindowsViewport* BestViewport = NULL;
	for( INT i=0; i<Viewports.Num(); i++ )
	{
		UWindowsViewport* Viewport = CastChecked<UWindowsViewport>( Viewports(i) );
		check(!Viewport->HoldCount);
		if( !Viewport->Window && !(Viewport->BlitFlags & BLIT_Temporary) )
		{
			delete Viewport;
			return;
		}
		else if
		(	Viewport->IsRealtime()
		&&	Viewport->SizeX
		&&	Viewport->SizeY
		&&	(!BestViewport || Viewport->LastUpdateTime<BestViewport->LastUpdateTime) )
		{
			BestViewport = Viewport;
		}
	}
	if( BestViewport )
		BestViewport->Repaint( 1 );
	unguard;
}

/*-----------------------------------------------------------------------------
	Viewports.
-----------------------------------------------------------------------------*/

//
// Makes a viewport.
//
UViewport* UWindowsClient::NewViewport( const FName InName )
{
	guard(UWindowsClient::NewViewport);
	return new( this, InName )UWindowsViewport();
	unguard;
}

//
// Shows or hides the viewport windows that have all the given show flags.
//
void UWindowsClient::ShowViewportWindows( DWORD ShowFlags, INT DoShow )
{
	guard(UWindowsClient::ShowViewportWindows);
	for( INT i=0; i<Viewports.Num(); i++ )
	{
		UWindowsViewport* Viewport = (UWindowsViewport*)Viewports(i);
		if( Viewport->Window && (Viewport->Actor->ShowFlags & ShowFlags)==ShowFlags )
		{
			if( DoShow )
				SDL_ShowWindow( Viewport->Window );
			else
				SDL_HideWindow( Viewport->Window );
		}
	}
	unguard;
}

//
// Enables or disables the viewport windows with the given show flags. Only
// the editor did; SDL windows have no such state.
//
void UWindowsClient::EnableViewportWindows( DWORD ShowFlags, INT DoEnable )
{
}

//
// Makes a viewport the current one, or none if NULL.
//
void UWindowsClient::MakeCurrent( UViewport* InViewport )
{
	guard(UWindowsClient::MakeCurrent);
	for( INT i=0; i<Viewports.Num(); i++ )
	{
		UViewport* OldViewport = Viewports(i);
		if( OldViewport->Current && OldViewport!=InViewport )
		{
			OldViewport->Current = 0;
			OldViewport->UpdateWindowFrame();
		}
	}
	if( InViewport )
	{
		InViewport->Current = 1;
		InViewport->UpdateWindowFrame();
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Events.
-----------------------------------------------------------------------------*/

//
// The viewport an event is for, by the window it names; NULL if none (the
// window was closed, or the event isn't a window's).
//
static UWindowsViewport* ViewportOfWindow( SDL_WindowID WindowID )
{
	SDL_Window* Window = WindowID ? SDL_GetWindowFromID( WindowID ) : NULL;
	if( !Window )
		return NULL;
	return (UWindowsViewport*)SDL_GetPointerProperty( SDL_GetWindowProperties(Window), VIEWPORT_PROPERTY, NULL );
}

//
// The window an event is for, from the part of the event that names it.
//
static SDL_WindowID WindowOfEvent( const SDL_Event& Event )
{
	if( Event.type>=SDL_EVENT_WINDOW_FIRST && Event.type<=SDL_EVENT_WINDOW_LAST )
		return Event.window.windowID;
	switch( Event.type )
	{
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:				return Event.key.windowID;
		case SDL_EVENT_TEXT_INPUT:			return Event.text.windowID;
		case SDL_EVENT_MOUSE_MOTION:		return Event.motion.windowID;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:		return Event.button.windowID;
		case SDL_EVENT_MOUSE_WHEEL:			return Event.wheel.windowID;
		default:							return 0;
	}
}

void appPumpMessages()
{
	SDL_Event Event;
	while( SDL_PollEvent( &Event ) )
	{
		if( Event.type==SDL_EVENT_QUIT )
		{
			GIsRequestingExit = 1;
			continue;
		}
		if( Event.type==SDL_EVENT_JOYSTICK_ADDED || Event.type==SDL_EVENT_JOYSTICK_REMOVED )
			GJoysticksChanged = 1;
		UWindowsViewport* Viewport = ViewportOfWindow( WindowOfEvent(Event) );
		if( Viewport )
			Viewport->HandleEvent( Event );
	}
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
