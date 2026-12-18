/*=============================================================================
	SDLViewport.cpp: UWindowsViewport over SDL3, a viewport in a window or
	full screen (PLAN.md M11).

	It does what WinDrv's viewport did, through SDL instead of Win32: the
	window, its render device (VulkanDrv, or D3D12Drv on Windows, which draws in it), full screen,
	and turning the window's events into the engine's input. Where Windows gave something for free (WM_CHAR's control
	characters, GetKeyState), it is made here.
=============================================================================*/

#include "SDLDrv.h"
#include "Monitors.h"
#include "Platform.h"

/*-----------------------------------------------------------------------------
	Class implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UWindowsViewport);

/*-----------------------------------------------------------------------------
	Keys.
-----------------------------------------------------------------------------*/

//
// The engine's keys are Windows' virtual-key codes. SDL's scancodes are
// positions on a US keyboard; the letters and digits come from the layout
// instead, as Windows' virtual keys do.
//
static BYTE KeyOfScancode( SDL_Scancode Scancode )
{
	SDL_Keycode Keycode = SDL_GetKeyFromScancode( Scancode, SDL_KMOD_NONE, false );
	if( Keycode>='a' && Keycode<='z' )
		return (BYTE)(Keycode - 'a' + IK_A);
	if( Keycode>='0' && Keycode<='9' && !(Scancode>=SDL_SCANCODE_KP_1 && Scancode<=SDL_SCANCODE_KP_0) )
		return (BYTE)(Keycode - '0' + IK_0);
	if( Scancode>=SDL_SCANCODE_A && Scancode<=SDL_SCANCODE_Z )
		return (BYTE)(Scancode - SDL_SCANCODE_A + IK_A);
	if( Scancode>=SDL_SCANCODE_1 && Scancode<=SDL_SCANCODE_9 )
		return (BYTE)(Scancode - SDL_SCANCODE_1 + IK_1);
	if( Scancode>=SDL_SCANCODE_F1 && Scancode<=SDL_SCANCODE_F12 )
		return (BYTE)(Scancode - SDL_SCANCODE_F1 + IK_F1);
	if( Scancode>=SDL_SCANCODE_F13 && Scancode<=SDL_SCANCODE_F24 )
		return (BYTE)(Scancode - SDL_SCANCODE_F13 + IK_F13);
	if( Scancode>=SDL_SCANCODE_KP_1 && Scancode<=SDL_SCANCODE_KP_9 )
		return (BYTE)(Scancode - SDL_SCANCODE_KP_1 + IK_NumPad1);
	switch( Scancode )
	{
		case SDL_SCANCODE_0:				return IK_0;
		case SDL_SCANCODE_RETURN:			return IK_Enter;
		case SDL_SCANCODE_ESCAPE:			return IK_Escape;
		case SDL_SCANCODE_BACKSPACE:		return IK_Backspace;
		case SDL_SCANCODE_TAB:				return IK_Tab;
		case SDL_SCANCODE_SPACE:			return IK_Space;
		case SDL_SCANCODE_MINUS:			return IK_Minus;
		case SDL_SCANCODE_EQUALS:			return IK_Equals;
		case SDL_SCANCODE_LEFTBRACKET:		return IK_LeftBracket;
		case SDL_SCANCODE_RIGHTBRACKET:		return IK_RightBracket;
		case SDL_SCANCODE_BACKSLASH:		return IK_Backslash;
		case SDL_SCANCODE_NONUSHASH:		return IK_Backslash;
		case SDL_SCANCODE_SEMICOLON:		return IK_Semicolon;
		case SDL_SCANCODE_APOSTROPHE:		return IK_SingleQuote;
		case SDL_SCANCODE_GRAVE:			return IK_Tilde;
		case SDL_SCANCODE_COMMA:			return IK_Comma;
		case SDL_SCANCODE_PERIOD:			return IK_Period;
		case SDL_SCANCODE_SLASH:			return IK_Slash;
		case SDL_SCANCODE_CAPSLOCK:			return IK_CapsLock;
		case SDL_SCANCODE_PRINTSCREEN:		return IK_PrintScrn;
		case SDL_SCANCODE_SCROLLLOCK:		return IK_ScrollLock;
		case SDL_SCANCODE_PAUSE:			return IK_Pause;
		case SDL_SCANCODE_INSERT:			return IK_Insert;
		case SDL_SCANCODE_HOME:				return IK_Home;
		case SDL_SCANCODE_PAGEUP:			return IK_PageUp;
		case SDL_SCANCODE_DELETE:			return IK_Delete;
		case SDL_SCANCODE_END:				return IK_End;
		case SDL_SCANCODE_PAGEDOWN:			return IK_PageDown;
		case SDL_SCANCODE_RIGHT:			return IK_Right;
		case SDL_SCANCODE_LEFT:				return IK_Left;
		case SDL_SCANCODE_DOWN:				return IK_Down;
		case SDL_SCANCODE_UP:				return IK_Up;
		case SDL_SCANCODE_NUMLOCKCLEAR:		return IK_NumLock;
		case SDL_SCANCODE_KP_DIVIDE:		return IK_GreySlash;
		case SDL_SCANCODE_KP_MULTIPLY:		return IK_GreyStar;
		case SDL_SCANCODE_KP_MINUS:			return IK_GreyMinus;
		case SDL_SCANCODE_KP_PLUS:			return IK_GreyPlus;
		case SDL_SCANCODE_KP_ENTER:			return IK_Enter;
		case SDL_SCANCODE_KP_0:				return IK_NumPad0;
		case SDL_SCANCODE_KP_PERIOD:		return IK_NumPadPeriod;
		case SDL_SCANCODE_LSHIFT:
		case SDL_SCANCODE_RSHIFT:			return IK_Shift;
		case SDL_SCANCODE_LCTRL:
		case SDL_SCANCODE_RCTRL:			return IK_Ctrl;
		case SDL_SCANCODE_LALT:
		case SDL_SCANCODE_RALT:				return IK_Alt;
		case SDL_SCANCODE_LGUI:				return IK_Unknown5B;	// The Windows keys and the
		case SDL_SCANCODE_RGUI:				return IK_Unknown5C;	// menu key, which have
		case SDL_SCANCODE_APPLICATION:		return IK_Unknown5D;	// no names of their own.
		default:							return IK_None;
	}
}

