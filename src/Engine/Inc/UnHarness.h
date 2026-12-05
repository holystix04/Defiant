/*=============================================================================
	UnHarness.h: the test harness (PLAN.md §8, phase 1; §9).

	Instrumentation for the screenshot and replay tests. It is off unless
	the command line asks for it, and then the run becomes repeatable:
	  - every tick has the same length, and the game's clock (appSeconds,
	    appSystemTime) is a virtual one that moves by that length only;
	  - the C runtime's random generator starts from a fixed seed;
	  - focus changes neither pause the game nor reset its input;
	  - the real input devices are ignored, except while recording.

	On top of that, a run can:
	  - record every input event that reaches the engine, by frame, or
	    replay such a recording in place of the real devices;
	  - write every actor's state at the end of each frame;
	  - put the camera at fixed places and save what it sees;
	  - save every frame's pixels, for a video.

	Command-line parameters (paths are relative to System/):
	  HARNESSRECORD=file    record the input into file
	  HARNESSREPLAY=file    replay the input recorded in file
	  HARNESSSTATE=file     write the actors' state each frame (what changed)
	  HARNESSVIDEO=file     write each frame's pixels (BGRA, top row first)
	  HARNESSSHOTS=file     take the screenshots file lists; when it does not
	                        exist, choose cameras from the map and write it
	  HARNESSSHOTDIR=dir    where the screenshots go (default: System/)
	  HARNESSSHOTCOUNT=n    how many cameras to choose (default 6)
	  HARNESSFRAMES=n       stop after n frames
	  HARNESSRATE=n         ticks per second (default 30)
	  HARNESSSEED=n         the random seed (default 1)
	  -HARNESSREALTIME      pace the ticks in real time (on when recording)
	  -HARNESS              just the repeatable run
	A replay takes its tick rate and seed from the recording.
=============================================================================*/

// One input event that reached the engine.
struct FHarnessEvent
{
	INT		Frame;		// The frame it arrived in, from 1.
	BYTE	Phase;		// 'T' while the player's input was read during the tick, else 'P'.
	BYTE	Type;		// 'I' a key, button or axis (InputEvent), 'K' a typed character (Key).
	BYTE	Done;		// Replayed already.
	INT		Key;
	INT		Action;
	FLOAT	Delta;
};

// One camera of a screenshot run.
struct FHarnessShot
{
	INT			Frame;		// Captured at the end of this frame.
	TCHAR		Name[64];
	FVector		Location;
	FRotator	Rotation;
};

//
// The harness. There is one, GHarness.
//
class ENGINE_API FHarness
{
public:
	// Real time the current frame began, for pacing.
	DOUBLE	FrameStart;

	// Switches.
	UBOOL	Active;			// Any test run.
	UBOOL	Recording;
	UBOOL	Replaying;
	UBOOL	Realtime;

	// The run.
	FLOAT	Rate;			// Ticks per second.
	INT		Seed;
	INT		Frame;			// The current frame, from 1; 0 before the main loop.
	INT		MaxFrames;		// Stop after this frame; 0 for no limit.
	BYTE	Phase;			// Where input arriving now comes from: 'T' or 'P'.

	// Input.
	FArchive*				RecordAr;
	TArray<FHarnessEvent>	Events;
	INT						FirstEvent;	// The first event of the current frame or later.
	INT						LastFrame;	// The recording's last frame.

	// Output.
	FArchive*	StateAr;
	TArray<DWORD> StateCrcs;	// The CRC of each actor's last line, by index,
	TArray<BYTE>  StateSeen;	// for the actors that had one.
	FArchive*	VideoAr;
	FColor*		VideoBuffer;
	INT			VideoSizeX, VideoSizeY;

	// Screenshots.
	TArray<FHarnessShot>	Shots;
	FString					ShotFile;
	FString					ShotDir;
	UBOOL					AutoShots;	// Choose the cameras at ShotStart.
	INT						ShotStart;	// The frame the cameras are chosen at.
	INT						ShotCount;	// How many to choose.
	INT						ShotSettle;	// Frames a camera is held before its capture.
	INT						ShotsTaken;

	// Structors.
	FHarness();

	// Called by the launcher.
	void Init( const TCHAR* CmdLine );
	void Exit();
	FLOAT BeginFrame( UEngine* Engine );
	void Pace();
	void PumpInput( UEngine* Engine );
	void EndFrame( UEngine* Engine );

	// Called by the viewport.
	UBOOL RealInput( UViewport* Viewport, INT Key, INT Action, FLOAT Delta );
	UBOOL RealKey( UViewport* Viewport, INT Key );
	UBOOL TickInput( UViewport* Viewport );
	void LoseFocus( UViewport* Viewport );

	// Called by UGameEngine::Draw.
	UBOOL ViewOverride( FVector& Location, FRotator& Rotation );

private:
	void Inject( UViewport* Viewport, BYTE InPhase );
	void Record( BYTE Type, INT Key, INT Action, FLOAT Delta );
	void LoadRecording( const TCHAR* Filename );
	void LoadShots();
	void ChooseShots( ULevel* Level );
	void WriteState( ULevel* Level );
	void WriteVideo( UViewport* Viewport );
	FHarnessShot* CurrentShot();
};

extern ENGINE_API FHarness GHarness;

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
