/*=============================================================================
	UnBenchmark.cpp: the benchmark (PLAN.md M92): a test run that measures
	how long frames take, for the owner's GPU to say what lavapipe can't.

	-BENCHMARK on the command line starts it (UnHarness.h has its
	parameters). It goes through its maps. On each it lets the level start,
	chooses cameras as the screenshot test does, pauses the game, and at each
	camera runs every ray tracing mode in turn (the render device's RTMODE
	command; a device that can't trace rays has the one mode). A mode's
	first frames are left out, for the pipelines it makes; then each frame
	is timed, from the end of the one before to its own, with nothing
	waiting for the display, and the device is asked how long its commands
	took the GPU. Two more frames are read back: a mode whose picture should
	be another's, pixel for pixel (one without the rays that can't change a
	pixel against the one with every ray, PLAN.md M91), is compared with it,
	and with its own next frame, which says how much of a difference is the
	level's own doing (animated textures don't pause).

	Each camera and mode gets one line in the log:

	Benchmark: map=M camera=C mode=full frames=120 ms=8.31 min=8.02
	    med=8.29 p99=9.10 max=9.44 gpu=7.80 gpumed=7.78 differ=0 delta=0
	    noise=0 stats: surf=...

	ms is the mean frame time in milliseconds, then the quickest, the
	median, the 99th percentile and the slowest; gpu and gpumed the mean and
	median on the GPU, or - if the device can't say; differ how many pixels
	differ from the mode it is compared with, by delta levels at most, and
	noise how many differ between its own two frames; stats is the device's
	STAT line for the last timed frame.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnRender.h"
#include <algorithm>

ENGINE_API FBenchmark GBenchmark;

// The maps of a run that names none: some of each kind, indoors and out.
static const TCHAR* GBenchmarkMaps[] =
{
	TEXT("DS9_Ops"), TEXT("TrainingRoom"), TEXT("M01_SiskoL1A"), TEXT("M03_SiskoL2"),
	TEXT("M04_WorfL1b"), TEXT("M05_SiskoL1a"), TEXT("M07_SiskoL1B"), TEXT("M10_SiskoL1B"),
};

// The modes, in the order they run: each one's name, what sets the device
// to it, and the mode before it whose picture it should draw, if any.
struct FBenchmarkMode
{
	const TCHAR*	Name;
	const TCHAR*	Command;
	INT				Same;
};
static const FBenchmarkMode GBenchmarkModes[] =
{
	{ TEXT("off"),				TEXT("RTMODE OFF"),					INDEX_NONE	},
	{ TEXT("shadows-everyray"),	TEXT("RTMODE SHADOWS EVERYRAY"),	INDEX_NONE	},
	{ TEXT("shadows"),			TEXT("RTMODE SHADOWS"),				1			},
	{ TEXT("soft-everyray"),	TEXT("RTMODE SOFT EVERYRAY"),		INDEX_NONE	},
	{ TEXT("soft"),				TEXT("RTMODE SOFT"),				3			},
	{ TEXT("ao-everyray"),		TEXT("RTMODE AO EVERYRAY"),			INDEX_NONE	},
	{ TEXT("ao"),				TEXT("RTMODE AO"),					5			},
	{ TEXT("full-everyray"),	TEXT("RTMODE FULL EVERYRAY"),		INDEX_NONE	},
	{ TEXT("full"),				TEXT("RTMODE FULL"),				7			},
};

// How long the run waits for a map, and how long a map is left to start.
#define BENCH_TRAVEL_FRAMES	600
#define BENCH_SETTLE_FRAMES	60

/*-----------------------------------------------------------------------------
	Setup.
-----------------------------------------------------------------------------*/

FBenchmark::FBenchmark()
:	State			( BENCH_Start )
,	StateFrames		( 0 )
,	iMap			( INDEX_NONE )
,	FromLevel		( NULL )
,	iCamera			( 0 )
,	iMode			( 0 )
,	NumModes		( 1 )
,	ModeFrame		( 0 )
,	LastTime		( 0.0 )
,	Results			( 0 )
,	NumCameras		( 4 )
,	WarmFrames		( 20 )
,	Frames			( 120 )
,	ReferenceMode	( INDEX_NONE )
{
	Stats[0] = 0;
}

//
// Read the command line. Called by the harness, which then runs it.
//
void FBenchmark::Init( const TCHAR* CmdLine )
{
	guard(FBenchmark::Init);
	FString List;
	if( Parse( CmdLine, TEXT("BENCHMAPS="), List ) )
	{
		// Names with commas between.
		FString Name;
		for( const TCHAR* S=*List; ; S++ )
		{
			if( *S && *S!=',' )
				Name += FString::Printf( TEXT("%c"), *S );
			else
			{
				if( Name.Len() )
					Maps.AddItem( Name );
				Name = TEXT("");
				if( !*S )
					break;
			}
		}
	}
	if( !Maps.Num() )
		for( INT i=0; i<ARRAY_COUNT(GBenchmarkMaps); i++ )
			Maps.AddItem( FString(GBenchmarkMaps[i]) );
	Parse( CmdLine, TEXT("BENCHCAMERAS="), NumCameras );
	Parse( CmdLine, TEXT("BENCHFRAMES="), Frames );
	NumCameras	= Clamp( NumCameras, 1, 32 );
	Frames		= Clamp( Frames, 2, 5000 );
	debugf( NAME_Init, TEXT("Benchmark: %i maps, %i cameras each, %i frames a mode after %i"), Maps.Num(), NumCameras, Frames, WarmFrames );
	unguard;
}