//
// Which keys and mouse buttons are down, as GetKeyState told WinDrv: the
// keys by their engine codes, Shift, Ctrl and Alt also by their sides'.
//
static void KeysDown( BYTE* Down )
{
	appMemzero( Down, 256 );
	INT Count = 0;
	const bool* State = SDL_GetKeyboardState( &Count );
	for( INT i=0; i<Count; i++ )
	{
		if( !State[i] )
			continue;
		Down[KeyOfScancode((SDL_Scancode)i)] = 1;
		switch( i )
		{
			case SDL_SCANCODE_LSHIFT:	Down[IK_LShift]    = 1; break;
			case SDL_SCANCODE_RSHIFT:	Down[IK_RShift]    = 1; break;
			case SDL_SCANCODE_LCTRL:	Down[IK_LControl]  = 1; break;
			case SDL_SCANCODE_RCTRL:	Down[IK_RControl]  = 1; break;
			case SDL_SCANCODE_LALT:		Down[IK_UnknownA4] = 1; break;
			case SDL_SCANCODE_RALT:		Down[IK_UnknownA5] = 1; break;
		}
	}
	Down[IK_None] = 0;
	SDL_MouseButtonFlags Buttons = SDL_GetMouseState( NULL, NULL );
	Down[IK_LeftMouse]   = (Buttons & SDL_BUTTON_LMASK)!=0;
	Down[IK_RightMouse]  = (Buttons & SDL_BUTTON_RMASK)!=0;
	Down[IK_MiddleMouse] = (Buttons & SDL_BUTTON_MMASK)!=0;
}

/*-----------------------------------------------------------------------------
	Init and exit.
-----------------------------------------------------------------------------*/

//
// Takes the desktop's color depth, and makes the cursors.
//
UWindowsViewport::UWindowsViewport()
:	UViewport()
{
	guard(UWindowsViewport::UWindowsViewport);

	// The desktop's color depth is the default one.
	const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode( SDL_GetPrimaryDisplay() );
	INT Bits = Mode ? SDL_BITSPERPIXEL(Mode->format) : 32;
	if( Bits<=16 )
	{
		ColorBytes  = 2;
		Caps       |= CC_RGB565;
	}
	else ColorBytes = 4;
	DesktopColorBytes = ColorBytes;

	// The game's cursors (SelectedCursor), and the busy one.
	static const SDL_SystemCursor CursorIds[7] =
	{
		SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_MOVE, SDL_SYSTEM_CURSOR_NESW_RESIZE,
		SDL_SYSTEM_CURSOR_NS_RESIZE, SDL_SYSTEM_CURSOR_NWSE_RESIZE, SDL_SYSTEM_CURSOR_EW_RESIZE,
		SDL_SYSTEM_CURSOR_WAIT
	};
	for( INT i=0; i<ARRAY_COUNT(Cursors); i++ )
		Cursors[i] = SDL_CreateSystemCursor( CursorIds[i] );
	unguard;
}

//
// Lets go of the window, the frame buffer and the cursors.
//
void UWindowsViewport::Destroy()
{
	guard(UWindowsViewport::Destroy);
	Super::Destroy();
	if( BlitFlags & BLIT_Temporary )
		appFree( ScreenPointer );
	if( Window )
	{
		SDL_DestroyWindow( Window );
		Window = NULL;
	}
	for( INT i=0; i<ARRAY_COUNT(Cursors); i++ )
		if( Cursors[i] )
			SDL_DestroyCursor( Cursors[i] );
	unguard;
}

//
// Gives the screen and the mouse back after a critical error, so that its
// message can be seen.
//
void UWindowsViewport::ShutdownAfterError()
{
	if( Window )
	{
		SDL_SetWindowRelativeMouseMode( Window, false );
		SDL_DestroyWindow( Window );
		Window = NULL;
	}
	Super::ShutdownAfterError();
}

/*-----------------------------------------------------------------------------
	Commands.
-----------------------------------------------------------------------------*/

