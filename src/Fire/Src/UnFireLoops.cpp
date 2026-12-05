/*=============================================================================
	UnFireLoops.cpp: the inner loops of the fire and water textures.

	The original ran these as self-modifying assembly (UnFire.asm,
	UnFireP2.asm and UnWater.asm, with Pentium and Pentium Pro orderings of
	the same loops). This is the same arithmetic in C++: every texel comes out
	as the assembly made it.
=============================================================================*/

#include "Core.h"
#include "UnFireLoops.h"

// A coordinate wrapped into 0..Size-1.
static inline INT Wrap( INT Value, INT Size )
{
	Value %= Size;
	return Value<0 ? Value+Size : Value;
}

/*-----------------------------------------------------------------------------
	Fire.
-----------------------------------------------------------------------------*/

//
// Each texel becomes Table[ the sum of three neighbours from the row below
// (left, under and right) and the one under that ]. The rows are updated
// from the top, so each reads rows not yet updated; the last two read the
// top rows as they were before the update, so the fire tiles vertically.
// Left and right wrap.
//
void FireWrap( BYTE* Bits, const BYTE* Table, INT XSize, INT YSize )
{
	BYTE Top[2*FIRE_MAX_WIDTH];
	appMemcpy( Top, Bits, 2*XSize );
	for( INT y=0; y<YSize; y++ )
	{
		BYTE*       Line   = Bits + y*XSize;
		const BYTE* Below1 = y+1<YSize ? Line+XSize   : Top + (y+1-YSize)*XSize;
		const BYTE* Below2 = y+2<YSize ? Line+2*XSize : Top + (y+2-YSize)*XSize;
		for( INT x=0; x<XSize; x++ )
			Line[x] = Table[ Below1[Wrap(x-1,XSize)] + Below1[x] + Below1[Wrap(x+1,XSize)] + Below2[x] ];
	}
}

//
// The slower rise: the three neighbours come from the texel's own row (as it
// was before this update) and the fourth from the row below, so the flames
// climb one row per update. The last row reads the old top row.
//
void FireSlow( BYTE* Bits, const BYTE* Table, INT XSize, INT YSize )
{
	BYTE Top[FIRE_MAX_WIDTH], Row[FIRE_MAX_WIDTH];
	appMemcpy( Top, Bits, XSize );
	for( INT y=0; y<YSize; y++ )
	{
		BYTE*       Line  = Bits + y*XSize;
		const BYTE* Below = y+1<YSize ? Line+XSize : Top;
		appMemcpy( Row, Line, XSize );
		for( INT x=0; x<XSize; x++ )
			Line[x] = Table[ Row[Wrap(x-1,XSize)] + Row[x] + Row[Wrap(x+1,XSize)] + Below[x] ];
	}
}

/*-----------------------------------------------------------------------------
	Water.
-----------------------------------------------------------------------------*/

//
// The water is two interleaved height fields at half resolution, in rows of
// XSize/2 cells: an even field, on the even texel rows and columns, and an
// odd one, offset by a texel in each direction. A row of the even field is
// followed in memory by the odd field's row of the same number.
//
// Each call updates one field from the other. A cell's four diagonal
// neighbours in the other field give its new height through WaveTable:
// WaveTable[ the neighbours' sum - twice the cell ]. Its 2x2 block of texels
// is lit through RenderTable by slopes: the right-hand neighbours less the
// cells two columns to their left, the lower one alone for the bottom row
// of the block and the mean of both (rounded down) for the top row. Each
// texel takes the sum of the slopes on its left and right. Both tables are
// indexed from their middle, as the sums can be negative. Everything wraps.
//
struct FWaterFields
{
	BYTE* Heights;
	INT   XCells, YCells;
	BYTE& Even( INT X, INT Y ) {return Heights[ Wrap(Y,YCells)*2*XCells + Wrap(X,XCells) ];}
	BYTE& Odd ( INT X, INT Y ) {return Heights[ Wrap(Y,YCells)*2*XCells + XCells + Wrap(X,XCells) ];}
};

