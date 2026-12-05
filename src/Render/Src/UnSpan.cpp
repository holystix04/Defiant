/*=============================================================================
	UnSpan.cpp: span buffers.
=============================================================================*/

#include "Render.h"

// Appends a new span to the list being built.
#define ADD_SPAN(START,END)\
{\
	NewSpan        = New<FSpan>(*Mem,1,4);\
	*PrevLink      = NewSpan;\
	NewSpan->Start = START;\
	NewSpan->End   = END;\
	PrevLink       = &(NewSpan->Next);\
	ValidLines++;\
};

/*-----------------------------------------------------------------------------
	Allocation.
-----------------------------------------------------------------------------*/

// Makes the index of a range of lines. The spans are for the caller to make.
void FSpanBuffer::AllocIndex( SWORD AllocStartY, SWORD AllocEndY, FMemStack* MemStack )
{
	guard(FSpanBuffer::AllocIndex);
	Mem        = MemStack;
	StartY     = AllocStartY;
	EndY       = AllocEndY;
	ValidLines = 0;

	if( StartY <= EndY )
		Index = New<FSpan*>(*Mem,AllocEndY-AllocStartY);
	else
		Index = NULL;

	Mark = FMemMark(*MemStack);
	unguardf(( TEXT("(%i-%i)"), AllocStartY, AllocEndY ));
}

// Makes the buffer of a whole screen, all of it free.
void FSpanBuffer::AllocIndexForScreen( SWORD SXR, SWORD SYR, FMemStack* MemStack )
{
	guard(FSpanBuffer::AllocIndexForScreen);
	int i;

	Mem    = MemStack;
	StartY = 0;
	EndY   = ValidLines = SYR;

	Index       = New<FSpan*>(*Mem,SYR);
	FSpan* List = New<FSpan>(*Mem,SYR);
	for( i=0; i<SYR; i++ )
	{
		Index[i]      = &List[i];
		List[i].Start = 0;
		List[i].End   = SXR;
		List[i].Next  = NULL;
	}
	unguard;
}

// Gives the memory back.
void FSpanBuffer::Release()
{
	guard(FSpanBuffer::Release);
	Mark.Pop();
	unguard;
}

// The range of lines that still have free spans, 0,0 when none has.
void FSpanBuffer::GetValidRange( SWORD* ValidStartY, SWORD* ValidEndY )
{
	if( ValidLines )
	{
		FSpan** Line;
		int NewStartY, NewEndY;

		NewStartY = StartY;
		Line      = &Index[0];
		while( *Line==NULL )
		{
			Line++;
			NewStartY++;
		}

		NewEndY   = EndY;
		Line      = &Index[EndY-StartY-1];
		while( *Line==NULL )
		{
			Line--;
			NewEndY--;
		}

		*ValidStartY = NewStartY;
		*ValidEndY   = NewEndY;
	}
	else *ValidStartY = *ValidEndY = 0;
}

/*-----------------------------------------------------------------------------
	Occlusion.
-----------------------------------------------------------------------------*/