UBOOL UWindowsViewport::Exec( const TCHAR* Cmd, FOutputDevice& Ar )
{
	guard(UWindowsViewport::Exec);
	if( UViewport::Exec( Cmd, Ar ) )
	{
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("EndFullscreen")) )
	{
		EndFullscreen();
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("ToggleFullscreen")) )
	{
		ToggleFullscreen();
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentRes")) )
	{
		Ar.Logf( TEXT("%ix%i"), SizeX, SizeY );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentColorDepth")) )
	{
		Ar.Logf( TEXT("%i"), (ColorBytes?ColorBytes:2)*8 );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetColorDepths")) )
	{
		Ar.Log( TEXT("16 32") );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("GetCurrentRenderDevice")) )
	{
		Ar.Log( RenDev->GetClass()->GetPathName() );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SetRenderDevice")) )
	{
		FString Saved = RenDev->GetClass()->GetPathName();
		INT SavedSizeX=SizeX, SavedSizeY=SizeY, SavedColor=ColorBytes, SavedFullscreen=((BlitFlags & BLIT_Fullscreen)!=0);
		TryRenderDevice( Cmd, SizeX, SizeY, ColorBytes, SavedFullscreen );
		if( !RenDev )
		{
			TryRenderDevice( *Saved, SavedSizeX, SavedSizeY, SavedColor, SavedFullscreen );
			check(RenDev);
			Ar.Log(TEXT("0"));
		}
		else Ar.Log(TEXT("1"));
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("SetRes")) )
	{
		INT X=appAtoi(Cmd);
		TCHAR* CmdTemp = (TCHAR*)(appStrchr(Cmd,'x') ? appStrchr(Cmd,'x')+1 : appStrchr(Cmd,'X') ? appStrchr(Cmd,'X')+1 : TEXT(""));
		INT Y=appAtoi(CmdTemp);
		Cmd = CmdTemp;
		CmdTemp = (TCHAR*)(appStrchr(Cmd,'x') ? appStrchr(Cmd,'x')+1 : appStrchr(Cmd,'X') ? appStrchr(Cmd,'X')+1 : TEXT(""));
		INT C=appAtoi(CmdTemp);
		INT NewColorBytes = C ? C/8 : ColorBytes;
		if( X && Y )
		{
			HoldCount++;
			UBOOL Result = RenDev->SetRes( X, Y, NewColorBytes, IsFullscreen() );
			HoldCount--;
			if( !Result )
				EndFullscreen();
		}
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("TakeFocus")) )
	{
		if( Window )
			SDL_RaiseWindow( Window );
		return 1;
	}
	else if( ParseCommand(&Cmd,TEXT("Preferences")) )
	{
		// The preferences window went with Window.dll: the settings are in
		// the ini (PLAN.md M11).
		return 1;
	}
	else return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Opening and closing the window.
-----------------------------------------------------------------------------*/

//
// Opens the viewport's window, or sizes it, and starts a rendering device
// in it: the game's, then the windowed one full screen, then the windowed
// one in the window. A temporary viewport, only in memory, draws nothing.
//
void UWindowsViewport::OpenWindow( DWORD InParentWindow, UBOOL IsTemporary, INT NewX, INT NewY, INT OpenX, INT OpenY )
{
	guard(UWindowsViewport::OpenWindow);
	check(Actor);
	check(!HoldCount);
	UBOOL DoRepaint=0, DoSetActive=0;
	UWindowsClient* C = GetOuterUWindowsClient();
	if( NewX!=INDEX_NONE )
		NewX = Align( NewX, 2 );

	if( IsTemporary )
	{
		// In memory only.
		BlitFlags     = BLIT_Temporary;
		ColorBytes    = 2;
		SizeX         = NewX;
		SizeY         = NewY;
		ScreenPointer = (BYTE*)appMalloc( 2 * NewX * NewY, TEXT("TemporaryViewportData") );
		Window        = NULL;
		debugf( NAME_Log, TEXT("Opened temporary viewport") );
	}
	else
	{
		// The size of the window's inside.
		INT Width  = NewX!=INDEX_NONE ? NewX : C->WindowedViewportX;
		INT Height = NewY!=INDEX_NONE ? NewY : C->WindowedViewportY;
		if( !Window )
		{
			// A new window, in the middle of the display the Monitor
			// setting names unless asked; full screen goes there too.
			char Title[256];
			appToUtf8( LocalizeGeneral("Product",appPackage()), Title, sizeof(Title) );
			SDL_DisplayID Display = DisplayOfMonitor( C->Monitor );
			SDL_PropertiesID Props = SDL_CreateProperties();
			SDL_SetStringProperty( Props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, Title );
			SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_X_NUMBER, OpenX!=INDEX_NONE ? OpenX : SDL_WINDOWPOS_CENTERED_DISPLAY(Display) );
			SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, OpenY!=INDEX_NONE ? OpenY : SDL_WINDOWPOS_CENTERED_DISPLAY(Display) );
			SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, Width );
			SDL_SetNumberProperty( Props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, Height );
			SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true );
			SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true );

			// All the display's pixels, where it has more than the desktop's
			// units (macOS and Wayland with scaling): the frame has as many.
			SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true );

			// A window for Vulkan. Without it the window opens all the same,
			// for the error that says so.
			SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true );
			Window = SDL_CreateWindowWithProperties( Props );
			if( !Window )
			{
				debugf( NAME_Init, TEXT("SDL could not open a window for Vulkan: %s"), SDL_GetError() );
				SDL_SetBooleanProperty( Props, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, false );
				Window = SDL_CreateWindowWithProperties( Props );
			}
			SDL_DestroyProperties( Props );
			if( !Window )
				appErrorf( TEXT("SDL could not open a window: %s"), SDL_GetError() );
			SDL_SetPointerProperty( SDL_GetWindowProperties(Window), VIEWPORT_PROPERTY, this );
			SDL_StartTextInput( Window );
			Closing = 0;
			PlaceOnMonitor = (OpenX==INDEX_NONE);
			debugf( NAME_Log, TEXT("Opened viewport") );
			DoSetActive = DoRepaint = 1;
		}
		else
		{
			// An existing window takes the new size.
			SDL_SetWindowSize( Window, Width, Height );
			if( OpenX!=INDEX_NONE && OpenY!=INDEX_NONE )
				SDL_SetWindowPosition( Window, OpenX, OpenY );
		}
		SDL_ShowWindow( Window );
	}

	// The rendering device.
	if( !RenDev && (BlitFlags & BLIT_Temporary) )
		TryRenderDevice( TEXT("NullDrv.NullRenderDevice"), NewX, NewY, ColorBytes, 0 );
	if( !RenDev && GHarness.Benchmark )
	{
		// A benchmark is of ray tracing first, which is VulkanDrv's, so it
		// starts that one whatever the ini names (PLAN.md M93), and falls
		// back on the ini's. BENCHDEVICE= names another one to measure.
		FString Device = TEXT("VulkanDrv.VulkanRenderDevice");
		Parse( appCmdLine(), TEXT("BENCHDEVICE="), Device );
		TryRenderDevice( *Device, NewX, NewY, INDEX_NONE, C->StartupFullscreen );
	}
	if( !RenDev && !GIsEditor && !ParseParam(appCmdLine(),TEXT("nohard")) )
		TryRenderDevice( TEXT("ini:Engine.Engine.GameRenderDevice"), NewX, NewY, INDEX_NONE, C->StartupFullscreen );
	if( !RenDev && !GIsEditor && C->StartupFullscreen )
		TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), NewX, NewY, INDEX_NONE, 1 );
	if( !RenDev )
		TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), NewX, NewY, INDEX_NONE, 0 );

	// The ini's devices can't start: the others the game has, in a window.
	FString Configured = GConfig->GetStr( TEXT("Engine.Engine"), TEXT("WindowedRenderDevice") );
	for( INT i=0; !RenDev && !(BlitFlags & BLIT_Temporary) && i<ARRAY_COUNT(GHardwareRenderDevices); i++ )
	{
		if( appStricmp(*Configured,GHardwareRenderDevices[i])!=0 )
		{
			debugf( NAME_Init, TEXT("Trying %s"), GHardwareRenderDevices[i] );
			TryRenderDevice( GHardwareRenderDevices[i], NewX, NewY, INDEX_NONE, 0 );
		}
	}
	if( !RenDev )
	{
#if _WIN32
		appErrorf( TEXT("Could not start the render device. The game needs a graphics driver with Vulkan 1.3 or Direct3D 12; %s.log says more."), appPackage() );
#else
		appErrorf( TEXT("Could not start the render device. The game needs a graphics driver with Vulkan 1.3; %s.log says more."), appPackage() );
#endif
	}
	UpdateWindowFrame();
	if( DoRepaint )
		Repaint( 1 );
	if( DoSetActive )
		SDL_RaiseWindow( Window );
	unguard;
}

