/*=============================================================================
	UnHarness.cpp: the test harness. UnHarness.h says what it does.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include <stdio.h>
#include <stdlib.h>

ENGINE_API FHarness GHarness;

// The first line of a recording, and the version of its format.
#define HARNESS_MAGIC TEXT("DS9HARNESS")
#define HARNESS_VERSION 1

// Where the virtual clock starts.
#define HARNESS_START_SECONDS 100.0

/*-----------------------------------------------------------------------------
	Helpers.
-----------------------------------------------------------------------------*/

// A float's bits, so that it is written exactly.
static inline DWORD FloatBits( FLOAT F )
{
	return *(DWORD*)&F;
}

static inline FLOAT BitsFloat( DWORD D )
{
	return *(FLOAT*)&D;
}

// Write text to an archive.
static void HarnessWrite( FArchive* Ar, const TCHAR* Fmt, ... )
{
	TCHAR Line[1024];
	GET_VARARGS( Line, ARRAY_COUNT(Line), Fmt );
	Ar->Serialize( Line, appStrlen(Line)*sizeof(TCHAR) );
}

// The viewport the game runs in.
static UViewport* MainViewport( UEngine* Engine )
{
	if( Engine && Engine->Client && Engine->Client->Viewports.Num() )
		return Engine->Client->Viewports(0);
	return NULL;
}

static ULevel* MainLevel( UEngine* Engine )
{
	UGameEngine* GameEngine = Cast<UGameEngine>( Engine );
	return GameEngine ? GameEngine->GLevel : NULL;
}

/*-----------------------------------------------------------------------------
	Setup.
-----------------------------------------------------------------------------*/

FHarness::FHarness()
:	FrameStart	( 0.0 )
,	Active		( 0 )
,	Recording	( 0 )
,	Replaying	( 0 )
,	Realtime	( 0 )
,	Benchmark	( 0 )
,	Rate		( 30.f )
,	Seed		( 1 )
,	Frame		( 0 )
,	MaxFrames	( 0 )
,	Phase		( 'P' )
,	RecordAr	( NULL )
,	FirstEvent	( 0 )
,	LastFrame	( 0 )
,	StateAr		( NULL )
,	VideoAr		( NULL )
,	VideoBuffer	( NULL )
,	VideoSizeX	( 0 )
,	VideoSizeY	( 0 )
,	AutoShots	( 0 )
,	ShotStart	( 60 )
,	ShotCount	( 6 )
,	ShotSettle	( 3 )
,	ShotsTaken	( 0 )
{}

//
// Read the command line and start a test run if it asks for one. Called
// after appInit, before the engine starts.
//
void FHarness::Init( const TCHAR* CmdLine )
{
	guard(FHarness::Init);
	FString Value;

	Active   = ParseParam( CmdLine, TEXT("HARNESS") );
	Realtime = ParseParam( CmdLine, TEXT("HARNESSREALTIME") );
	INT IntValue;
	if( Parse( CmdLine, TEXT("HARNESSRATE="), IntValue ) && IntValue>0 )
		Rate = IntValue, Active = 1;
	if( Parse( CmdLine, TEXT("HARNESSSEED="), IntValue ) )
		Seed = IntValue, Active = 1;
	if( Parse( CmdLine, TEXT("HARNESSFRAMES="), IntValue ) )
		MaxFrames = IntValue, Active = 1;

	// Input: replay, or record.
	if( Parse( CmdLine, TEXT("HARNESSREPLAY="), Value ) )
	{
		LoadRecording( *Value );
		Replaying = Active = 1;
	}
	else if( Parse( CmdLine, TEXT("HARNESSRECORD="), Value ) )
	{
		RecordAr = GFileManager->CreateFileWriter( *Value, FILEWRITE_EvenIfReadOnly );
		if( !RecordAr )
			appErrorf( TEXT("Harness: can't write %s"), *Value );
		Recording = Realtime = Active = 1;
	}

	// Output.
	if( Parse( CmdLine, TEXT("HARNESSSTATE="), Value ) )
	{
		StateAr = GFileManager->CreateFileWriter( *Value, FILEWRITE_EvenIfReadOnly );
		if( !StateAr )
			appErrorf( TEXT("Harness: can't write %s"), *Value );
		Active = 1;
	}
	if( Parse( CmdLine, TEXT("HARNESSVIDEO="), Value ) )
	{
		VideoAr = GFileManager->CreateFileWriter( *Value, FILEWRITE_EvenIfReadOnly );
		if( !VideoAr )
			appErrorf( TEXT("Harness: can't write %s"), *Value );
		Active = 1;
	}
	if( Parse( CmdLine, TEXT("HARNESSSHOTS="), ShotFile ) )
	{
		Parse( CmdLine, TEXT("HARNESSSHOTDIR="), ShotDir );
		Parse( CmdLine, TEXT("HARNESSSHOTCOUNT="), ShotCount );
		LoadShots();
		Active = 1;
	}
	if( ParseParam( CmdLine, TEXT("BENCHMARK") ) )
	{
		GBenchmark.Init( CmdLine );
		Benchmark = Active = 1;
	}
	if( !Active )
		return;

	// A repeatable run.
	appSRand( Seed );
	GTestSeconds = HARNESS_START_SECONDS;
	GTestClock   = 1;
	if( Recording )
	{
		HarnessWrite( RecordAr, TEXT("%s %i\r\n"), HARNESS_MAGIC, HARNESS_VERSION );
		HarnessWrite( RecordAr, TEXT("rate %i\r\n"), (INT)Rate );
		HarnessWrite( RecordAr, TEXT("seed %i\r\n"), Seed );
	}
	debugf( NAME_Init, TEXT("Harness: %i ticks a second, seed %i%s%s%s%s%s"), (INT)Rate, Seed,
		Recording ? TEXT(", recording") : TEXT(""),
		Replaying ? TEXT(", replaying") : TEXT(""),
		StateAr ? TEXT(", state log") : TEXT(""),
		VideoAr ? TEXT(", video") : TEXT(""),
		ShotFile.Len() ? TEXT(", screenshots") : TEXT("") );
	unguard;
}

