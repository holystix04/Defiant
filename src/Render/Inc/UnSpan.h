/*=============================================================================
	UnSpan.h: span buffers, the free parts of the screen's scanlines.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Spans.
-----------------------------------------------------------------------------*/

// One free run of pixels on a scanline, linked to the next one.
class FSpan
{
public:
	SWORD	Start, End;
	FSpan*	Next;

	FSpan()
	{}
	FSpan( SWORD InStart, SWORD InEnd )
	:	Start		( InStart )
	,	End			( InEnd )
	{}
};

// One scanline of a rasterized polygon.
struct FRasterSpan
{
	SWORD X[2];
};

// A rasterized polygon: its scanlines from StartY to EndY.
class FRasterPoly
{
public:
	SWORD		StartY;
	SWORD		EndY;
	FRasterSpan	Lines[ZEROARRAY];
};

/*-----------------------------------------------------------------------------
	FSpanBuffer.
-----------------------------------------------------------------------------*/

// The free spans of a range of scanlines.
class RENDER_API FSpanBuffer
{
public:
	SWORD		StartY;		// First line.
	SWORD		EndY;		// Last line + 1.
	SWORD		ValidLines;	// How many lines still have free spans.
	FSpan**		Index;		// First span of each line, NULL if there is none.
	FMemStack*	Mem;		// Where the spans live.
	FMemMark	Mark;		// Top of that stack before they were made.

	// Constructors.
	FSpanBuffer()
	{}
	FSpanBuffer( const FSpanBuffer& Source, FMemStack& InMem )
	:	StartY		( Source.StartY )
	,	EndY		( Source.EndY )
	,	ValidLines	( Source.ValidLines )
	,	Index		( new(InMem,Source.EndY-Source.StartY)FSpan* )
	,	Mem			( &InMem )
	,	Mark		( InMem )
	{
		for( INT i=0; i<EndY-StartY; i++ )
		{
			FSpan** Link = &Index[i];
			for( FSpan* Span=Source.Index[i]; Span; Span=Span->Next )
			{
				*Link = new(*Mem,1,4)FSpan( Span->Start, Span->End );
				Link  = &(*Link)->Next;
			}
			*Link = NULL;
		}
	}

	// Allocation.
	void AllocIndex( SWORD AllocStartY, SWORD AllocEndY, FMemStack* Mem );
	void AllocIndexForScreen( SWORD SXR, SWORD SYR, FMemStack* Mem );
	void Release();
	void GetValidRange( SWORD* ValidStartY, SWORD* ValidEndY );

	// Merging and copying.
	void CopyIndexFrom( const FSpanBuffer& Source, FMemStack* Mem );
	void MergeWith( const FSpanBuffer& Other );

	// Taking spans away from the screen's buffer.
	INT CopyFromRaster( FSpanBuffer& ScreenSpanBuffer, SWORD RasterStartY, SWORD RasterEndY, FRasterSpan* Raster );
	INT CopyFromRasterUpdate( FSpanBuffer& ScreenSpanBuffer, SWORD RasterStartY, SWORD RasterEndY, FRasterSpan* Raster );

	// Occlusion.
	INT BoxIsVisible( INT X1, INT Y1, INT X2, INT Y2 );

	// Checks.
	void AssertEmpty( TCHAR* Name );
	void AssertNotEmpty( TCHAR* Name );
	void AssertValid( TCHAR* Name );
	void AssertGoodEnough( TCHAR* Name );
};

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