//
// Closes the viewport's window, but keeps the viewport.
//
void UWindowsViewport::CloseWindow()
{
	guard(UWindowsViewport::CloseWindow);
	if( Window && !Closing )
	{
		Closing = 1;
		if( BlitFlags & BLIT_Fullscreen )
			EndFullscreen();
		SetMouseCapture( 0, 0, 0 );
		SetDrag( 0 );
		SDL_DestroyWindow( Window );
		Window = NULL;
		debugf( NAME_Log, TEXT("Closed viewport") );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The window.
-----------------------------------------------------------------------------*/

//
// Redraws the viewport.
//
void UWindowsViewport::Repaint( UBOOL Blit )
{
	guard(UWindowsViewport::Repaint);
	GetOuterUWindowsClient()->Engine->Draw( this, Blit );
	unguard;
}

UBOOL UWindowsViewport::IsFullscreen()
{
	guard(UWindowsViewport::IsFullscreen);
	return (BlitFlags & BLIT_Fullscreen)!=0;
	unguard;
}

//
// The busy cursor during a slow task, else the usual one. (The editor's
// mode cursors went with WinDrv.)
//
void UWindowsViewport::SetModeCursor()
{
	guard(UWindowsViewport::SetModeCursor);
	SDL_SetCursor( GIsSlowTask ? Cursors[6] : SDL_GetDefaultCursor() );
	unguard;
}

//
// Brings the window's caption up to date.
//
void UWindowsViewport::UpdateWindowFrame()
{
	guard(UWindowsViewport::UpdateWindowFrame);
	if( HoldCount || !Window || (BlitFlags & (BLIT_Fullscreen|BLIT_Temporary)) )
		return;
	char Title[256];
	appToUtf8( LocalizeGeneral("Product",appPackage()), Title, sizeof(Title) );
	SDL_SetWindowTitle( Window, Title );
	unguard;
}

//
// The window's handle for the render devices: on Windows, the HWND the
// Direct3D and OpenGL devices draw in.
//
void* UWindowsViewport::GetWindow()
{
	guard(UWindowsViewport::GetWindow);
	if( !Window )
		return NULL;
#ifdef _WIN32
	return SDL_GetPointerProperty( SDL_GetWindowProperties(Window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL );
#else
	return Window;
#endif
	unguard;
}

/*-----------------------------------------------------------------------------
	Lock and Unlock.
-----------------------------------------------------------------------------*/

//
// Gets the viewport ready for drawing. Returns 0 when there is nothing to
// draw to.
//
UBOOL UWindowsViewport::Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )
{
	guard(UWindowsViewport::Lock);
	UWindowsClient* Client = GetOuterUWindowsClient();
	clock(Client->DrawCycles);
	if( (!Window && !(BlitFlags & BLIT_Temporary)) || HoldCount || !SizeX || !SizeY || !RenDev )
		return 0;
	Stride = SizeX;
	unclock(Client->DrawCycles);
	return UViewport::Lock(FlashScale,FlashFog,ScreenClear,RenderLockFlags,HitData,HitSize);
	unguard;
}

//
// Finishes drawing, and shows the frame if Blit.
//
void UWindowsViewport::Unlock( UBOOL Blit )
{
	guard(UWindowsViewport::Unlock);
	UWindowsClient* Client = GetOuterUWindowsClient();
	check(!HoldCount);
	Client->DrawCycles=0;
	clock(Client->DrawCycles);
	UViewport::Unlock( Blit );
	unclock(Client->DrawCycles);
	unguard;
}

/*-----------------------------------------------------------------------------
	Render devices, full screen and sizes.
-----------------------------------------------------------------------------*/

//
// Replaces the rendering device, or ends up without one.
//
void UWindowsViewport::TryRenderDevice( const TCHAR* ClassName, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )
{
	guard(UWindowsViewport::TryRenderDevice);

	// The old one goes first.
	if( RenDev )
	{
		RenDev->Exit();
		delete RenDev;
		RenDev = NULL;
	}

	// What wasn't asked for comes from the configuration.
	UWindowsClient* C = GetOuterUWindowsClient();
	if( NewX==INDEX_NONE )
		NewX = Fullscreen ? C->FullscreenViewportX : C->WindowedViewportX;
	if( NewY==INDEX_NONE )
		NewY = Fullscreen ? C->FullscreenViewportY : C->WindowedViewportY;
	if( NewColorBytes==INDEX_NONE )
		NewColorBytes = Fullscreen ? C->FullscreenColorBits/8 : ColorBytes;

	// Load the new one and start it.
	UClass* RenderClass = UObject::StaticLoadClass( URenderDevice::StaticClass(), NULL, ClassName, NULL, 0, NULL );
	if( RenderClass )
	{
		HoldCount++;
		RenDev = ConstructObject<URenderDevice>( RenderClass, this );
		if( !RenDev->Init( this, NewX, NewY, NewColorBytes, Fullscreen ) )
		{
			debugf( NAME_Log, LocalizeError("Failed3D") );
			delete RenDev;
			RenDev = NULL;
		}
		HoldCount--;
	}
	GRenderDevice = RenDev;
	unguard;
}

//
// Goes from full screen back to a window.
//
void UWindowsViewport::EndFullscreen()
{
	guard(UWindowsViewport::EndFullscreen);
	UWindowsClient* Client = GetOuterUWindowsClient();
	debugf( TEXT("EndFullscreen") );
	if( RenDev && RenDev->FullscreenOnly )
	{
		// The device can't draw in a window.
		TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), INDEX_NONE, INDEX_NONE, INDEX_NONE, 0 );
		check(RenDev);
	}
	else if( RenDev )
	{
		RenDev->SetRes( Client->WindowedViewportX, Client->WindowedViewportY, ColorBytes, 0 );
	}
	else
	{
		ResizeViewport( 0 );
	}
	UpdateWindowFrame();
	unguard;
}

//
// Switches between a window and full screen.
//
void UWindowsViewport::ToggleFullscreen()
{
	guard(UWindowsViewport::ToggleFullscreen);
	if( BlitFlags & BLIT_Fullscreen )
	{
		EndFullscreen();
	}
	else if( !(Actor->ShowFlags & SHOW_ChildWindow) )
	{
		debugf( TEXT("AttemptFullscreen") );
		TryRenderDevice( TEXT("ini:Engine.Engine.GameRenderDevice"), INDEX_NONE, INDEX_NONE, INDEX_NONE, 1 );
		if( !RenDev )
			TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), INDEX_NONE, INDEX_NONE, INDEX_NONE, 1 );
		if( !RenDev )
			TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), INDEX_NONE, INDEX_NONE, INDEX_NONE, 0 );
	}
	unguard;
}

