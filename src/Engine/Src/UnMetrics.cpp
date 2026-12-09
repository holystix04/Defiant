/*=============================================================================
	UnMetrics.cpp: the time between frames, for the METRICS overlay and the
	log (UnMetrics.h).
=============================================================================*/

#include "EnginePrivate.h"

ENGINE_API FFrameMetrics GFrameMetrics;
ENGINE_API UBOOL GDrawOverlays = 1;

// How often the overlay's figures change, in seconds: often enough to follow
// the game, seldom enough to read.
static const DOUBLE WINDOW_SECONDS = 0.5;

static QSORT_RETURN CDECL CompareFloats( const FLOAT* A, const FLOAT* B )
{
	return *A<*B ? -1 : *A>*B ? 1 : 0;
}

FFrameMetrics::FFrameMetrics()
{
	appMemzero( &Current, sizeof(Current) );
	LastTime	= 0.0;
	WinFrames	= 0;
	WinSeconds	= 0.0;
	WinMinMs	= WinMaxMs = 0.f;
	NumRecent	= NextRecent = 0;
	AverageMs	= 0.f;
	MapName[0]	= 0;
	InMap		= 0;
	MapStart	= 0.0;
	MapFrames	= 0;
	MapSeconds	= 0.0;
	MapWorstMs	= MapWorstAt = 0.f;
	MapHitches	= 0;
	appMemzero( Histogram, sizeof(Histogram) );
}

//
// A frame was shown. Its time is the time since the one before.
//
void FFrameMetrics::Frame( FTime Now )
{
	guard(FFrameMetrics::Frame);
	if( LastTime<=0.0 || Now<LastTime )
	{
		LastTime = Now;
		return;
	}
	DOUBLE Seconds	= Now - LastTime;
	FLOAT  Ms		= Seconds * 1000.0;
	LastTime		= Now;

	// The overlay's window.
	WinMinMs = WinFrames ? Min( WinMinMs, Ms ) : Ms;
	WinMaxMs = WinFrames ? Max( WinMaxMs, Ms ) : Ms;
	WinFrames++;
	WinSeconds += Seconds;
	Recent[NextRecent] = Ms;
	NextRecent = (NextRecent+1) % RECENT;
	NumRecent = Min( NumRecent+1, (INT)RECENT );
	if( WinSeconds>=WINDOW_SECONDS )
		Publish();

	// The map's frames, and its hitches: a frame far longer than those
	// around it, such as one that waited for a package or a texture to
	// load. Only the first few are logged, with the time into the map,
	// so that the log's lines about loading can be lined up with them.
	if( InMap )
	{
		MapFrames++;
		MapSeconds += Seconds;
		Histogram[ Min( appFloor(Ms*BUCKETS_PER_MS), (INT)BUCKETS ) ]++;
		FLOAT At = Now - MapStart;
		if( Ms>MapWorstMs )
		{
			MapWorstMs = Ms;
			MapWorstAt = At;
		}
		if( Ms>=HITCH_MS && AverageMs>0.f && Ms>=HITCH_RATIO*AverageMs )
		{
			if( MapHitches<MAX_HITCH_LOGS )
				debugf( NAME_Log, TEXT("Hitch: a %.0f ms frame on %s, %.1f s in (frames had taken %.1f ms)"), Ms, MapName, At, AverageMs );
			else if( MapHitches==MAX_HITCH_LOGS )
				debugf( NAME_Log, TEXT("Hitch: more on %s are counted, not logged"), MapName );
			MapHitches++;
		}
	}

	// The running average leaves the hitch itself out.
	if( AverageMs<=0.f )
		AverageMs = Ms;
	else if( Ms<HITCH_MS || Ms<HITCH_RATIO*AverageMs )
		AverageMs = AverageMs*0.95f + Ms*0.05f;
	unguard;
}

//
// Sums up the window for the overlay.
//
void FFrameMetrics::Publish()
{
	guard(FFrameMetrics::Publish);
	Current.Frames	= WinFrames;
	Current.Fps		= WinFrames / WinSeconds;
	Current.AvgMs	= WinSeconds * 1000.0 / WinFrames;
	Current.MinMs	= WinMinMs;
	Current.MaxMs	= WinMaxMs;

	// The slowest 1% of the recent frames, as a rate.
	FLOAT Sorted[RECENT];
	appMemcpy( Sorted, Recent, NumRecent*sizeof(FLOAT) );
	appQsort( Sorted, NumRecent, sizeof(FLOAT), (QSORT_COMPARE)CompareFloats );
	FLOAT Slow = Sorted[ Clamp( appFloor(NumRecent*0.99f), 0, NumRecent-1 ) ];
	Current.LowFps = Slow>0.f ? 1000.f/Slow : 0.f;

	WinFrames	= 0;
	WinSeconds	= 0.0;
	unguard;
}

//
// A map starts: its frames are counted from the first one shown, so the
// time it took to load is left out.
//
void FFrameMetrics::BeginMap( const TCHAR* InMapName )
{
	guard(FFrameMetrics::BeginMap);
	EndMap();
	appStrncpy( MapName, InMapName, ARRAY_COUNT(MapName) );
	InMap		= 1;
	MapStart	= appRealSeconds();
	MapFrames	= 0;
	MapSeconds	= 0.0;
	MapWorstMs	= MapWorstAt = 0.f;
	MapHitches	= 0;
	appMemzero( Histogram, sizeof(Histogram) );
	LastTime	= 0.0;
	unguard;
}

//
// A map ends: the log gets a summary of its frames.
//
void FFrameMetrics::EndMap()
{
	guard(FFrameMetrics::EndMap);
	if( InMap )
		LogMap();
	InMap		= 0;
	LastTime	= 0.0;
	unguard;
}

void FFrameMetrics::LogMap()
{
	guard(FFrameMetrics::LogMap);
	if( MapFrames==0 || MapSeconds<=0.0 )
		return;

	// The 1% low and the median, from the histogram: the time of the
	// bucket the frame at that place falls into, up to its end.
	FLOAT Low=0.f, Median=0.f;
	INT Count=0;
	INT LowAt=appFloor(MapFrames*0.99f), MedianAt=MapFrames/2;
	for( INT i=0; i<=BUCKETS; i++ )
	{
		Count += Histogram[i];
		FLOAT EndMs = i<BUCKETS ? (i+1.f)/BUCKETS_PER_MS : MapWorstMs;
		if( Median==0.f && Count>MedianAt )
			Median = EndMs;
		if( Low==0.f && Count>LowAt )
			Low = EndMs;
	}
	debugf
	(
		NAME_Log,
		TEXT("Frames on %s: %i in %.1f s, %.1f a second on average, median %.1f ms, 1%% low %.1f a second, slowest %.0f ms at %.1f s in, %i hitches"),
		MapName,
		MapFrames,
		MapSeconds,
		MapFrames / MapSeconds,
		Median,
		Low>0.f ? 1000.f/Low : 0.f,
		MapWorstMs,
		MapWorstAt,
		MapHitches
	);
	unguard;
}

/*-----------------------------------------------------------------------------
	The end.
-----------------------------------------------------------------------------*/
