/*=============================================================================
	UnBenchmark.cpp: the benchmark (PLAN.md M92): a test run that measures
	how long frames take, for the owner's GPU to say what lavapipe can't.

	-BENCHMARK on the command line starts it (UnHarness.h has its
	parameters). It goes through its maps. On each it lets the level start,
	chooses cameras as the screenshot test does, pauses the game, and at each
	camera runs every mode in turn: a ray tracing mode (the render device's
	RTMODE command) with the way the device goes about it (RTOPT); a device
	that can't trace rays has the one mode. A mode's first frames are left
	out, for the pipelines it makes; then each frame is timed, from the end
	of the one before to its own, with nothing waiting for the display, and
	the device is asked how long its commands took the GPU, how much of that
	went before the drawing (the acceleration structures' builds), and how
	long the CPU waited for the frame.

	Then the pictures. A mode that should draw what another draws (its
	twin: the same mode with every ray traced, PLAN.md M91, or gone about
	another way) is compared with it pixel for pixel, on four frames: the
	twin's, two of the mode's, the twin's again, so that what flickers from
	one frame to the next shows in both. A paused level doesn't keep still: its
	textures go on, by the viewport's clock, which is held for these four
	frames. What still changes by itself is left out: a pixel counts as
	differing only where it is the same in the mode's two frames and in the
	twin's two, and not the same in both; the others are counted apart.
	Where pixels differ, a second line says where, and the two pictures are
	written to Benchmark/, beside System/, for the first few.

	Each camera and mode gets one line in the log:

	Benchmark: map=M camera=C mode=full frames=120 ms=8.31 min=8.02
	    med=8.29 p99=9.10 max=9.44 gpu=7.80 gpumed=7.78 build=0.41
	    wait=6.90 differ=0 delta=0 moving=0 stats: surf=...

	ms is the mean frame time in milliseconds, then the quickest, the
	median, the 99th percentile and the slowest; gpu and gpumed the mean and
	median on the GPU, build the median of what went before the drawing and
	wait of the CPU's wait, or - if the device can't say; differ how many
	pixels differ from the twin's, by delta levels at most, and moving how
	many changed by themselves; stats is the device's STAT line for the last
	timed frame.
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

// The modes, in the order they run: each one's name, the device's commands
// that set it, with semicolons between (after the options are put back as
// they start), and its twin, the mode whose picture it should draw, if any.
//   -everyray is ray tracing as it was before M91 and M93: the rays that
//    can't change a pixel are traced as well, by the shader as it was
//    compiled then, and a frame isn't recorded until the one before is
//    drawn;
//   -oneframe has only that last (M93);
//   -alltraced draws every light map with the shader that traces, where
//    the others draw those with nothing to trace with the one that
//    doesn't (M93);
//   -eachquery traces with the shader as it was compiled before M93, with
//    a ray query for every place that traces;
//   -norays traces none: what the shaders cost without them;
//   -nolights looks at no light either, on every light map: what the
//    shader that traces costs a pixel before its first light;
//   -rebuild builds every acceleration structure each frame, as when
//    everything moves, where the others build only what changed, which at
//    a paused game's camera is nothing (M93).
struct FBenchmarkMode
{
	const TCHAR*	Name;
	const TCHAR*	Commands;
	const TCHAR*	Twin;
};
static const FBenchmarkMode GBenchmarkModes[] =
{
	{ TEXT("off"),				TEXT("RTMODE OFF"),									NULL						},
	{ TEXT("off-oneframe"),		TEXT("RTOPT ONEFRAME 1;RTMODE OFF"),				NULL						},
	{ TEXT("shadows-everyray"),	TEXT("RTOPT ONEFRAME 1;RTOPT EACHQUERY 1;RTMODE SHADOWS EVERYRAY"),	NULL						},
	{ TEXT("shadows-oneframe"),	TEXT("RTOPT ONEFRAME 1;RTMODE SHADOWS"),			TEXT("shadows-everyray")	},
	{ TEXT("shadows-alltraced"),TEXT("RTOPT ALLTRACED 1;RTMODE SHADOWS"),			TEXT("shadows-everyray")	},
	{ TEXT("shadows-eachquery"),TEXT("RTOPT EACHQUERY 1;RTMODE SHADOWS"),			TEXT("shadows-everyray")	},
	{ TEXT("shadows"),			TEXT("RTMODE SHADOWS"),								TEXT("shadows-everyray")	},
	{ TEXT("shadows-norays"),	TEXT("RTMODE SHADOWS NORAYS"),						NULL						},
	{ TEXT("shadows-nolights"),	TEXT("RTOPT ALLTRACED 1;RTMODE SHADOWS NOLIGHTS"),	NULL						},
	{ TEXT("soft-everyray"),	TEXT("RTOPT ONEFRAME 1;RTOPT EACHQUERY 1;RTMODE SOFT EVERYRAY"),		NULL						},
	{ TEXT("soft-oneframe"),	TEXT("RTOPT ONEFRAME 1;RTMODE SOFT"),				TEXT("soft-everyray")		},
	{ TEXT("soft-alltraced"),	TEXT("RTOPT ALLTRACED 1;RTMODE SOFT"),				TEXT("soft-everyray")		},
	{ TEXT("soft"),				TEXT("RTMODE SOFT"),								TEXT("soft-everyray")		},
	{ TEXT("ao-everyray"),		TEXT("RTOPT ONEFRAME 1;RTOPT EACHQUERY 1;RTMODE AO EVERYRAY"),		NULL						},
	{ TEXT("ao-oneframe"),		TEXT("RTOPT ONEFRAME 1;RTMODE AO"),					TEXT("ao-everyray")			},
	{ TEXT("ao"),				TEXT("RTMODE AO"),									TEXT("ao-everyray")			},
	{ TEXT("full-everyray"),	TEXT("RTOPT ONEFRAME 1;RTOPT EACHQUERY 1;RTMODE FULL EVERYRAY"),		NULL						},
	{ TEXT("full-oneframe"),	TEXT("RTOPT ONEFRAME 1;RTMODE FULL"),				TEXT("full-everyray")		},
	{ TEXT("full-eachquery"),	TEXT("RTOPT EACHQUERY 1;RTMODE FULL"),				TEXT("full-everyray")		},
	{ TEXT("full"),				TEXT("RTMODE FULL"),								TEXT("full-everyray")		},
	{ TEXT("full-norays"),		TEXT("RTMODE FULL NORAYS"),							NULL						},
	{ TEXT("full-rebuild"),		TEXT("RTOPT REBUILD 1;RTMODE FULL"),				TEXT("full")				},
};
static const TCHAR* GBenchmarkReset = TEXT("RTOPT REBUILD 0;RTOPT ALLTRACED 0;RTOPT ONEFRAME 0;RTOPT EACHQUERY 0");

// How long the run waits for a map, and how long a map is left to start.
#define BENCH_TRAVEL_FRAMES	600
#define BENCH_SETTLE_FRAMES	60

// How many of a mode's differing pixels its second line gives.
#define BENCH_SAMPLES 8

/*-----------------------------------------------------------------------------
	Setup.
-----------------------------------------------------------------------------*/