//
// Finish the files. Called when the main loop ends.
//
void FHarness::Exit()
{
	guard(FHarness::Exit);
	if( RecordAr )
	{
		HarnessWrite( RecordAr, TEXT("end %i\r\n"), Frame );
		delete RecordAr;
		RecordAr = NULL;
	}
	if( StateAr )
	{
		delete StateAr;
		StateAr = NULL;
	}
	if( VideoAr )
	{
		delete VideoAr;
		VideoAr = NULL;
	}
	if( VideoBuffer )
	{
		appFree( VideoBuffer );
		VideoBuffer = NULL;
	}
	if( Active )
		debugf( NAME_Exit, TEXT("Harness: stopped after frame %i"), Frame );
	GTestClock = 0;
	unguard;
}

//
// Read a recording.
//
void FHarness::LoadRecording( const TCHAR* Filename )
{
	guard(FHarness::LoadRecording);
	FString Text;
	if( !appLoadFileToString( Text, Filename ) )
		appErrorf( TEXT("Harness: can't read %s"), Filename );
	const TCHAR* Stream = *Text;
	FString Line;
	INT LineNumber = 0;
	while( ParseLine( &Stream, Line ) )
	{
		LineNumber++;
		const TCHAR* S = *Line;
		INT Version, A, B, C;
		char P, T;
		DWORD D;
		if( LineNumber==1 )
		{
			TCHAR Magic[32];
			if( sscanf( S, "%31s %i", Magic, &Version )!=2 || appStrcmp(Magic,HARNESS_MAGIC)!=0 || Version!=HARNESS_VERSION )
				appErrorf( TEXT("Harness: %s is not a recording of version %i"), Filename, HARNESS_VERSION );
		}
		else if( sscanf( S, "rate %i", &A )==1 )
			Rate = A;
		else if( sscanf( S, "seed %i", &A )==1 )
			Seed = A;
		else if( sscanf( S, "end %i", &A )==1 )
			LastFrame = A;
		else if( sscanf( S, "e %i %c %c %i %i %x", &A, &P, &T, &B, &C, &D )==6 )
		{
			FHarnessEvent* E = new(Events)FHarnessEvent;
			E->Frame  = A;
			E->Phase  = P;
			E->Type   = T;
			E->Done   = 0;
			E->Key    = B;
			E->Action = C;
			E->Delta  = BitsFloat( D );
		}
		else if( *S && *S!='#' )
			appErrorf( TEXT("Harness: %s line %i: can't read \"%s\""), Filename, LineNumber, S );
	}
	debugf( NAME_Init, TEXT("Harness: %i input events over %i frames from %s"), Events.Num(), LastFrame, Filename );
	unguard;
}

