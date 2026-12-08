/*=============================================================================
	UnMetrics.h: the time between frames, for the METRICS overlay and the log.

	The game engine tells GFrameMetrics each time a frame is shown. Every
	half second it sums up the frames since for the overlay (UClient's
	Metrics, the METRICS command, Render's URender::DrawMetrics), and for
	each map it keeps a histogram of frame times that it sums up in the log
	when the map is left, with the frames that took far longer than the
	ones around them.
=============================================================================*/

// Whether our overlays (METRICS) are drawn: SHOT turns them off while it
// draws the frame it saves.
ENGINE_API extern UBOOL GDrawOverlays;

// What the METRICS overlay shows (UClient::Metrics).
enum EMetricsLevel
{
	METRICS_Off		= 0,	// Nothing.
	METRICS_Normal	= 1,	// The average frame rate.
	METRICS_High	= 2,	// Frame rate and times, the engine's times and what was drawn.
	METRICS_MAX		= 3,
};

// The frames shown in the last half second or so.
struct FFrameSummary
{
	INT		Frames;		// Frames summed up; 0 before the first half second.
	FLOAT	Fps;		// Frames a second, on average.
	FLOAT	AvgMs;		// Their average time, in milliseconds.
	FLOAT	MinMs;		// The quickest.
	FLOAT	MaxMs;		// The slowest.
	FLOAT	LowFps;		// The rate the slowest 1% of the recent frames ran at.
};

class ENGINE_API FFrameMetrics
{
public:
	FFrameMetrics();

	// A frame was shown at Now (appSeconds).
	void Frame( FTime Now );

	// A map starts or ends; each logs a summary of the frames on it.
	void BeginMap( const TCHAR* InMapName );
	void EndMap();

	// The last half second's frames.
	const FFrameSummary& Summary() const { return Current; }

private:
	enum { RECENT=512 };						// The frames kept for the 1% low.
	enum { BUCKETS=1000 };						// The histogram's buckets...
	static constexpr FLOAT BUCKETS_PER_MS=4.f;	// ...a quarter of a millisecond each, to 250 ms.
	static constexpr FLOAT HITCH_MS=250.f;		// A frame at least this long is a hitch...
	static constexpr FLOAT HITCH_RATIO=4.f;		// ...if it took this many times the recent average.
	enum { MAX_HITCH_LOGS=10 };					// The hitches logged for each map.

	FFrameSummary	Current;
	FTime			LastTime;			// When the last frame was shown, or 0 after a pause.

	// The current window.
	INT				WinFrames;
	DOUBLE			WinSeconds;
	FLOAT			WinMinMs, WinMaxMs;

	// The recent frames.
	FLOAT			Recent[RECENT];
	INT				NumRecent, NextRecent;
	FLOAT			AverageMs;			// A running average, to spot hitches.

	// The map's frames.
	TCHAR			MapName[64];
	UBOOL			InMap;
	FTime			MapStart;
	INT				MapFrames;
	DOUBLE			MapSeconds;
	FLOAT			MapWorstMs, MapWorstAt;
	INT				MapHitches;
	INT				Histogram[BUCKETS+1];	// The last bucket counts the frames past 250 ms.

	void Publish();
	void LogMap();
};

ENGINE_API extern FFrameMetrics GFrameMetrics;

/*-----------------------------------------------------------------------------
	The end.
-----------------------------------------------------------------------------*/