FBenchmark::FBenchmark()
:	HoldsClock		( 0 )
,	State			( BENCH_Start )
,	StateFrames		( 0 )
,	iMap			( INDEX_NONE )
,	FromLevel		( NULL )
,	iCamera			( 0 )
,	iMode			( 0 )
,	Traces			( 0 )
,	MaxPictures		( 16 )
,	ModeFrame		( 0 )
,	LastTime		( 0.0 )
,	Results			( 0 )
,	NumCameras		( 4 )
,	WarmFrames		( 20 )
,	Frames			( 120 )
,	Twin			( INDEX_NONE )
,	ShotX			( 0 )
,	ShotY			( 0 )
,	Pictures		( 0 )
,	PictureMap		( INDEX_NONE )
,	PictureCamera	( INDEX_NONE )
{
	Stats[0] = 0;
}

// The names a parameter of the command line lists, with commas between,
// up to the next space. (Parse stops a value at its first comma.)
static void ParseNames( const TCHAR* CmdLine, const TCHAR* Match, TArray<FString>& Names )
{
	const TCHAR* List = appStrfind( CmdLine, Match );
	if( !List )
		return;
	FString Name;
	for( const TCHAR* S=List+appStrlen(Match); ; S++ )
	{
		UBOOL End = !*S || *S==' ' || *S=='\t';
		if( !End && *S!=',' && *S!='"' )
			Name += FString::Printf( TEXT("%c"), *S );
		else if( End || *S==',' )
		{
			if( Name.Len() )
				Names.AddItem( Name );
			Name = TEXT("");
			if( End )
				break;
		}
	}
}