/*-----------------------------------------------------------------------------
	The main loop.
-----------------------------------------------------------------------------*/

//
// Start a frame: move the clock on, and return the tick's length.
//
FLOAT FHarness::BeginFrame( UEngine* Engine )
{
	guard(FHarness::BeginFrame);
	Frame++;
	GTestSeconds += 1.0 / Rate;
	if( Realtime )
	{
		// Pace against the real clock; after a long stall (a level load),
		// start again from now rather than catch up.
		DOUBLE Now = appRealSeconds();
		FrameStart = FrameStart + 1.0/Rate;
		if( FrameStart < Now - 0.25 || FrameStart > Now + 1.0 )
			FrameStart = Now;
	}
	while( FirstEvent<Events.Num() && Events(FirstEvent).Frame<Frame && Events(FirstEvent).Done )
		FirstEvent++;
	return 1.f / Rate;
	unguard;
}

//
// Wait until the frame's time is up, when pacing in real time.
//
void FHarness::Pace()
{
	guard(FHarness::Pace);
	if( Realtime )
	{
		DOUBLE Wait = FrameStart + 1.0/Rate - appRealSeconds();
		if( Wait > 0.0 )
			appSleep( Wait );
	}
	unguard;
}

//
// Before the message pump: replay what arrived there.
//
void FHarness::PumpInput( UEngine* Engine )
{
	guard(FHarness::PumpInput);
	Phase = 'P';
	if( Replaying )
	{
		UViewport* Viewport = MainViewport( Engine );
		if( Viewport )
			Inject( Viewport, 0 );
	}
	unguard;
}