/*-----------------------------------------------------------------------------
	The run.
-----------------------------------------------------------------------------*/

//
// Leave this map for the next, or stop after the last.
//
void FBenchmark::NextMap( UEngine* Engine, UViewport* Viewport, ULevel* Level )
{
	guard(FBenchmark::NextMap);
	if( Level )
		Level->GetLevelInfo()->Pauser = TEXT("");
	Cameras.Empty();
	if( ++iMap>=Maps.Num() )
	{
		debugf( TEXT("Benchmark: done, %i results"), Results );
		State = BENCH_Done;
		GIsRequestingExit = 1;
		return;
	}
	FromLevel	= Level;
	State		= BENCH_Travel;
	StateFrames	= 0;
	Engine->SetClientTravel( Viewport, *Maps(iMap), 0, TRAVEL_Absolute );
	unguard;
}

//
// Start the current mode at the current camera.
//
void FBenchmark::BeginMode( UViewport* Viewport )
{
	guard(FBenchmark::BeginMode);
	if( NumModes>1 )
	{
		FStringOutputDevice Said;
		Viewport->RenDev->Exec( GBenchmarkModes[iMode].Command, Said );
	}
	ModeFrame = 0;
	FrameMs.Empty();
	GpuMs.Empty();
	Stats[0] = 0;
	unguard;
}

// The mean of some times, and the one P of the way up them, from 0 to 1;
// they are sorted.
static FLOAT MeanOf( const TArray<FLOAT>& Sorted )
{
	DOUBLE Sum = 0.0;
	for( INT i=0; i<Sorted.Num(); i++ )
		Sum += Sorted(i);
	return Sorted.Num() ? (FLOAT)(Sum / Sorted.Num()) : 0.f;
}
static FLOAT PartOf( const TArray<FLOAT>& Sorted, FLOAT P )
{
	return Sorted.Num() ? Sorted( Clamp<INT>( appFloor(P * Sorted.Num()), 0, Sorted.Num()-1 ) ) : 0.f;
}

// How many pixels of two pictures differ in red, green or blue, and by how
// many levels at the most.
static INT PixelsDiffer( const TArray<FColor>& A, const TArray<FColor>& B, INT& MaxDelta )
{
	MaxDelta = 0;
	if( A.Num()!=B.Num() )
		return Max( A.Num(), B.Num() );
	INT Count = 0;
	for( INT i=0; i<A.Num(); i++ )
	{
		INT Delta = Max( Abs((INT)A(i).R - (INT)B(i).R), Max( Abs((INT)A(i).G - (INT)B(i).G), Abs((INT)A(i).B - (INT)B(i).B) ) );
		Count	+= Delta!=0;
		MaxDelta = Max( MaxDelta, Delta );
	}
	return Count;
}

//
// The mode's frames are in: its line in the log, and on to the next mode,
// camera or map.
//
void FBenchmark::EndMode( ULevel* Level )
{
	guard(FBenchmark::EndMode);
	const FBenchmarkMode& Mode = GBenchmarkModes[iMode];
	if( FrameMs.Num() )
		std::sort( &FrameMs(0), &FrameMs(0) + FrameMs.Num() );
	if( GpuMs.Num() )
		std::sort( &GpuMs(0), &GpuMs(0) + GpuMs.Num() );
	FString Line = FString::Printf
	(
		TEXT("Benchmark: map=%s camera=%s mode=%s frames=%i ms=%.3f min=%.3f med=%.3f p99=%.3f max=%.3f"),
		Level->GetOuter()->GetName(), Cameras(iCamera).Name, NumModes>1 ? Mode.Name : TEXT("plain"), FrameMs.Num(),
		MeanOf(FrameMs), PartOf(FrameMs, 0.f), PartOf(FrameMs, 0.5f), PartOf(FrameMs, 0.99f), PartOf(FrameMs, 1.f)
	);
	if( GpuMs.Num() )
		Line += FString::Printf( TEXT(" gpu=%.3f gpumed=%.3f"), MeanOf(GpuMs), PartOf(GpuMs, 0.5f) );
	else
		Line += TEXT(" gpu=- gpumed=-");

	// Against the mode whose picture it should draw, and against itself a
	// frame on.
	INT Delta = 0, NoiseDelta = 0;
	if( NumModes>1 && Mode.Same!=INDEX_NONE && ReferenceMode==Mode.Same )
	{
		INT Differ = PixelsDiffer( Shot, Reference, Delta );
		Line += FString::Printf( TEXT(" differ=%i delta=%i"), Differ, Delta );
	}
	else Line += TEXT(" differ=- delta=-");
	Line += FString::Printf( TEXT(" noise=%i stats: %s"), PixelsDiffer( Shot, Shot2, NoiseDelta ), Stats );
	debugf( TEXT("%s"), *Line );
	Results++;
	ExchangeArray( Reference, Shot );
	ReferenceMode = iMode;

	// What comes next.
	if( ++iMode>=NumModes )
	{
		iMode = 0;
		ReferenceMode = INDEX_NONE;
		iCamera++;
	}
	unguard;
}