// A mode by its name, or none.
static INT FindMode( const TCHAR* Name )
{
	for( INT i=0; Name && i<ARRAY_COUNT(GBenchmarkModes); i++ )
		if( appStricmp( GBenchmarkModes[i].Name, Name )==0 )
			return i;
	return INDEX_NONE;
}

//
// Read the command line. Called by the harness, which then runs it.
//
void FBenchmark::Init( const TCHAR* CmdLine )
{
	guard(FBenchmark::Init);
	ParseNames( CmdLine, TEXT("BENCHMAPS="), Maps );
	if( !Maps.Num() )
		for( INT i=0; i<ARRAY_COUNT(GBenchmarkMaps); i++ )
			Maps.AddItem( FString(GBenchmarkMaps[i]) );
	ParseNames( CmdLine, TEXT("BENCHMODES="), ModeNames );
	Parse( CmdLine, TEXT("BENCHCAMERAS="), NumCameras );
	Parse( CmdLine, TEXT("BENCHFRAMES="), Frames );
	Parse( CmdLine, TEXT("BENCHWARM="), WarmFrames );
	Parse( CmdLine, TEXT("BENCHPICTURES="), MaxPictures );
	NumCameras	= Clamp( NumCameras, 1, 32 );
	Frames		= Clamp( Frames, 2, 5000 );
	WarmFrames	= Clamp( WarmFrames, 1, 5000 );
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
	HoldsClock = 0;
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
// Set the device to a mode, for its next frame.
//
void FBenchmark::SetMode( UViewport* Viewport, INT Mode )
{
	guard(FBenchmark::SetMode);
	if( !Traces )
		return;
	FString Commands = FString(GBenchmarkReset) + TEXT(";") + GBenchmarkModes[Mode].Commands;
	FString Command;
	for( const TCHAR* S=*Commands; ; S++ )
	{
		if( *S && *S!=';' )
			Command += FString::Printf( TEXT("%c"), *S );
		else
		{
			FStringOutputDevice Said;
			if( Command.Len() )
				Viewport->RenDev->Exec( *Command, Said );
			Command = TEXT("");
			if( !*S )
				break;
		}
	}
	unguard;
}

//
// Start the current mode at the current camera.
//
void FBenchmark::BeginMode( UViewport* Viewport )
{
	guard(FBenchmark::BeginMode);
	SetMode( Viewport, Modes(iMode) );
	Twin = Traces ? FindMode( GBenchmarkModes[Modes(iMode)].Twin ) : INDEX_NONE;
	ModeFrame = 0;
	FrameMs.Empty();
	GpuMs.Empty();
	BuildMs.Empty();
	WaitMs.Empty();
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
static void SortTimes( TArray<FLOAT>& Times )
{
	if( Times.Num() )
		std::sort( &Times(0), &Times(0) + Times.Num() );
}

// Whether two pixels differ in red, green or blue, and by how many levels
// at the most.
static INT PixelDelta( FColor A, FColor B )
{
	return Max( Abs((INT)A.R - (INT)B.R), Max( Abs((INT)A.G - (INT)B.G), Abs((INT)A.B - (INT)B.B) ) );
}

//
// The mode's frames are in: its line in the log, and on to the next mode,
// camera or map.
//
void FBenchmark::EndMode( ULevel* Level )
{
	guard(FBenchmark::EndMode);
	const FBenchmarkMode& Mode = GBenchmarkModes[Modes(iMode)];
	const TCHAR* Map	= Level->GetOuter()->GetName();
	const TCHAR* Camera	= Cameras(iCamera).Name;
	SortTimes( FrameMs );
	SortTimes( GpuMs );
	SortTimes( BuildMs );
	SortTimes( WaitMs );
	FString Line = FString::Printf
	(
		TEXT("Benchmark: map=%s camera=%s mode=%s frames=%i ms=%.3f min=%.3f med=%.3f p99=%.3f max=%.3f"),
		Map, Camera, Traces ? Mode.Name : TEXT("plain"), FrameMs.Num(),
		MeanOf(FrameMs), PartOf(FrameMs, 0.f), PartOf(FrameMs, 0.5f), PartOf(FrameMs, 0.99f), PartOf(FrameMs, 1.f)
	);
	if( GpuMs.Num() )
		Line += FString::Printf( TEXT(" gpu=%.3f gpumed=%.3f build=%.3f wait=%.3f"), MeanOf(GpuMs), PartOf(GpuMs, 0.5f), PartOf(BuildMs, 0.5f), PartOf(WaitMs, 0.5f) );
	else
		Line += TEXT(" gpu=- gpumed=- build=- wait=-");

	// The pictures: the pixels that changed by themselves, in the mode's
	// two frames or its twin's, and of the others those that aren't the
	// twin's.
	INT Num = Own[0].Num();
	UBOOL Compared = Twin!=INDEX_NONE && Num && Own[1].Num()==Num && Other[0].Num()==Num && Other[1].Num()==Num;
	INT Moving = 0, Differ = 0, Delta = 0;
	INT Lo[2] = { ShotX, ShotY }, Hi[2] = { -1, -1 };
	FString Samples;
	INT Step = 1, Sampled = 0;
	for( INT Pass=0; Pass<2; Pass++ )
	{
		// The second pass gives a few of the differing pixels, spread
		// over them all.
		if( Pass==1 )
		{
			if( !Differ )
				break;
			Step = Max( Differ / BENCH_SAMPLES, 1 );
		}
		INT Seen = 0;
		for( INT i=0; i<Num && Own[1].Num()==Num; i++ )
		{
			UBOOL Moves = PixelDelta( Own[0](i), Own[1](i) )!=0 || (Compared && PixelDelta( Other[0](i), Other[1](i) )!=0);
			INT D = (Compared && !Moves) ? PixelDelta( Own[0](i), Other[0](i) ) : 0;
			if( Pass==0 )
			{
				Moving += Moves;
				if( D )
				{
					INT X = i % ShotX, Y = i / ShotX;
					Differ++;
					Delta = Max( Delta, D );
					Lo[0] = Min( Lo[0], X ); Hi[0] = Max( Hi[0], X );
					Lo[1] = Min( Lo[1], Y ); Hi[1] = Max( Hi[1], Y );
				}
			}
			else if( D && (Seen++ % Step)==0 && Sampled<BENCH_SAMPLES )
			{
				FColor A = Other[0](i), B = Own[0](i);
				Samples += FString::Printf( TEXT(" %i,%i:%02x%02x%02x>%02x%02x%02x"), i % ShotX, i / ShotX, A.R, A.G, A.B, B.R, B.G, B.B );
				Sampled++;
			}
		}
	}
	if( Compared )
		Line += FString::Printf( TEXT(" differ=%i delta=%i"), Differ, Delta );
	else
		Line += TEXT(" differ=- delta=-");
	Line += FString::Printf( TEXT(" moving=%i stats: %s"), Moving, Stats );
	debugf( TEXT("%s"), *Line );
	Results++;

	// Where they differ, and the two pictures, for the first mode that
	// differs at each of the first few cameras that have one.
	if( Differ )
	{
		const TCHAR* TwinName = GBenchmarkModes[Twin].Name;
		FString Wrote;
		if( Pictures<MaxPictures && (PictureMap!=iMap || PictureCamera!=iCamera) )
		{
			static const TCHAR* Folder = TEXT("..") PATH_SEPARATOR TEXT("Benchmark");
			GFileManager->MakeDirectory( Folder );
			FString Base = FString::Printf( TEXT("%s") PATH_SEPARATOR TEXT("%s_%s_%s"), Folder, Map, Camera, Mode.Name );
			if
			(	UViewport::WritePng( *(Base + TEXT(".png")), &Own[0](0), ShotX, ShotY )
			&&	UViewport::WritePng( *(Base + TEXT(".twin.png")), &Other[0](0), ShotX, ShotY ) )
			{
				Wrote = FString::Printf( TEXT(" pictures=Benchmark/%s_%s_%s.png,.twin.png"), Map, Camera, Mode.Name );
				Pictures++;
				PictureMap		= iMap;
				PictureCamera	= iCamera;
			}
		}
		debugf( TEXT("Benchmark: differ map=%s camera=%s mode=%s twin=%s box=%i,%i-%i,%i%s pixels:%s"),
			Map, Camera, Mode.Name, TwinName, Lo[0], Lo[1], Hi[0], Hi[1], *Wrote, *Samples );
	}

	// What comes next.
	if( ++iMode>=Modes.Num() )
	{
		iMode = 0;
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
		// Once the game is up, with whatever level it starts on: the modes
		// of the run, all of them or those asked for; one, whatever it is
		// called, if the device traces no rays.
		if( Level && StateFrames>=5 )
		{
			Traces = Viewport->RenDev->TracesShadows();
			for( INT i=0; i<ARRAY_COUNT(GBenchmarkModes); i++ )
			{
				UBOOL Wanted = !ModeNames.Num();
				for( INT j=0; j<ModeNames.Num(); j++ )
					Wanted |= appStricmp( *ModeNames(j), GBenchmarkModes[i].Name )==0;
				if( Wanted && (Traces || !Modes.Num()) )
					Modes.AddItem( i );
			}
			if( !Modes.Num() )
				Modes.AddItem( 0 );
			debugf( TEXT("Benchmark: %s, %ix%i%s, %s"), Viewport->RenDev->GetClass()->GetPathName(), Viewport->SizeX, Viewport->SizeY,
				Viewport->IsFullscreen() ? TEXT(" full screen") : TEXT(""),
				Traces ? *FString::Printf( TEXT("%i ray tracing modes"), Modes.Num() ) : TEXT("without ray tracing, which the device hasn't") );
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
		INT Picture = ModeFrame - (WarmFrames + Frames);
		if( ModeFrame>WarmFrames && Picture<=0 )
		{
			FrameMs.AddItem( (FLOAT)(FrameTime * 1000.0) );
			FStringOutputDevice Said;
			Viewport->RenDev->Exec( TEXT("GetGpuTime"), Said );
			if( Said.Len() )
			{
				const TCHAR* S = *Said;
				GpuMs.AddItem( appAtof(S) );
				S = appStrchr( S, ' ' );
				BuildMs.AddItem( S ? appAtof(S+1) : 0.f );
				S = S ? appStrchr( S+1, ' ' ) : NULL;
				WaitMs.AddItem( S ? appAtof(S+1) : 0.f );
			}
			if( Picture==0 )
			{
				// The pictures come next: the twin's first, if it has one.
				// They are all of this frame's moment.
				Viewport->RenDev->GetStats( Stats );
				HoldsClock = 1;
				if( Twin!=INDEX_NONE )
					SetMode( Viewport, Twin );
			}
		}
		else if( Picture>0 )
		{
			// With a twin: its frame, the mode's two, its second. Without:
			// the mode's two.
			UBOOL Twins	= Twin!=INDEX_NONE;
			UBOOL Mine	= !Twins || Picture==2 || Picture==3;
			INT Which	= Twins ? (Picture>2) : Picture-1;
			TArray<FColor>& Pixels = Mine ? Own[Which] : Other[Which];
			ShotX = Viewport->SizeX;
			ShotY = Viewport->SizeY;
			Pixels.Empty();
			Pixels.Add( ShotX * ShotY );
			Viewport->RenDev->ReadPixels( &Pixels(0), 32 );
			if( Picture<(Twins ? 4 : 2) )
			{
				if( Twins && Picture!=2 )
					SetMode( Viewport, Picture==1 ? Modes(iMode) : Twin );
			}
			else
			{
				HoldsClock = 0;
				EndMode( Level );
				Own[0].Empty(); Own[1].Empty(); Other[0].Empty(); Other[1].Empty();
				if( iCamera<Cameras.Num() )
					BeginMode( Viewport );
				else
				{
					SetMode( Viewport, Modes(0) );
					NextMap( Engine, Viewport, Level );
				}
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