//
// Changes how the viewport is drawn (NewBlitFlags) and its size. INDEX_NONE
// keeps the configured size, or the color depth. Returns 0 if that can't be
// done, or if another rendering device has done it.
//
// Full screen is SDL's full screen on the desktop's own mode, with the
// frame scaled to it; WinDrv's devices changed the display's mode instead.
//
UBOOL UWindowsViewport::ResizeViewport( DWORD NewBlitFlags, INT InNewX, INT InNewY, INT InNewColorBytes )
{
	guard(UWindowsViewport::ResizeViewport);
	UWindowsClient* Client = GetOuterUWindowsClient();

	// A window needs a device that can draw in one.
	if( RenDev && RenDev->FullscreenOnly && !(NewBlitFlags & BLIT_Fullscreen) )
	{
		if( !(GetFlags() & RF_Destroyed) )
		{
			TryRenderDevice( TEXT("ini:Engine.Engine.WindowedRenderDevice"), INDEX_NONE, INDEX_NONE, InNewColorBytes, 0 );
			check(RenDev);
		}
		return 0;
	}

	// The viewport the sounds are for.
	UViewport* SavedViewport = NULL;
	if( Client->Engine->Audio && !GIsEditor && !(GetFlags() & RF_Destroyed) )
		SavedViewport = Client->Engine->Audio->GetViewport();

	// What wasn't asked for stays.
	INT NewColorBytes = InNewColorBytes==INDEX_NONE ? ColorBytes : InNewColorBytes;

	// Where the window is.
	INT WindowX = SavedWindowX, WindowY = SavedWindowY;
	if( Window && !(BlitFlags & BLIT_Fullscreen) && !(NewBlitFlags & BLIT_NoWindowChange) )
		SDL_GetWindowPosition( Window, &WindowX, &WindowY );

	// The configured size, if none was asked for. Full screen at a size of
	// 0 is at the desktop's own.
	INT NewX = InNewX!=INDEX_NONE ? InNewX : (NewBlitFlags&BLIT_Fullscreen) ? Client->FullscreenViewportX : Client->WindowedViewportX;
	INT NewY = InNewX!=INDEX_NONE ? InNewY : (NewBlitFlags&BLIT_Fullscreen) ? Client->FullscreenViewportY : Client->WindowedViewportY;
	check(NewX>=0);
	check(NewY>=0);
	UBOOL AtDesktopSize = (NewBlitFlags & BLIT_Fullscreen) && (!NewX || !NewY);
	if( AtDesktopSize )
		DesktopSize( NewX, NewY );
	NewX = Align(NewX,2);

	// Leave full screen, if only for another mode.
	UBOOL WasSDLFullscreen = Window && (SDL_GetWindowFlags(Window) & SDL_WINDOW_FULLSCREEN);
	if( BlitFlags & BLIT_Fullscreen )
	{
		if( InNewColorBytes==INDEX_NONE )
			NewColorBytes = SavedColorBytes;
		WindowX = SavedWindowX;
		WindowY = SavedWindowY;
		Caps    = SavedCaps;
		SetDrag( 0 );
	}

	// From a window to full screen: what to come back to.
	if( (NewBlitFlags & BLIT_Fullscreen) && !(BlitFlags & BLIT_Fullscreen) )
	{
		SavedWindowX    = WindowX;
		SavedWindowY    = WindowY;
		SavedColorBytes = ColorBytes;
		SavedCaps       = Caps;
	}

	// Full screen on the display the Monitor setting names, the first time
	// and when the setting changes; else on the one the window is on. The
	// window comes back in the middle of that display.
	SDL_DisplayID PlaceDisplay = 0;
	if( (NewBlitFlags & BLIT_Fullscreen) && PlaceOnMonitor && Window )
	{
		PlaceDisplay = DisplayOfMonitor( Client->Monitor );
		SavedWindowX = SavedWindowY = SDL_WINDOWPOS_CENTERED_DISPLAY(PlaceDisplay);
		PlaceOnMonitor = 0;
	}

	// Only a temporary viewport has its pixels in memory.
	if( !(NewBlitFlags & BLIT_Temporary) )
		ScreenPointer = NULL;

	// What it is now.
	DWORD OldBlitFlags = BlitFlags;
	BlitFlags          = NewBlitFlags & ~BLIT_ParameterFlags;
	SizeX              = NewX;
	SizeY              = NewY;
	ColorBytes         = NewColorBytes ? NewColorBytes : ColorBytes;

	// From full screen to a window.
	if( !(NewBlitFlags & BLIT_Fullscreen) && (OldBlitFlags & BLIT_Fullscreen) )
		SetMouseCapture( 0, 0, 0 );

	// The window, the mouse and the keys.
	if( NewBlitFlags & BLIT_Fullscreen )
	{
		if( Window )
		{
			HoldCount++;

			// The position names the display: on Wayland, where a window
			// can't place itself, SDL takes it as the display to fill.
			if( PlaceDisplay )
				SDL_SetWindowPosition( Window, SDL_WINDOWPOS_CENTERED_DISPLAY(PlaceDisplay), SDL_WINDOWPOS_CENTERED_DISPLAY(PlaceDisplay) );
			SDL_SetWindowFullscreenMode( Window, NULL );
			SDL_SetWindowFullscreen( Window, true );
			SDL_SyncWindow( Window );
			HoldCount--;
		}
		SetDrag( 1 );
		SetMouseCapture( 1, 1, 0 );
	}
	else if( !(NewBlitFlags & BLIT_Temporary) && !(NewBlitFlags & BLIT_NoWindowChange) )
	{
		// The frame comes back, with the inside the size asked for.
		if( Window )
		{
			HoldCount++;
			if( WasSDLFullscreen )
				SDL_SetWindowFullscreen( Window, false );
			SDL_SetWindowBordered( Window, true );
			if( !(Actor->ShowFlags & SHOW_ChildWindow) )
			{
				SDL_SetWindowSize( Window, NewX, NewY );
				if( OldBlitFlags & BLIT_Fullscreen )
					SDL_SetWindowPosition( Window, WindowX, WindowY );
			}
			SDL_SyncWindow( Window );
			HoldCount--;

			// The frame has the window's pixels: on a display of high pixel
			// density, more than the size asked for, in the desktop's units.
			if( PixelDensity()!=1.f )
				SDL_GetWindowSizeInPixels( Window, &SizeX, &SizeY );
		}
		SetDrag( 0 );
	}

	// The sounds again.
	if( SavedViewport && SavedViewport!=Client->Engine->Audio->GetViewport() )
		Client->Engine->Audio->SetViewport( SavedViewport );
	UpdateWindowFrame();

	// What the game asked for, as it came out; the window's own changes,
	// a drag of its edge, aren't logged.
	if( Window && !(NewBlitFlags & BLIT_NoWindowChange) )
	{
		SDL_DisplayID Display = SDL_GetDisplayForWindow( Window );
		TCHAR DisplayName[256];
		appFromUtf8( Display && SDL_GetDisplayName(Display) ? SDL_GetDisplayName(Display) : "", DisplayName, ARRAY_COUNT(DisplayName) );
		debugf( NAME_Log, TEXT("Viewport: %ix%i %s%s, pixel density %.2f, on %s"), SizeX, SizeY,
			(BlitFlags & BLIT_Fullscreen) ? TEXT("full screen") : TEXT("windowed"),
			AtDesktopSize ? TEXT(" at the desktop's size") : TEXT(""), PixelDensity(), DisplayName );
	}

	// Keep the size for the next time; the desktop's stays 0, to follow it.
	if( RenDev && !GIsEditor && NewX && NewY )
	{
		if( NewBlitFlags & BLIT_Fullscreen )
		{
			if( AtDesktopSize )
				NewX = NewY = 0;
			Client->FullscreenViewportX  = NewX;
			Client->FullscreenViewportY  = NewY;
			Client->FullscreenColorBits  = NewColorBytes*8;
		}
		else
		{
			Client->WindowedViewportX  = NewX;
			Client->WindowedViewportY  = NewY;
			Client->WindowedColorBits  = NewColorBytes*8;
		}
		Client->SaveConfig();
	}
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Input.
-----------------------------------------------------------------------------*/

//
// Sends an input event to the engine, through the test harness, which
// records it, or drops it in a test run that isn't recording.
//
UBOOL UWindowsViewport::CauseInputEvent( INT iKey, EInputAction Action, FLOAT Delta )
{
	guard(UWindowsViewport::CauseInputEvent);
	if( iKey>0 && iKey<IK_MAX && GHarness.RealInput( this, iKey, Action, Delta ) )
		return GetOuterUWindowsClient()->Engine->InputEvent( this, (EInputKey)iKey, Action, Delta );
	else
		return 0;
	unguard;
}

//
// The mouse buttons and the modifier keys held, as the engine's MOUSE_ flags.
//
DWORD UWindowsViewport::ButtonFlags()
{
	DWORD Flags = 0;
	SDL_MouseButtonFlags Buttons = SDL_GetMouseState( NULL, NULL );
	if( Buttons & SDL_BUTTON_LMASK ) Flags |= MOUSE_Left;
	if( Buttons & SDL_BUTTON_RMASK ) Flags |= MOUSE_Right;
	if( Buttons & SDL_BUTTON_MMASK ) Flags |= MOUSE_Middle;
	if( Input->KeyDown(IK_Shift) )   Flags |= MOUSE_Shift;
	if( Input->KeyDown(IK_Ctrl ) )   Flags |= MOUSE_Ctrl;
	if( Input->KeyDown(IK_Alt  ) )   Flags |= MOUSE_Alt;
	return Flags;
}

//
// How many of the display's pixels the window has for each of the
// desktop's units: 1, but for scaled displays on macOS and Wayland.
//
FLOAT UWindowsViewport::PixelDensity()
{
	FLOAT Density = Window ? SDL_GetWindowPixelDensity( Window ) : 1.f;
	return Density>0.f ? Density : 1.f;
}

//
// The size of the desktop the window is on, in pixels, or of the one it is
// going to, full screen.
//
void UWindowsViewport::DesktopSize( INT& X, INT& Y )
{
	SDL_DisplayID Display = PlaceOnMonitor ? DisplayOfMonitor( GetOuterUWindowsClient()->Monitor ) : Window ? SDL_GetDisplayForWindow( Window ) : 0;
	const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode( Display ? Display : SDL_GetPrimaryDisplay() );
	if( Mode )
	{
		X = appRound( Mode->w * (Mode->pixel_density>0.f ? Mode->pixel_density : 1.f) );
		Y = appRound( Mode->h * (Mode->pixel_density>0.f ? Mode->pixel_density : 1.f) );
	}
	else
	{
		X = 640;
		Y = 480;
	}
}

//
// Puts the window on the display the client's Monitor setting names, when
// the setting changes: full screen, it fills that display; a window goes
// to the middle of it, and goes full screen there. (On Wayland, where a
// window can't place itself, a window stays where it is until then.)
//
void UWindowsViewport::MoveToMonitor()
{
	guard(UWindowsViewport::MoveToMonitor);
	if( !Window || (BlitFlags & BLIT_Temporary) || HoldCount )
		return;
	UWindowsClient* Client = GetOuterUWindowsClient();
	PlaceOnMonitor = 1;
	if( BlitFlags & BLIT_Fullscreen )
	{
		// Full screen again, at the configured size, which may be the new
		// display's own.
		if( RenDev )
			RenDev->SetRes( Client->FullscreenViewportX, Client->FullscreenViewportY, ColorBytes, 1 );
	}
	else
	{
		SDL_DisplayID Display = DisplayOfMonitor( Client->Monitor );
		SDL_SetWindowPosition( Window, SDL_WINDOWPOS_CENTERED_DISPLAY(Display), SDL_WINDOWPOS_CENTERED_DISPLAY(Display) );
	}
	unguard;
}

//
// Captures the mouse, which hides the cursor and reports only its movement,
// or gives it back where it was captured. Clip keeps the cursor inside the
// window.
//
void UWindowsViewport::SetMouseCapture( UBOOL Capture, UBOOL Clip, UBOOL OnlyFocus )
{
	guard(UWindowsViewport::SetMouseCapture);
	bWindowsMouseAvailable = !Capture;
	if( !Window )
		return;

	// The window may have to have the focus.
	if( OnlyFocus && SDL_GetKeyboardFocus()!=Window )
		return;

	// A captured mouse must stay in the window, or the focus goes.
	Clip |= Capture;
	if( Capture && !Captured )
	{
		SDL_GetGlobalMouseState( &SavedCursorX, &SavedCursorY );
		SDL_SetWindowRelativeMouseMode( Window, true );
		Captured = 1;
	}
	else if( !Capture && Captured )
	{
		SDL_SetWindowRelativeMouseMode( Window, false );
		SDL_WarpMouseGlobal( SavedCursorX, SavedCursorY );
		Captured = 0;
	}
	SDL_SetWindowMouseGrab( Window, Clip!=0 );
	unguard;
}

//
// Sends a joystick axis to the engine. Delta is 0 to 65535, centered.
//
UBOOL UWindowsViewport::JoystickInputEvent( FLOAT Delta, EInputKey Key, FLOAT Scale, UBOOL DeadZone )
{
	guard(UWindowsViewport::JoystickInputEvent);
	Delta = (Delta-32768.0)/32768.0;
	if( DeadZone )
	{
		if( Delta > 0.2 )
			Delta = (Delta - 0.2) / 0.8;
		else if( Delta < -0.2 )
			Delta = (Delta + 0.2) / 0.8;
		else
			Delta = 0.0;
	}
	return CauseInputEvent( Key, IST_Axis, Scale * Delta );
	unguard;
}

//
// Reads the joystick, and brings the engine's idea of which keys are down
// in line with the keyboard's: releases what is no longer down and, if
// Reset (with the focus), presses what is.
//
void UWindowsViewport::UpdateInput( UBOOL Reset )
{
	guard(UWindowsViewport::UpdateInput);
	BYTE Processed[256];
	appMemzero( Processed, sizeof(Processed) );

	// A gamepad: its buttons and triggers as the 16 joystick buttons, in an
	// order that suits the retail bindings (DefUser.ini): the right trigger
	// fires, the left alt-fires, south jumps, east ducks, north is the next
	// weapon, the shoulders and west go through the inventory. The left
	// stick is X and Y (strafe and move), the right U and V (turn and look),
	// the triggers Z and R, and the pad the hat (weapons).
	UWindowsClient* Client = GetOuterUWindowsClient();
	if( SDL_Gamepad* Pad = Client->Gamepad )
	{
		enum { TRIGGER_Left=-2, TRIGGER_Right=-1 };
		static const INT Buttons[16] =
		{
			TRIGGER_Right,						SDL_GAMEPAD_BUTTON_SOUTH,
			TRIGGER_Left,						SDL_GAMEPAD_BUTTON_EAST,
			SDL_GAMEPAD_BUTTON_NORTH,			SDL_GAMEPAD_BUTTON_GUIDE,
			SDL_GAMEPAD_BUTTON_BACK,			SDL_GAMEPAD_BUTTON_START,
			SDL_GAMEPAD_BUTTON_LEFT_STICK,		SDL_GAMEPAD_BUTTON_RIGHT_STICK,
			SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,	SDL_GAMEPAD_BUTTON_WEST,
			SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,	SDL_GAMEPAD_BUTTON_MISC1,
			SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,	SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
		};
		for( INT i=0; i<ARRAY_COUNT(Buttons); i++ )
		{
			// A trigger is down past half way.
			UBOOL Down
			=	Buttons[i]==TRIGGER_Left	? SDL_GetGamepadAxis( Pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER  ) > 16384
			:	Buttons[i]==TRIGGER_Right	? SDL_GetGamepadAxis( Pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ) > 16384
			:	SDL_GetGamepadButton( Pad, (SDL_GamepadButton)Buttons[i] );
			if( !Input->KeyDown(IK_Joy1+i) && Down )
				CauseInputEvent( IK_Joy1+i, IST_Press );
			else if( Input->KeyDown(IK_Joy1+i) && !Down )
				CauseInputEvent( IK_Joy1+i, IST_Release );
			Processed[IK_Joy1+i] = 1;
		}
		// A gamepad's sticks rest a little off center, so all its axes have the
		// dead zone, whatever the ini says (its right stick's, DeadZoneRUV, is off).
		FLOAT Vertical = Client->InvertVertical ? 1.0 : -1.0;
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_LEFTX)+32768.0,        IK_JoyX, Client->ScaleXYZ,            1 );
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_LEFTY)+32768.0,        IK_JoyY, Client->ScaleXYZ * Vertical, 1 );
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)+32768.0, IK_JoyZ, Client->ScaleXYZ,            1 );
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)+32768.0,IK_JoyR, Client->ScaleRUV,            1 );
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_RIGHTX)+32768.0,       IK_JoyU, Client->ScaleRUV,            1 );
		JoystickInputEvent( SDL_GetGamepadAxis(Pad,SDL_GAMEPAD_AXIS_RIGHTY)+32768.0,       IK_JoyV, Client->ScaleRUV * Vertical, 1 );
		static const SDL_GamepadButton Pads[4] = { SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT };
		static const INT PadKeys[4] = { IK_JoyPovUp, IK_JoyPovDown, IK_JoyPovLeft, IK_JoyPovRight };
		for( INT i=0; i<4; i++ )
			if( SDL_GetGamepadButton(Pad,Pads[i]) )
			{
				if( !Input->KeyDown(PadKeys[i]) )
					CauseInputEvent( PadKeys[i], IST_Press );
				Processed[PadKeys[i]] = 1;
			}
	}

	// Any other joystick: up to 16 buttons, six axes and a hat.
	else if( SDL_Joystick* Joy = Client->Joystick )
	{
		INT Buttons = Min( SDL_GetNumJoystickButtons(Joy), 16 );
		for( INT i=0; i<Buttons; i++ )
		{
			UBOOL Down = SDL_GetJoystickButton( Joy, i );
			if( !Input->KeyDown(IK_Joy1+i) && Down )
				CauseInputEvent( IK_Joy1+i, IST_Press );
			else if( Input->KeyDown(IK_Joy1+i) && !Down )
				CauseInputEvent( IK_Joy1+i, IST_Release );
			Processed[IK_Joy1+i] = 1;
		}
		INT Axes = SDL_GetNumJoystickAxes( Joy );
		FLOAT Vertical = Client->InvertVertical ? 1.0 : -1.0;
		if( Axes>0 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,0)+32768.0, IK_JoyX, Client->ScaleXYZ,            Client->DeadZoneXYZ );
		if( Axes>1 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,1)+32768.0, IK_JoyY, Client->ScaleXYZ * Vertical, Client->DeadZoneXYZ );
		if( Axes>2 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,2)+32768.0, IK_JoyZ, Client->ScaleXYZ,            Client->DeadZoneXYZ );
		if( Axes>3 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,3)+32768.0, IK_JoyR, Client->ScaleRUV,            Client->DeadZoneRUV );
		if( Axes>4 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,4)+32768.0, IK_JoyU, Client->ScaleRUV,            Client->DeadZoneRUV );
		if( Axes>5 ) JoystickInputEvent( SDL_GetJoystickAxis(Joy,5)+32768.0, IK_JoyV, Client->ScaleRUV * Vertical, Client->DeadZoneRUV );
		if( SDL_GetNumJoystickHats(Joy)>0 )
		{
			INT Key = IK_None;
			switch( SDL_GetJoystickHat(Joy,0) )
			{
				case SDL_HAT_UP:	Key = IK_JoyPovUp;    break;
				case SDL_HAT_DOWN:	Key = IK_JoyPovDown;  break;
				case SDL_HAT_LEFT:	Key = IK_JoyPovLeft;  break;
				case SDL_HAT_RIGHT:	Key = IK_JoyPovRight; break;
			}
			if( Key!=IK_None )
			{
				if( !Input->KeyDown(Key) )
					CauseInputEvent( Key, IST_Press );
				Processed[Key] = 1;
			}
		}
	}

	// The keys and mouse buttons.
	BYTE Down[256];
	KeysDown( Down );
	Reset = Reset && Window && SDL_GetKeyboardFocus()==Window;
	for( INT i=0; i<256; i++ )
	{
		if( Processed[i] )
			continue;
		if( !Input->KeyDown(i) )
		{
			if( Reset && Down[i] )
				CauseInputEvent( i, IST_Press );
		}
		else if( !Down[i] )
			CauseInputEvent( i, IST_Release );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The window's events.
-----------------------------------------------------------------------------*/

//
// Handles an event of the viewport's window.
//
void UWindowsViewport::HandleEvent( const SDL_Event& Event )
{
	guard(UWindowsViewport::HandleEvent);
	UWindowsClient* Client = GetOuterUWindowsClient();
	if( HoldCount || Client->Viewports.FindItemIndex(this)==INDEX_NONE || !Actor )
		return;
	switch( Event.type )
	{
		case SDL_EVENT_KEY_DOWN:
		{
			BYTE Key = KeyOfScancode( Event.key.scancode );

			// Alt-Enter, or a key for the engine.
			if( Key==IK_Enter && (Event.key.mod & SDL_KMOD_ALT) )
			{
				if( !Event.key.repeat )
					ToggleFullscreen();
			}
			else if( CauseInputEvent( Key, IST_Press ) )
			{
				// Nothing else would redraw the viewport.
				if( !IsRealtime() )
					Repaint( 1 );
			}

			// Windows typed these as characters too (WM_CHAR); text input
			// leaves them out.
			if( Key==IK_Backspace || Key==IK_Tab || Key==IK_Escape )
				if( GHarness.RealKey( this, Key ) && Client->Engine->Key( this, (EInputKey)Key ) && !IsRealtime() )
					Repaint( 1 );
			break;
		}
		case SDL_EVENT_KEY_UP:
		{
			if( CauseInputEvent( KeyOfScancode(Event.key.scancode), IST_Release ) && !IsRealtime() )
				Repaint( 1 );
			break;
		}
		case SDL_EVENT_TEXT_INPUT:
		{
			// Each character, in the game's encoding.
			TCHAR Text[256];
			appFromUtf8( Event.text.text, Text, ARRAY_COUNT(Text) );
			for( TCHAR* Ch=Text; *Ch; Ch++ )
			{
				EInputKey Key = (EInputKey)(BYTE)*Ch;
				if( Key!=IK_Enter && GHarness.RealKey( this, Key ) && Client->Engine->Key( this, Key ) && !IsRealtime() )
					Repaint( 1 );
			}
			break;
		}
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		{
			INT Button = Event.button.button==SDL_BUTTON_LEFT ? 0 : Event.button.button==SDL_BUTTON_RIGHT ? 1 : Event.button.button==SDL_BUTTON_MIDDLE ? 2 : -1;
			if( Button<0 )
				break;
			static const EInputKey Keys[3] = { IK_LeftMouse, IK_RightMouse, IK_MiddleMouse };
			MovedSinceClick[Button] = 0;
			CauseInputEvent( Keys[Button], IST_Press );
			SetDrag( 1 );
			break;
		}
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			INT Button = Event.button.button==SDL_BUTTON_LEFT ? 0 : Event.button.button==SDL_BUTTON_RIGHT ? 1 : Event.button.button==SDL_BUTTON_MIDDLE ? 2 : -1;
			if( Button<0 )
				break;
			static const EInputKey Keys[3]    = { IK_LeftMouse, IK_RightMouse, IK_MiddleMouse };
			static const DWORD     Buttons[3] = { MOUSE_Left,   MOUSE_Right,   MOUSE_Middle   };
			CauseInputEvent( Keys[Button], IST_Release );

			// The last button lets go of the mouse.
			if
			(	!Input->KeyDown(IK_LeftMouse)
			&&	!Input->KeyDown(IK_MiddleMouse)
			&&	!Input->KeyDown(IK_RightMouse)
			&&	!(BlitFlags & BLIT_Fullscreen) )
				SetDrag( 0 );

			// A click, unless the mouse moved meanwhile.
			if
			(	!(BlitFlags & BLIT_Fullscreen)
			&&	SizeX && SizeY
			&&	!(MovedSinceClick[0] || MovedSinceClick[1] || MovedSinceClick[2]) )
			{
				FLOAT Density = PixelDensity();
				Client->Engine->Click( this, Buttons[Button], Event.button.x * Density, Event.button.y * Density );
				if( !IsRealtime() )
					Repaint( 1 );
			}
			MovedSinceClick[Button] = 0;
			break;
		}
		case SDL_EVENT_MOUSE_WHEEL:
		{
			INT Notches = Event.wheel.integer_y;
			if( Event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED )
				Notches = -Notches;
			if( Notches )
			{
				// Windows' units: 120 a notch.
				CauseInputEvent( IK_MouseW, IST_Axis, Notches*120 );
				EInputKey Key = Notches<0 ? IK_MouseWheelDown : IK_MouseWheelUp;
				CauseInputEvent( Key, IST_Press );
				CauseInputEvent( Key, IST_Release );
			}
			break;
		}
		case SDL_EVENT_MOUSE_MOTION:
		{
			// Where it is in the frame's pixels.
			FLOAT Density = PixelDensity();
			ClickX = Event.motion.x * Density;
			ClickY = Event.motion.y * Density;
			if( !Captured && !(BlitFlags & BLIT_Fullscreen) )
			{
				// The cursor is the player's: where it is.
				Client->Engine->MousePosition( this, ButtonFlags(), ClickX, ClickY );
				if( bShowWindowsMouse && SelectedCursor<=6 )
					SDL_SetCursor( Cursors[SelectedCursor] );
				break;
			}

			// Captured: how far it moved.
			FLOAT DX = Event.motion.xrel, DY = Event.motion.yrel;
			if( DX || DY )
			{
				Client->Engine->MouseDelta( this, ButtonFlags(), DX, DY );
				if( Abs(DX)+Abs(DY)>4 )
				{
					SDL_MouseButtonFlags Held = Event.motion.state;
					if( Held & SDL_BUTTON_LMASK ) MovedSinceClick[0] = 1;
					if( Held & SDL_BUTTON_RMASK ) MovedSinceClick[1] = 1;
					if( Held & SDL_BUTTON_MMASK ) MovedSinceClick[2] = 1;
				}
				if( DX ) CauseInputEvent( IK_MouseX, IST_Axis, +DX );
				if( DY ) CauseInputEvent( IK_MouseY, IST_Axis, -DY );
				if( !IsRealtime() )
				{
					if( Input->KeyDown(IK_Space) )
						for( INT i=0; i<Client->Viewports.Num(); i++ )
							Client->Viewports(i)->Repaint( 1 );
					else
						Repaint( 1 );
				}
			}
			break;
		}
		case SDL_EVENT_WINDOW_EXPOSED:
		{
			if( BlitFlags & BLIT_HardwarePaint )
				Repaint( 1 );
			break;
		}
		case SDL_EVENT_WINDOW_RESIZED:
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		{
			// The player sized the window, or moved it to a display of
			// another pixel density. (Its own changes come back here too,
			// with the size it already has.)
			INT NewX = 0, NewY = 0, PixelsX = 0, PixelsY = 0;
			SDL_GetWindowSize( Window, &NewX, &NewY );
			SDL_GetWindowSizeInPixels( Window, &PixelsX, &PixelsY );
			if( PixelDensity()==1.f )
				PixelsX = NewX, PixelsY = NewY;
			if( (BlitFlags & BLIT_Fullscreen) || Minimized || (PixelsX==SizeX && PixelsY==SizeY) )
				break;
			if( RenDev && (BlitFlags & (BLIT_Vulkan|BLIT_D3D12)) )
				RenDev->SetRes( NewX, NewY, ColorBytes, 0 );
			else
				ResizeViewport( BlitFlags|BLIT_NoWindowChange, NewX, NewY, ColorBytes );
			break;
		}
		case SDL_EVENT_WINDOW_MAXIMIZED:
		{
			// The biggest window is the full screen.
			SDL_RestoreWindow( Window );
			if( !(BlitFlags & BLIT_Fullscreen) )
				ToggleFullscreen();
			break;
		}
		case SDL_EVENT_WINDOW_RESTORED:
		{
			// Back to full screen, which losing the focus left.
			if( Minimized )
			{
				Minimized = 0;
				ToggleFullscreen();
			}
			break;
		}
		case SDL_EVENT_WINDOW_FOCUS_LOST:
		{
			SetMouseCapture( 0, 0, 0 );
			// A test run neither pauses nor forgets the keys.
			if( GIsRunning && !GHarness.Active )
				Exec( TEXT("SETPAUSE 1"), *this );
			SetDrag( 0 );
			if( GHarness.Active )
				GHarness.LoseFocus( this );
			else
				Input->ResetInput();
			if( BlitFlags & BLIT_Fullscreen )
			{
				debugf( TEXT("Focus lost while full screen") );
				EndFullscreen();
				HoldCount++;
				SDL_MinimizeWindow( Window );
				HoldCount--;
				Minimized = 1;
			}
			Client->MakeCurrent( NULL );
			break;
		}
		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		{
			if( !GHarness.Active )
			{
				Exec( TEXT("SETPAUSE 0"), *this );
				Input->ResetInput();
			}
			Client->MakeCurrent( this );
			SetModeCursor();
			break;
		}
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
		{
			// The player closed the window: the viewport goes too. The game
			// ends when it has none left (UGameEngine::Tick).
			if( !Closing )
			{
				CloseWindow();
				delete this;
			}
			break;
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
