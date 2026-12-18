/*=============================================================================
	SDLDrv.h: the client and its viewports, over SDL3 (PLAN.md M11).

	This replaces WinDrv, but keeps its package and class names: the client
	is still WinDrv.WindowsClient and a viewport WinDrv.WindowsViewport. The
	retail inis name the client as the ViewportManager and keep its settings
	under [WinDrv.WindowsClient], and the menus (UMenu.u) set its joystick
	options by that name; none of that data can change (M12).

	What went with WinDrv's Win32 code: DirectDraw and the software device's
	frame buffer (VulkanDrv draws in the window, full screen too), DirectInput
	(SDL's relative mouse mode takes its place), the editor's menus and
	cursors, and the preferences window.
=============================================================================*/

#ifndef _INC_SDLDRV
#define _INC_SDLDRV

// SDL first, so the engine's macros can't reach into its headers.
#include <SDL3/SDL.h>
#include "Engine.h"
#include "UnRender.h"

class UWindowsViewport;

// The render devices the game is built with, as the ini names them, in the
// order the viewport tries them when the ini's can't start. The first is
// the default: Direct3D 12 on Windows, then Vulkan; Vulkan alone elsewhere
// (PLAN.md M77). NullDrv, which draws nothing, isn't one.
inline const TCHAR* const GHardwareRenderDevices[] =
{
#if _WIN32
	TEXT("D3D12Drv.D3D12RenderDevice"),
#endif
	TEXT("VulkanDrv.VulkanRenderDevice"),
};

// The property of a viewport's window that points back to the viewport.
#define VIEWPORT_PROPERTY "Defiant.Viewport"

/*-----------------------------------------------------------------------------
	UWindowsClient.
-----------------------------------------------------------------------------*/

//
// The client: SDL's video and joystick subsystems, and the viewports.
//
class DLL_EXPORT UWindowsClient : public UClient
{
	DECLARE_CLASS(UWindowsClient,UClient,CLASS_Transient|CLASS_Config,WinDrv)

	// Configuration.
	BITFIELD		UseJoystick GCC_BASE(UClient);
	BITFIELD		StartupFullscreen;
	BITFIELD		DeadZoneXYZ;
	BITFIELD		DeadZoneRUV;
	BITFIELD		InvertVertical;
	BITFIELD		UseGamepad;			// A gamepad SDL knows the layout of, even without UseJoystick.
	BITFIELD		RawMouse;			// The mouse's own motion, without the desktop's acceleration.
	FLOAT			ScaleXYZ;
	FLOAT			ScaleRUV;
	INT				Monitor;			// The display the game opens on: 0 the primary, else 1 on in SDL's order.

	// Variables.
	SDL_Joystick*	Joystick;
	SDL_Gamepad*	Gamepad;			// The joystick as a gamepad, when SDL knows its layout.
	UBOOL			JoysticksStarted;	// SDL's gamepad subsystem is running.
	INT				PlacedMonitor;		// The Monitor the windows were last put on.

	// Constructors.
	UWindowsClient();
	void StaticConstructor();

	// UObject interface.
	void Destroy();
	void PostEditChange();
	void ShutdownAfterError();

	// UClient interface.
	void Init( UEngine* InEngine );
	void ShowViewportWindows( DWORD ShowFlags, INT DoShow );
	void EnableViewportWindows( DWORD ShowFlags, INT DoEnable );
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	void Tick();
	void MakeCurrent( UViewport* InViewport );
	class UViewport* NewViewport( const FName InName );

	// UWindowsClient interface.
	void OpenJoystick();
	void CloseJoystick();
};

/*-----------------------------------------------------------------------------
	UWindowsViewport.
-----------------------------------------------------------------------------*/

//
// A viewport in a window of its own, or full screen; or, temporary, only in
// memory.
//
class DLL_EXPORT UWindowsViewport : public UViewport
{
	DECLARE_CLASS(UWindowsViewport,UViewport,CLASS_Transient,WinDrv)
	DECLARE_WITHIN(UWindowsClient)

	// The window.
	SDL_Window*		Window GCC_BASE(UViewport);
	UBOOL			Closing;			// Its window is being destroyed.
	INT				HoldCount;			// Nonzero while the viewport changes; nothing draws then.
	DWORD			BlitFlags;
	UBOOL			Minimized;			// Left full screen when it lost the focus, to go back when restored.
	UBOOL			PlaceOnMonitor;		// Going full screen puts it on the client's Monitor, not where it is.

	// The mouse.
	UBOOL			Captured;			// Relative mode: the cursor is hidden and held.
	FLOAT			SavedCursorX;		// Where the cursor was when it was captured,
	FLOAT			SavedCursorY;		// on the desktop.
	UBOOL			MovedSinceClick[3];	// The mouse moved too far while a button was down
										// for its release to count as a click: left, right, middle.
	SDL_Cursor*		Cursors[7];			// The game's (SelectedCursor) and the busy one.
	FLOAT			ClickX, ClickY;		// Where the mouse is in the window.

	// What to restore after full screen.
	INT				SavedWindowX, SavedWindowY;
	INT				SavedColorBytes;
	INT				SavedCaps;
	INT				DesktopColorBytes;

	// Constructor.
	UWindowsViewport();

	// UObject interface.
	void Destroy();
	void ShutdownAfterError();

	// UViewport interface.
	UBOOL Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData=NULL, INT* HitSize=0 );
	void Unlock( UBOOL Blit );
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
	UBOOL ResizeViewport( DWORD BlitFlags, INT NewX=INDEX_NONE, INT NewY=INDEX_NONE, INT NewColorBytes=INDEX_NONE );
	UBOOL IsFullscreen();
	void Repaint( UBOOL Blit );
	void SetModeCursor();
	void UpdateWindowFrame();
	void OpenWindow( DWORD ParentWindow, UBOOL Temporary, INT NewX, INT NewY, INT OpenX, INT OpenY );
	void CloseWindow();
	void UpdateInput( UBOOL Reset );
	void* GetWindow();
	void SetMouseCapture( UBOOL Capture, UBOOL Clip, UBOOL FocusOnly );

	// UWindowsViewport interface.
	void HandleEvent( const SDL_Event& Event );
	void ToggleFullscreen();
	void EndFullscreen();
	void TryRenderDevice( const TCHAR* ClassName, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	UBOOL CauseInputEvent( INT iKey, EInputAction Action, FLOAT Delta=0.0 );
	UBOOL JoystickInputEvent( FLOAT Delta, EInputKey Key, FLOAT Scale, UBOOL DeadZone );
	DWORD ButtonFlags();
	FLOAT PixelDensity();
	void DesktopSize( INT& X, INT& Y );
	void MoveToMonitor();
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
