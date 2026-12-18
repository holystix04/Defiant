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

	The benchmark (PLAN.md M93, UnBenchmark.cpp) is a test run of its own:
	  -BENCHMARK            measure frame times at cameras on a list of
	                        maps, in each ray tracing mode, and stop
	  BENCHMAPS=a,b,...     the maps (default: a list of eight)
	  BENCHCAMERAS=n        cameras a map (default 4)
	  BENCHFRAMES=n         frames measured in each mode (default 120)
	  BENCHWARM=n           frames of a mode before those (default 20)
	  BENCHMODES=a,b,...    the modes, of those it has (default: all)
	  BENCHPICTURES=n       pairs of pictures written where two modes that
	                        should draw the same don't (default 8)
	  BENCHDEVICE=class     the render device (default VulkanDrv's, which
	                        is the one that traces rays)
	Its results are the log's "Benchmark:" lines; without LOG=, the log of
	such a run is Benchmark.log.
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
	UBOOL	Benchmark;		// The run is the benchmark's (GBenchmark).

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

	// Cameras for a map, Count at the most: where and which way, with
	// names; their frames are left 0.
	void ChooseCameras( ULevel* Level, INT Count, TArray<FHarnessShot>& Cameras );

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

//
// The benchmark: on each of its maps, at each of a few cameras, with the
// game paused, the frames of each ray tracing mode are timed, and what the
// modes that should draw the same picture draw is compared. There is one,
// GBenchmark, which the harness runs.
//
class ENGINE_API FBenchmark
{
public:
	FBenchmark();
	void Init( const TCHAR* CmdLine );
	void EndFrame( UEngine* Engine, UViewport* Viewport, ULevel* Level );
	UBOOL ViewOverride( FVector& Location, FRotator& Rotation );

	// The frames being drawn are compared with each other: the viewport's
	// clock stands still for them, so that no texture goes on to its next
	// frame, and none that makes itself up as it goes makes anything new.
	UBOOL HoldsClock;

private:
	// Where the run is.
	enum EState
	{
		BENCH_Start,	// Before the first map.
		BENCH_Travel,	// Waiting for the map.
		BENCH_Settle,	// On the map, letting it start.
		BENCH_Measure,	// At a camera, in a mode.
		BENCH_Done,
	};
	INT						State;
	INT						StateFrames;	// Frames in this state.
	TArray<FString>			Maps;
	INT						iMap;
	ULevel*					FromLevel;		// The level the travel left, to tell the new one from.
	TArray<FHarnessShot>	Cameras;
	INT						iCamera, iMode;
	TArray<INT>				Modes;			// The modes that run, in their order; one, if the device traces no rays.
	TArray<FString>			ModeNames;		// Those BENCHMODES= asked for.
	UBOOL					Traces;			// The device traces rays.
	INT						MaxPictures;
	INT						ModeFrame;		// Frames in this mode at this camera.
	DOUBLE					LastTime;		// When the last frame ended, in real seconds.
	INT						Results;

	// Settings.
	INT						NumCameras, WarmFrames, Frames;

	// The mode's frames.
	TArray<FLOAT>			FrameMs, GpuMs, BuildMs, WaitMs;
	TCHAR					Stats[1024];
	INT						Twin;			// The mode this one should draw the same picture as, or none.
	TArray<FColor>			Own[2];			// Two frames of the mode, after the timed ones,
	TArray<FColor>			Other[2];		// and two of its twin, one before them and one after.
	INT						ShotX, ShotY;	// Their size.
	INT						Pictures;		// Pairs of pictures written so far,
	INT						PictureMap, PictureCamera;	// and where the last was taken: a camera gives one.

	void NextMap( UEngine* Engine, UViewport* Viewport, ULevel* Level );
	void SetMode( UViewport* Viewport, INT Mode );
	void BeginMode( UViewport* Viewport );
	void EndMode( ULevel* Level );
};

extern ENGINE_API FBenchmark GBenchmark;

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