//
// End a frame, after the tick and the message pump.
//
void FHarness::EndFrame( UEngine* Engine )
{
	guard(FHarness::EndFrame);
	if( !Active )
		return;
	UViewport* Viewport = MainViewport( Engine );
	ULevel*    Level    = MainLevel( Engine );

	if( StateAr && Level )
		WriteState( Level );
	if( VideoAr && Viewport )
		WriteVideo( Viewport );

	// Screenshots: choose the cameras, or take the one due now.
	if( AutoShots && Frame==ShotStart && Level )
		ChooseShots( Level );
	FHarnessShot* Shot = CurrentShot();
	if( Shot && Shot->Frame==Frame && Viewport )
	{
		FString Filename = ShotDir.Len() ? ShotDir * Shot->Name : FString(Shot->Name);
		Filename += TEXT(".bmp");
		Viewport->DumpScreen( const_cast<TCHAR*>(*Filename), 32 );
		ShotsTaken++;
		debugf( TEXT("Harness: screenshot %s at frame %i"), *Filename, Frame );
	}

	if( RecordAr )
		RecordAr->Flush();
	if( Benchmark )
		GBenchmark.EndFrame( Engine, Viewport, Level );

	// Time to stop?
	UBOOL Stop = 0;
	if( MaxFrames && Frame>=MaxFrames )
		Stop = 1;
	if( Replaying && LastFrame && Frame>=LastFrame )
		Stop = 1;
	if( ShotFile.Len() && !Replaying && !MaxFrames && Shots.Num() && ShotsTaken>=Shots.Num() )
		Stop = 1;
	if( Stop && !GIsRequestingExit )
	{
		debugf( TEXT("Harness: run complete at frame %i"), Frame );
		GIsRequestingExit = 1;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Input.
-----------------------------------------------------------------------------*/

//
// A real input event on its way to the engine: record it, or drop it. A test
// run that is not recording takes no input but a replay's: even the mouse
// moves Windows makes when it centres the cursor would change the run.
// Returns whether the event goes on.
//
UBOOL FHarness::RealInput( UViewport* Viewport, INT Key, INT Action, FLOAT Delta )
{
	if( Active && !Recording )
		return 0;
	if( Recording )
		Record( 'I', Key, Action, Delta );
	return 1;
}

//
// The same for a typed character.
//
UBOOL FHarness::RealKey( UViewport* Viewport, INT Key )
{
	if( Active && !Recording )
		return 0;
	if( Recording )
		Record( 'K', Key, 0, 0.f );
	return 1;
}

//
// The player's input is read during the tick. Returns 0 to read the devices
// as usual; otherwise the harness has done it: from the devices while
// recording, from the recording while replaying, and not at all in any
// other test run.
//
UBOOL FHarness::TickInput( UViewport* Viewport )
{
	guard(FHarness::TickInput);
	if( !Active )
		return 0;
	if( Recording )
	{
		Phase = 'T';
		Viewport->UpdateInput( 0 );
		Phase = 'P';
	}
	else if( Replaying )
		Inject( Viewport, 'T' );
	return 1;
	unguard;
}

//
// The window lost the focus. A normal run pauses and forgets the keys that
// are down; a test run must do neither, since a replay has no focus to lose,
// so while recording the keys are let go of through recorded events.
//
void FHarness::LoseFocus( UViewport* Viewport )
{
	guard(FHarness::LoseFocus);
	if( !Recording )
		return;
	for( INT i=0; i<IK_MAX; i++ )
	{
		if( Viewport->Input->KeyDown(i) )
		{
			Record( 'I', i, IST_Release, 0.f );
			Viewport->GetOuterUClient()->Engine->InputEvent( Viewport, (EInputKey)i, IST_Release, 0.f );
		}
	}
	unguard;
}

void FHarness::Record( BYTE Type, INT Key, INT Action, FLOAT Delta )
{
	HarnessWrite( RecordAr, TEXT("e %i %c %c %i %i %08x\r\n"), Frame, Phase, Type, Key, Action, FloatBits(Delta) );
}

//
// Replay the recorded events of this frame from one phase, or of every phase
// if InPhase is 0, with whatever of earlier frames is left over.
//
void FHarness::Inject( UViewport* Viewport, BYTE InPhase )
{
	guard(FHarness::Inject);
	UEngine* Engine = Viewport->GetOuterUClient()->Engine;
	for( INT i=FirstEvent; i<Events.Num() && Events(i).Frame<=Frame; i++ )
	{
		FHarnessEvent& E = Events(i);
		if( E.Done || (InPhase && E.Frame==Frame && E.Phase!=InPhase) )
			continue;
		E.Done = 1;
		if( E.Type=='K' )
			Engine->Key( Viewport, (EInputKey)E.Key );
		else
			Engine->InputEvent( Viewport, (EInputKey)E.Key, (EInputAction)E.Action, E.Delta );
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	State.
-----------------------------------------------------------------------------*/

//
// Write the actors' state: a line for the frame, then a line for each actor
// whose state changed since the last frame, and "D <index>" for each that
// went (across a level change too: lines are kept by actor index). Floats are written as
// their bits. A reader rebuilds every frame's full state from these.
//
void FHarness::WriteState( ULevel* Level )
{
	guard(FHarness::WriteState);
	ALevelInfo* Info = Level->GetLevelInfo();
	INT Count = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
		if( Level->Actors(i) && !Level->Actors(i)->bStatic )
			Count++;
	HarnessWrite( StateAr, TEXT("F %i %s %08x %i\r\n"), Frame, Level->GetOuter()->GetName(), Info ? FloatBits(Info->TimeSeconds) : 0, Count );
	if( StateCrcs.Num() < Level->Actors.Num() )
	{
		INT Old = StateCrcs.Num();
		StateCrcs.Add( Level->Actors.Num() - Old );
		StateSeen.Add( Level->Actors.Num() - Old );
		for( INT k=Old; k<StateCrcs.Num(); k++ )
			StateCrcs(k) = 0, StateSeen(k) = 0;
	}
	for( INT j=0; j<StateCrcs.Num(); j++ )
	{
		AActor* A = j<Level->Actors.Num() ? Level->Actors(j) : NULL;
		if( !A || A->bStatic )
		{
			if( StateSeen(j) )
				HarnessWrite( StateAr, TEXT("D %i\r\n"), j );
			StateSeen(j) = 0;
			continue;
		}
		const TCHAR* State = TEXT("None");
		if( A->GetStateFrame() && A->GetStateFrame()->StateNode )
			State = A->GetStateFrame()->StateNode->GetName();
		APawn* Pawn = A->IsA(APawn::StaticClass()) ? (APawn*)A : NULL;
		TCHAR Line[1024];
		appSprintf
		(
			Line,
			TEXT("%i %s %s %s %i %i %08x %08x %08x %i %i %i %08x %08x %08x %s %i\r\n"),
			j, A->GetName(), A->GetClass()->GetName(), State, A->Physics, A->bHidden,
			FloatBits(A->Location.X), FloatBits(A->Location.Y), FloatBits(A->Location.Z),
			A->Rotation.Pitch, A->Rotation.Yaw, A->Rotation.Roll,
			FloatBits(A->Velocity.X), FloatBits(A->Velocity.Y), FloatBits(A->Velocity.Z),
			*A->AnimSequence, Pawn ? Pawn->Health : 0
		);
		DWORD Crc = appMemCrc( Line, appStrlen(Line) );
		if( !StateSeen(j) || StateCrcs(j)!=Crc )
			StateAr->Serialize( Line, appStrlen(Line)*sizeof(TCHAR) );
		StateCrcs(j) = Crc;
		StateSeen(j) = 1;
	}
	unguard;
}

//
// Append the frame on screen to the video.
//
void FHarness::WriteVideo( UViewport* Viewport )
{
	guard(FHarness::WriteVideo);
	if( !Viewport->RenDev )
		return;
	if( !VideoBuffer )
	{
		// The size is fixed at the first frame, and said in the log.
		VideoSizeX  = Viewport->SizeX;
		VideoSizeY  = Viewport->SizeY;
		VideoBuffer = (FColor*)appMalloc( VideoSizeX*VideoSizeY*sizeof(FColor), TEXT("HarnessVideo") );
		debugf( TEXT("Harness: video %ix%i at %i frames a second"), VideoSizeX, VideoSizeY, (INT)Rate );
	}
	if( Viewport->SizeX!=VideoSizeX || Viewport->SizeY!=VideoSizeY )
		appErrorf( TEXT("Harness: the viewport changed size to %ix%i during a video"), Viewport->SizeX, Viewport->SizeY );
	appMemzero( VideoBuffer, VideoSizeX*VideoSizeY*sizeof(FColor) );
	Viewport->RenDev->ReadPixels( VideoBuffer, 32 );
	VideoAr->Serialize( VideoBuffer, VideoSizeX*VideoSizeY*sizeof(FColor) );
	unguard;
}

/*-----------------------------------------------------------------------------
	Screenshots.
-----------------------------------------------------------------------------*/

//
// Read the camera list, or arrange to choose the cameras when it is missing.
// One camera a line: shot <frame> <name> <x> <y> <z> <pitch> <yaw> <roll>
//
void FHarness::LoadShots()
{
	guard(FHarness::LoadShots);
	FString Text;
	if( !appLoadFileToString( Text, *ShotFile ) )
	{
		AutoShots = 1;
		return;
	}
	const TCHAR* Stream = *Text;
	FString Line;
	while( ParseLine( &Stream, Line ) )
	{
		FHarnessShot Shot;
		appMemzero( &Shot, sizeof(Shot) );
		if( sscanf( *Line, "shot %i %63s %f %f %f %i %i %i", &Shot.Frame, Shot.Name,
				&Shot.Location.X, &Shot.Location.Y, &Shot.Location.Z,
				&Shot.Rotation.Pitch, &Shot.Rotation.Yaw, &Shot.Rotation.Roll )==8 )
			Shots.AddItem( Shot );
		else if( Line.Len() && (*Line)[0]!='#' )
			appErrorf( TEXT("Harness: %s: can't read \"%s\""), *ShotFile, *Line );
	}
	debugf( NAME_Init, TEXT("Harness: %i cameras from %s"), Shots.Num(), *ShotFile );
	unguard;
}

//
// The way to look from a point that sees furthest: of eight directions, the
// one whose line through the level runs longest before it hits something.
// Returns how far that is; 0 for a point inside solid geometry.
//
static FLOAT OpenView( ULevel* Level, const FVector& Location, INT& BestYaw )
{
	FCheckResult Solid(1.f);
	BestYaw = 0;
	if( !Level->Model->PointCheck( Solid, NULL, Location, FVector(0,0,0), 0 ) )
		return 0.f;
	FLOAT BestDist = 0.f;
	for( INT Yaw=0; Yaw<65536; Yaw+=8192 )
	{
		FVector End = Location + FRotator(0,Yaw,0).Vector() * 4096.f;
		FCheckResult Hit(1.f);
		Level->SingleLineCheck( Hit, NULL, End, Location, TRACE_VisBlocking );
		FLOAT Dist = 4096.f * Hit.Time;
		if( Dist > BestDist + 1.f )
		{
			BestDist = Dist;
			BestYaw  = Yaw;
		}
	}
	return BestDist;
}

//
// Choose cameras from the map: its player starts first, then other
// navigation points spread evenly through the actor list, each at eye height
// in open space and, but for the player starts, facing the most open way.
//
void FHarness::ChooseCameras( ULevel* Level, INT Count, TArray<FHarnessShot>& Cameras )
{
	guard(FHarness::ChooseCameras);
	TArray<AActor*> Starts, Others;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* A = Level->Actors(i);
		if( A && A->IsA(APlayerStart::StaticClass()) )
			Starts.AddItem( A );
		else if( A && A->IsA(ANavigationPoint::StaticClass()) )
			Others.AddItem( A );
	}
	// The player starts in order, then the other points in strides through
	// the list, so that the first ones taken are spread across it; a point
	// near one already taken adds nothing.
	TArray<AActor*> Candidates = Starts;
	INT Stride = Max( 1, Others.Num() / Max(1,Count) );
	for( INT Offset=0; Offset<Stride; Offset++ )
		for( INT j=Offset; j<Others.Num(); j+=Stride )
			Candidates.AddItem( Others(j) );
	// A point inside geometry, or with a wall right in front whichever way
	// it looks, adds nothing either.
	TArray<AActor*> Chosen;
	TArray<INT> Yaws;
	for( INT k=0; k<Candidates.Num() && Chosen.Num()<Count; k++ )
	{
		AActor* A = Candidates(k);
		UBOOL Near = 0;
		for( INT m=0; m<Chosen.Num() && !Near; m++ )
			Near = FDist( A->Location, Chosen(m)->Location ) < 512.f;
		INT Yaw;
		if( Near || OpenView( Level, A->Location + FVector(0,0,32), Yaw ) < 128.f )
			continue;
		Chosen.AddItem( A );
		Yaws.AddItem( A->IsA(APlayerStart::StaticClass()) ? A->Rotation.Yaw : Yaw );
	}

	Cameras.Empty();
	for( INT n=0; n<Chosen.Num(); n++ )
	{
		AActor* A = Chosen(n);
		FHarnessShot Shot;
		appMemzero( &Shot, sizeof(Shot) );
		Shot.Location       = A->Location + FVector(0,0,32);
		Shot.Rotation.Yaw   = Yaws(n);
		Shot.Rotation.Pitch = 0;
		Shot.Rotation.Roll  = 0;
		appSprintf( Shot.Name, TEXT("%02i_%s"), n, A->GetName() );
		Cameras.AddItem( Shot );
	}
	unguard;
}

//
// Choose the run's cameras, each held ShotSettle frames before its capture.
// The list is written to ShotFile so that later runs use the same cameras.
//
void FHarness::ChooseShots( ULevel* Level )
{
	guard(FHarness::ChooseShots);
	ChooseCameras( Level, ShotCount, Shots );
	FArchive* Ar = GFileManager->CreateFileWriter( *ShotFile, FILEWRITE_EvenIfReadOnly );
	if( !Ar )
		appErrorf( TEXT("Harness: can't write %s"), *ShotFile );
	HarnessWrite( Ar, TEXT("# Cameras chosen by the harness on %s at frame %i.\r\n"), Level->GetOuter()->GetName(), Frame );
	for( INT n=0; n<Shots.Num(); n++ )
	{
		FHarnessShot& Shot = Shots(n);
		Shot.Frame = ShotStart + (n+1)*(ShotSettle+1);
		HarnessWrite( Ar, TEXT("shot %i %s %.9g %.9g %.9g %i %i %i\r\n"), Shot.Frame, Shot.Name,
			Shot.Location.X, Shot.Location.Y, Shot.Location.Z,
			Shot.Rotation.Pitch, Shot.Rotation.Yaw, Shot.Rotation.Roll );
	}
	delete Ar;
	AutoShots = 0;
	debugf( TEXT("Harness: chose %i cameras, written to %s"), Shots.Num(), *ShotFile );
	unguard;
}

//
// The camera to hold now, if any: from ShotSettle frames before its capture.
//
FHarnessShot* FHarness::CurrentShot()
{
	for( INT i=0; i<Shots.Num(); i++ )
		if( Frame>=Shots(i).Frame-ShotSettle && Frame<=Shots(i).Frame )
			return &Shots(i);
	return NULL;
}

//
// Put the camera where the screenshot wants it.
//
UBOOL FHarness::ViewOverride( FVector& Location, FRotator& Rotation )
{
	if( !Active )
		return 0;
	if( Benchmark )
		return GBenchmark.ViewOverride( Location, Rotation );
	FHarnessShot* Shot = CurrentShot();
	if( !Shot )
		return 0;
	Location = Shot->Location;
	Rotation = Shot->Rotation;
	return 1;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
