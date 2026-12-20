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

/*-----------------------------------------------------------------------------
	The options dialog's Advanced tab (PLAN.md M95).

	The overlay's settings, on a tab of the retail options dialog (UMenu's
	DS9_OptionsClientWindow), which this adds and runs from native code. It
	makes the page and its controls by calling UWindow's own script
	functions, so no script class is needed. Script never tells it of a
	change, since the controls' notifications go to script that doesn't
	know them, so each tick the dialog is open it reads each control: what
	the player changed is saved, as the overlay saves it, and what changed
	elsewhere is shown. Settings a device takes when it starts take effect
	when the dialog closes.
-----------------------------------------------------------------------------*/

struct FSetting;

class ENGINE_API FSettingsMenu
{
public:
	FSettingsMenu();

	// Each tick, before the frame is drawn: adds the tab to an options
	// dialog that hasn't got it, and while the dialog is open, keeps the
	// tab and the settings in step. On its first tick of a level a second
	// old, the command line may ask for the dialog to open on a tab
	// (-openoptions=Tab), for the harness's pictures.
	void Tick( UViewport* Viewport );

	// Whether a window the canvas draws for is one of the tab's greyed
	// controls, or part of one. The options' look draws all their text in
	// white, so the canvas dims what they draw instead.
	UBOOL Dims( UObject* Window ) const;

private:
	// A setting's line on the tab.
	struct FLine
	{
		const FSetting*	Setting;
		UObject*		Control;	// A UWindowCheckbox or a UWindowComboControl.
		UBOOL			Checkbox;	// Which of the two.
		FString			Shown;		// The value it shows, as the ini has it.
		UBOOL			Greyed;		// It can't be changed now.
		FLine() : Setting(NULL), Control(NULL), Checkbox(0), Greyed(0) {}
	};

	UObject*		Dialog;			// The DS9_OptionsClientWindow the tab is on.
	UObject*		Tab;			// The tab: its UWindowPageControlPage.
	UObject*		Client;			// The page's client area, which has the controls.
	TArray<FLine>	Lines;
	UBOOL			WasOpen;		// The dialog was open last tick.
	UBOOL			RestartDevice;	// A setting waits for the device to start again.
	UBOOL			RestartGame;	// A setting waits for the game to start again.
	UBOOL			CheckedCommandLine;
	FString			OpenOn;			// The tab -openoptions asked for, until it is shown.
	INT				GreyedLines;	// How many lines are greyed.
	UClass*			WindowClass;	// UWindowWindow, and where a window keeps
	INT				ParentOfs;		// its ParentWindow, while the tab is there.

	UObject* FindDialog( UViewport* Viewport, UBOOL& Open );
	void AddTab( UViewport* Viewport, UObject* InDialog );
	void Show( UViewport* Viewport, FLine& Line, const FString& Value );
	void Update( UViewport* Viewport );
};

ENGINE_API extern FSettingsMenu GSettingsMenu;