// Whether any part of a rectangle is still free.
INT FSpanBuffer::BoxIsVisible( INT X1, INT Y1, INT X2, INT Y2 )
{
	guard(FSpanBuffer::BoxIsVisible);
	FSpan **ScreenIndex, *Span;

	if( Y1 >= EndY )
		return 0;
	if( Y2 <= StartY )
		return 0;
	if( Y1 < StartY )
		Y1 = StartY;
	if( Y2 > EndY )
		Y2 = EndY;

	// The last line first, then the others from the top.
	ScreenIndex = &Index[Y1-StartY];
	int Count   = Y2-Y1;
	Span        = *(ScreenIndex + Count - 1);
	while( --Count >= 0 )
	{
		while( Span && X2>Span->Start )
		{
			if( X1 < Span->End )
				return 1;
			Span = Span->Next;
		}
		Span = *ScreenIndex++;
	}
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Clipping rasterizations to the screen.
-----------------------------------------------------------------------------*/

// Fills this buffer with the free parts of a rasterized polygon and takes
// them away from the screen's. Returns whether there were any. The lines of
// this buffer must include the polygon's.
INT FSpanBuffer::CopyFromRasterUpdate( FSpanBuffer& Screen, SWORD RasterStartY, SWORD RasterEndY, FRasterSpan* Raster )
{
	guard(FSpanBuffer::CopyFromRasterUpdate);
	FRasterSpan *Line;
	FSpan **ScreenIndex, *NewScreenSpan, *NewSpan, *ScreenSpan, **PrevScreenLink;
	FSpan **TempIndex, **PrevLink;
	INT i, OurStart, OurEnd, Accept=0;

	if( StartY>RasterStartY || EndY<RasterEndY )
	{
		debugf( NAME_Warning, TEXT("Illegal span range <%i,%i> <%i,%i>"), StartY, EndY, RasterStartY, RasterEndY );
		return 0;
	}

	OurStart  = Max( RasterStartY, Screen.StartY );
	OurEnd    = Min( RasterEndY,   Screen.EndY   );
	TempIndex = &Index[0];

	// The polygon may be off the screen.
	if( OurStart>=OurEnd )
	{
		for( i=StartY; i<EndY; i++ )
			*(TempIndex++) = NULL;
		return 0;
	}

	for( i=StartY; i<OurStart; i++ )
		*(TempIndex++) = NULL;

	Line        = Raster + OurStart - RasterStartY;
	ScreenIndex = Screen.Index + OurStart - Screen.StartY;

	for( i=OurStart; i<OurEnd; i++ )
	{
		PrevScreenLink = ScreenIndex;
		ScreenSpan     = *(ScreenIndex++);
		PrevLink       = TempIndex++;

		// Nothing to do if the screen's line is full or the polygon's empty.
		if( (!ScreenSpan) || (Line->X[1] <= Line->X[0]) )
			goto NextLine;

		// Skip the spans left of the polygon.
		while( ScreenSpan->End <= Line->X[0] )
		{
			PrevScreenLink = &(ScreenSpan->Next);
			ScreenSpan     = ScreenSpan->Next;
			if( ScreenSpan==NULL )
				goto NextLine;
		}

		// A span that the polygon's left edge cuts.
		if( ScreenSpan->Start < Line->X[0] )
		{
			Accept = 1;
			ADD_SPAN( Line->X[0], Min(Line->X[1],ScreenSpan->End) );

			if( ScreenSpan->End > Line->X[1] )
			{
				// The right edge cuts it too, which leaves two of it.
				NewScreenSpan        = New<FSpan>(*Screen.Mem,1,4);
				NewScreenSpan->Start = Line->X[1];
				NewScreenSpan->End   = ScreenSpan->End;
				NewScreenSpan->Next  = ScreenSpan->Next;

				ScreenSpan->Next     = NewScreenSpan;
				ScreenSpan->End      = Line->X[0];

				Screen.ValidLines++;
				goto NextLine;
			}
			else
			{
				ScreenSpan->End = Line->X[0];

				PrevScreenLink  = &(ScreenSpan->Next);
				ScreenSpan      = ScreenSpan->Next;
				if( ScreenSpan==NULL )
					goto NextLine;
			}
		}

		// The spans that the polygon covers.
		while( ScreenSpan->End <= Line->X[1] )
		{
			Accept = 1;
			ADD_SPAN( ScreenSpan->Start, ScreenSpan->End );

			*PrevScreenLink = ScreenSpan->Next;
			ScreenSpan      = ScreenSpan->Next;
			Screen.ValidLines--;
			if( ScreenSpan==NULL )
				goto NextLine;
		}

		// A span that the right edge cuts.
		if( ScreenSpan->Start < Line->X[1] )
		{
			Accept = 1;
			ADD_SPAN( ScreenSpan->Start, Line->X[1] );
			ScreenSpan->Start = Line->X[1];
		}
		NextLine:
		*PrevLink = NULL;
		Line++;
	}
	for( i=OurEnd; i<EndY; i++ )
		*(TempIndex++) = NULL;

	return Accept;
	unguard;
}

// Fills this buffer with the free parts of a rasterized polygon and leaves
// the screen's as it is. Returns whether there were any.
INT FSpanBuffer::CopyFromRaster( FSpanBuffer& Screen, SWORD RasterStartY, SWORD RasterEndY, FRasterSpan* Raster )
{
	guard(FSpanBuffer::CopyFromRaster);
	FRasterSpan *Line;
	FSpan **ScreenIndex, *ScreenSpan;
	FSpan **TempIndex, **PrevLink, *NewSpan;
	int i, OurStart, OurEnd, Accept=0;

	OurStart  = Max( RasterStartY, Screen.StartY );
	OurEnd    = Min( RasterEndY,   Screen.EndY   );
	TempIndex = &Index[0];

	// The polygon may be off the screen.
	if( OurStart>=OurEnd )
	{
		for( i=StartY; i<EndY; i++ )
			*(TempIndex++) = NULL;
		return 0;
	}

	for( i=StartY; i<OurStart; i++ )
		*(TempIndex++) = NULL;

	Line        = Raster + OurStart - RasterStartY;
	ScreenIndex = Screen.Index + OurStart - Screen.StartY;

	for( i=OurStart; i<OurEnd; i++ )
	{
		ScreenSpan = *(ScreenIndex++);
		PrevLink   = TempIndex++;

		// Nothing to do if the screen's line is full or the polygon's empty.
		if( !ScreenSpan || Line->X[1] <= Line->X[0] )
			goto NextLine;

		// Skip the spans left of the polygon.
		while( ScreenSpan->End <= Line->X[0] )
		{
			ScreenSpan = ScreenSpan->Next;
			if( !ScreenSpan )
				goto NextLine;
		}

		// A span that the polygon's left edge cuts.
		if( ScreenSpan->Start < Line->X[0] )
		{
			Accept = 1;
			ADD_SPAN( Line->X[0], Min(Line->X[1],ScreenSpan->End) );
			ScreenSpan = ScreenSpan->Next;
			if( !ScreenSpan )
				goto NextLine;
		}

		// The spans that the polygon covers.
		while( ScreenSpan->End <= Line->X[1] )
		{
			Accept = 1;
			ADD_SPAN( ScreenSpan->Start, ScreenSpan->End );
			ScreenSpan = ScreenSpan->Next;
			if( !ScreenSpan )
				goto NextLine;
		}

		// A span that the right edge cuts.
		if( ScreenSpan->Start < Line->X[1] )
		{
			Accept = 1;
			ADD_SPAN( ScreenSpan->Start, Line->X[1] );
		}
		NextLine:
		*PrevLink = NULL;
		Line++;
	}
	for( i=OurEnd; i<EndY; i++ )
		*(TempIndex++) = NULL;

	return Accept;
	unguard;
}

/*-----------------------------------------------------------------------------
	Merging.
-----------------------------------------------------------------------------*/

// Adds another buffer's spans to this one's, with a larger index if this
// one's is too small.
void FSpanBuffer::MergeWith( const FSpanBuffer& Other )
{
	guard(FSpanBuffer::MergeWith);

	if( Other.StartY<StartY || Other.EndY>EndY )
	{
		int NewStartY = Min( StartY, Other.StartY );
		int NewEndY   = Max( EndY,   Other.EndY   );
		int NewNum    = NewEndY - NewStartY;
		FSpan** NewIndex = New<FSpan*>(*Mem,NewNum);

		appMemzero( &NewIndex[0                    ],        (StartY-NewStartY)*sizeof(FSpan*) );
		appMemcpy ( &NewIndex[StartY-NewStartY     ], Index, (EndY     -StartY)*sizeof(FSpan*) );
		appMemzero( &NewIndex[NewNum-(NewEndY-EndY)],        (NewEndY  -EndY  )*sizeof(FSpan*) );

		StartY = NewStartY;
		EndY   = NewEndY;
		Index  = NewIndex;
	}

	FSpan** ThisIndex  = &Index[Other.StartY - StartY];
	FSpan** OtherIndex = &Other.Index[0];
	FSpan *ThisSpan, *OtherSpan, *TempSpan, **PrevLink;
	for( int i=Other.StartY; i<Other.EndY; i++ )
	{
		PrevLink  = ThisIndex;
		ThisSpan  = *(ThisIndex++);
		OtherSpan = *(OtherIndex++);

		while( ThisSpan && OtherSpan )
		{
			if( OtherSpan->End < ThisSpan->Start )
			{
				// The other's span comes first.
				*PrevLink = TempSpan = New<FSpan>(*Mem,1,4);
				TempSpan->Start      = OtherSpan->Start;
				TempSpan->End        = OtherSpan->End;
				TempSpan->Next       = ThisSpan;
				PrevLink             = &TempSpan->Next;

				OtherSpan            = OtherSpan->Next;

				ValidLines++;
			}
			else if( OtherSpan->Start <= ThisSpan->End )
			{
				// They touch: ours grows, over all that it reaches.
				*PrevLink        = ThisSpan;
				ThisSpan->Start  = Min( ThisSpan->Start, OtherSpan->Start );
				ThisSpan->End    = Max( ThisSpan->End,   OtherSpan->End   );
				TempSpan         = ThisSpan;

				PrevLink         = &ThisSpan->Next;
				ThisSpan         = ThisSpan->Next;
				OtherSpan        = OtherSpan->Next;

				for( ; ; )
				{
					if( ThisSpan && (ThisSpan->Start <= TempSpan->End) )
					{
						TempSpan->End = Max( ThisSpan->End, TempSpan->End );
						ThisSpan      = ThisSpan->Next;
						ValidLines--;
					}
					else if( OtherSpan && (OtherSpan->Start <= TempSpan->End) )
					{
						TempSpan->End = Max( TempSpan->End, OtherSpan->End );
						OtherSpan     = OtherSpan->Next;
					}
					else break;
				}
			}
			else
			{
				// Ours comes first.
				*PrevLink = ThisSpan;
				PrevLink  = &ThisSpan->Next;
				ThisSpan  = ThisSpan->Next;
			}
		}
		while( OtherSpan )
		{
			// What is left of the other's.
			*PrevLink = TempSpan = New<FSpan>(*Mem,1,4);
			TempSpan->Start      = OtherSpan->Start;
			TempSpan->End        = OtherSpan->End;
			PrevLink             = &TempSpan->Next;

			OtherSpan            = OtherSpan->Next;

			ValidLines++;
		}
		*PrevLink = ThisSpan;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Copying.
-----------------------------------------------------------------------------*/

// Copies another buffer's index; the spans stay shared.
void FSpanBuffer::CopyIndexFrom( const FSpanBuffer& Source, FMemStack* Mem )
{
	guard(FSpanBuffer::CopyIndexFrom);
	StartY = Source.StartY;
	EndY   = Source.EndY;

	Index  = New<FSpan*>(*Mem,Source.EndY-Source.StartY);
	appMemcpy( &Index[0], &Source.Index[0], (Source.EndY-Source.StartY) * sizeof(FSpan*) );
	unguard;
}

/*-----------------------------------------------------------------------------
	Checks.
-----------------------------------------------------------------------------*/

// Stops if any span is left.
void FSpanBuffer::AssertEmpty( TCHAR* Name )
{
	guard(FSpanBuffer::AssertEmpty);
	FSpan **TempIndex, *Span;
	int i;

	TempIndex = Index;
	for( i=StartY; i<EndY; i++ )
	{
		Span = *(TempIndex++);
		while( Span!=NULL )
		{
			appErrorf( TEXT("%s not empty, line=%i<%i>%i, start=%i, end=%i"), Name, StartY, i, EndY, Span->Start, Span->End );
			Span = Span->Next;
		}
	}
	unguard;
}

// Stops if no span is left.
void FSpanBuffer::AssertNotEmpty( TCHAR* Name )
{
	guard(FSpanBuffer::AssertNotEmpty);
	FSpan **TempIndex, *Span;
	int i, NotEmpty=0;

	TempIndex = Index;
	for( i=StartY; i<EndY; i++ )
	{
		Span = *(TempIndex++);
		while( Span!=NULL )
		{
			if( Span->Start>=Span->End )
				appErrorf( TEXT("%s contains %i-length span"), Name, Span->End-Span->Start );
			NotEmpty = 1;
			Span     = Span->Next;
		}
	}
	if( !NotEmpty )
		appErrorf( TEXT("%s is empty"), Name );
	unguard;
}

// Stops if a span of the first or last line is empty or overlaps another,
// or if the count of spans is wrong.
void FSpanBuffer::AssertValid( TCHAR* Name )
{
	guard(FSpanBuffer::AssertValid);
	FSpan **TempIndex, *Span;
	int i, PrevEnd, c=0;

	TempIndex = Index;
	for( i=StartY; i<EndY; i++ )
	{
		PrevEnd = -1000;
		Span    = *(TempIndex++);
		while( Span )
		{
			if( (i==StartY) || (i==(EndY-1)) )
			{
				if( (PrevEnd!=-1000) && (PrevEnd >= Span->Start) )
					appErrorf( TEXT("%s contains %i-length overlap, line %i/%i"), Name, PrevEnd-Span->Start, i-StartY, EndY-StartY );
				if( Span->Start>=Span->End )
					appErrorf( TEXT("%s contains %i-length span, line %i/%i"), Name, Span->End-Span->Start, i-StartY, EndY-StartY );
				PrevEnd = Span->End;
			}
			Span = Span->Next;
			c++;
		}
	}
	if( c!=ValidLines )
		appErrorf( TEXT("%s bad ValidLines: claimed=%i, correct=%i"), Name, ValidLines, c );
	unguard;
}

// The same, but the count only has to be zero when there are no spans.
void FSpanBuffer::AssertGoodEnough( TCHAR* Name )
{
	guard(FSpanBuffer::AssertGoodEnough);
	FSpan **TempIndex, *Span;
	int i, PrevEnd, c=0;

	TempIndex = Index;
	for( i=StartY; i<EndY; i++ )
	{
		PrevEnd = -1000;
		Span    = *(TempIndex++);
		while( Span )
		{
			if( (i==StartY) || (i==(EndY-1)) )
			{
				if( (PrevEnd!=-1000) && (PrevEnd >= Span->Start) )
					appErrorf( TEXT("%s contains %i-length overlap, line %i/%i"), Name, PrevEnd-Span->Start, i-StartY, EndY-StartY );
				if( Span->Start>=Span->End )
					appErrorf( TEXT("%s contains %i-length span, line %i/%i"), Name, Span->End-Span->Start, i-StartY, EndY-StartY );
				PrevEnd = Span->End;
			}
			Span = Span->Next;
			c++;
		}
	}
	if( (c==0) != (ValidLines==0) )
		appErrorf( TEXT("%s bad ValidLines: claimed=%i, correct=%i"), Name, ValidLines, c );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