void Water( BYTE* Bits, BYTE* Heights, const BYTE* RenderTable, const BYTE* WaveTable, INT XSize, INT YSize, DWORD Parity )
{
	FWaterFields F = { Heights, XSize/2, YSize/2 };
	const BYTE* Render = RenderTable + 512;
	const BYTE* Wave   = WaveTable   + 512;

	// Texel (X,Y), wrapped.
	auto Texel = [&]( INT X, INT Y ) -> BYTE& { return Bits[ Wrap(Y,YSize)*XSize + Wrap(X,XSize) ]; };

	// One cell: its new height from the neighbours E (up left), G (up right),
	// F (down left) and H (down right); the texels of the block whose lower
	// right corner is (X,Y), from the slopes against A, C, B and D, the cells
	// two columns to the left of each.
	auto Cell = [&]( BYTE& Height, INT E, INT G, INT FF, INT H, INT A, INT C, INT B, INT D, INT X, INT Y )
	{
		Height = Wave[ E + G + FF + H - 2*Height ];
		INT Lower     = H  - D;
		INT LowerLeft = FF - B;
		INT Upper     = (G - C + Lower    ) >> 1;
		INT UpperLeft = (E - A + LowerLeft) >> 1;
		Texel(X-1,Y-1) = Render[ UpperLeft + Upper ];
		Texel(X,  Y-1) = Render[ Upper + Upper ];
		Texel(X-1,Y  ) = Render[ LowerLeft + Lower ];
		Texel(X,  Y  ) = Render[ Lower + Lower ];
	};

	if( !(Parity & 1) )
	{
		// The even field, from the odd one: cell (x,y) is at texel (2x,2y).
		for( INT y=0; y<F.YCells; y++ )
			for( INT x=0; x<F.XCells; x++ )
				Cell
				(
					F.Even(x,y),
					F.Odd(x-1,y-1), F.Odd(x,y-1), F.Odd(x-1,y), F.Odd(x,y),
					F.Odd(x-3,y-1), F.Odd(x-2,y-1), F.Odd(x-3,y), F.Odd(x-2,y),
					2*x, 2*y
				);
	}
	else
	{
		// The odd field, from the even one: cell (x,y) is at texel (2x+1,2y+1).
		for( INT y=0; y<F.YCells; y++ )
			for( INT x=0; x<F.XCells; x++ )
				Cell
				(
					F.Odd(x,y),
					F.Even(x,y), F.Even(x+1,y), F.Even(x,y+1), F.Even(x+1,y+1),
					F.Even(x-2,y), F.Even(x-1,y), F.Even(x-2,y+1), F.Even(x-1,y+1),
					2*x+1, 2*y+1
				);
	}
}

/*-----------------------------------------------------------------------------
	Wet and ice.
-----------------------------------------------------------------------------*/

//
// Each texel of a row of the wet texture becomes the source texel it
// displaces to: Source[ (texel + u) & UMask ].
//
void WetRow( BYTE* Line, const BYTE* Source, INT XSize, INT UMask )
{
	for( INT u=0; u<XSize; u++ )
		Line[u] = Source[ (Line[u] + u) & UMask ];
}

//
// A row of ice with the glass panned by UDisp: each texel is the source
// texel the glass displaces it to.
//
void IceRowGlassPans( BYTE* Line, const BYTE* Source, const BYTE* Glass, INT XSize, INT UMask, INT UDisp )
{
	for( INT u=0; u<XSize; u++ )
		Line[u] = Source[ (Glass[(u + UDisp) & UMask] + u) & UMask ];
}

//
// A row of ice with the source panned by UDisp instead.
//
void IceRowSourcePans( BYTE* Line, const BYTE* Source, const BYTE* Glass, INT XSize, INT UMask, INT UDisp )
{
	for( INT u=0; u<XSize; u++ )
		Line[u] = Source[ (Glass[u] + u + UDisp) & UMask ];
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