//
// The end of a frame. Called by the harness.
//
void FBenchmark::EndFrame( UEngine* Engine, UViewport* Viewport, ULevel* Level )
{
	guard(FBenchmark::EndFrame);
	DOUBLE Now		= appRealSeconds();
	DOUBLE FrameTime = Now - LastTime;
	LastTime		= Now;
	if( State==BENCH_Done || !Viewport || !Viewport->RenDev )
		return;
	StateFrames++;
	if( State==BENCH_Start )
	{
		// Once the game is up, with whatever level it starts on.
		if( Level && StateFrames>=5 )
		{
			NumModes = Viewport->RenDev->TracesShadows() ? ARRAY_COUNT(GBenchmarkModes) : 1;
			debugf( TEXT("Benchmark: %s, %ix%i%s, %s"), Viewport->RenDev->GetClass()->GetPathName(), Viewport->SizeX, Viewport->SizeY,
				Viewport->IsFullscreen() ? TEXT(" full screen") : TEXT(""),
				NumModes>1 ? TEXT("every ray tracing mode") : TEXT("without ray tracing, which the device hasn't") );
			NextMap( Engine, Viewport, Level );
		}
	}
	else if( State==BENCH_Travel )
	{
		if( Level && Level!=FromLevel && appStricmp( Level->GetOuter()->GetName(), *Maps(iMap) )==0 )
		{
			State		= BENCH_Settle;
			StateFrames	= 0;
		}
		else if( StateFrames>BENCH_TRAVEL_FRAMES )
		{
			debugf( TEXT("Benchmark: map=%s didn't load"), *Maps(iMap) );
			NextMap( Engine, Viewport, Level );
		}
	}
	else if( State==BENCH_Settle )
	{
		if( !Level )
			NextMap( Engine, Viewport, Level );
		else if( StateFrames>=BENCH_SETTLE_FRAMES )
		{
			GHarness.ChooseCameras( Level, NumCameras, Cameras );
			debugf( TEXT("Benchmark: map=%s cameras=%i"), Level->GetOuter()->GetName(), Cameras.Num() );
			if( !Cameras.Num() )
				NextMap( Engine, Viewport, Level );
			else
			{
				State	= BENCH_Measure;
				iCamera	= iMode = 0;
				ReferenceMode = INDEX_NONE;
				BeginMode( Viewport );
			}
		}
	}
	else if( State==BENCH_Measure )
	{
		if( !Level )
		{
			NextMap( Engine, Viewport, Level );
			return;
		}

		// Nothing moves while the modes are compared.
		Level->GetLevelInfo()->Pauser = TEXT("Benchmark");
		ModeFrame++;
		if( ModeFrame>WarmFrames && ModeFrame<=WarmFrames+Frames )
		{
			FrameMs.AddItem( (FLOAT)(FrameTime * 1000.0) );
			FStringOutputDevice Gpu;
			Viewport->RenDev->Exec( TEXT("GetGpuTime"), Gpu );
			if( Gpu.Len() )
				GpuMs.AddItem( appAtof(*Gpu) );
			if( ModeFrame==WarmFrames+Frames )
				Viewport->RenDev->GetStats( Stats );
		}
		else if( ModeFrame>WarmFrames+Frames )
		{
			TArray<FColor>& Pixels = ModeFrame==WarmFrames+Frames+1 ? Shot : Shot2;
			Pixels.Empty();
			Pixels.Add( Viewport->SizeX * Viewport->SizeY );
			Viewport->RenDev->ReadPixels( &Pixels(0), 32 );
			if( ModeFrame==WarmFrames+Frames+2 )
			{
				EndMode( Level );
				if( iCamera<Cameras.Num() )
					BeginMode( Viewport );
				else
					NextMap( Engine, Viewport, Level );
			}
		}
	}
	unguard;
}

//
// Put the camera where the benchmark has it.
//
UBOOL FBenchmark::ViewOverride( FVector& Location, FRotator& Rotation )
{
	if( State!=BENCH_Measure || iCamera>=Cameras.Num() )
		return 0;
	Location = Cameras(iCamera).Location;
	Rotation = Cameras(iCamera).Rotation;
	return 1;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
