/*=============================================================================
	UnSettings.h: the settings overlay (PLAN.md M85).

	The newer settings, which the retail menus can't show, on pages drawn
	over everything as the METRICS overlay is. The SETTINGS command opens
	and closes it; while it is open it pauses the game and takes every
	input before the console. A change is saved at once, and takes effect
	at once, when the overlay closes (the render device starts again in
	place), or when the game starts again, as each line says. It is no
	script class: nothing in it is seen by a package's layout.
=============================================================================*/

class ENGINE_API FSettingsOverlay
{
public:
	FSettingsOverlay();

	// Opening and closing. Open takes the page by number or name.
	UBOOL IsOpen() const { return Viewport!=NULL; }
	void Open( UViewport* InViewport, const TCHAR* PageName=NULL );
	void Close();

	// Input, while open: every key, button and axis, and the cursor's
	// place when the mouse is free. True if it was taken.
	UBOOL InputEvent( UViewport* InViewport, EInputKey Key, EInputAction Action, FLOAT Delta );
	void MousePosition( UViewport* InViewport, FLOAT X, FLOAT Y );

	// Draws it over the finished frame (URender::PostRender, after the
	// METRICS overlay). The first call opens it if the command line asks
	// (-opensettings or -opensettings=Page), for the harness's pictures.
	void PostRender( FSceneNode* Frame );

private:
	enum { MAX_ROWS=16 };

	UViewport*		Viewport;			// The viewport it is open on, or NULL.
	INT				Page;				// The page shown.
	INT				Selected;			// The line picked: 0 is the pages, 1 on the settings.
	UBOOL			Paused;				// It paused the game, and unpauses it on closing.
	ALevelInfo*		PauseChecked;		// The level it last paused, or chose not to.
	UBOOL			RestartDevice;		// A setting waits for the device to start again.
	UBOOL			RestartGame;		// A setting waits for the game to start again.
	UBOOL			CheckedCommandLine;
	FLOAT			CursorX, CursorY;	// The mouse, in the frame's pixels.
	UBOOL			CursorMoved;		// The mouse has moved since it opened.
	EInputKey		SwallowRelease;		// The key that closed it, whose release it takes too.

	// Where the last frame drew the lines and the pages' names, for the mouse.
	INT				NumRows;
	FLOAT			RowTop[MAX_ROWS], RowBottom[MAX_ROWS];
	FLOAT			TabLeft[8], TabRight[8];
	FLOAT			PanelLeft, PanelRight;

	// The textures it draws with: a grey that darkens what it modulates,
	// and white, for the cursor.
	UTexture*		Shade;
	UTexture*		White;

	void KeepPaused();
	void SelectRow( INT Delta );
	void ChangePage( INT Delta );
	void Change( INT Delta );
	INT RowAt( FLOAT X, FLOAT Y, INT* Tab ) const;
	void Draw( UCanvas* Canvas );
};

ENGINE_API extern FSettingsOverlay GSettingsOverlay;
