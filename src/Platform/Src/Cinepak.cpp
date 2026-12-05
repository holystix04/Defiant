/*=============================================================================
	Cinepak.cpp: the Cinepak video decoder (Cinepak.h).

	Every number in the stream is big-endian. A frame is a 10-byte header
	(flags, a 24-bit length, the width, the height and the number of strips)
	and its strips. A strip is a 12-byte header (its kind, its 16-bit length
	counting the header, and its top, left, bottom and right edges) and
	chunks, each a 16-bit kind and a 16-bit length that counts the chunk's
	4-byte header:

	- 0x2000-0x27FF, codebooks: bit 0x0200 picks the V1 codebook over the
	  V4 one, 0x0400 luma only (4 bytes an entry, not 6) and 0x0100 a
	  partial update, in which a 32-bit mask before each run of 32 entries
	  says, from its top bit down, which of them are given.
	- 0x3000, a picture: a 32-bit mask before each run of 32 blocks says,
	  from its top bit down, whether each block is V4 (four indices) or V1
	  (one).
	- 0x3100, an update to the picture: for each block, bits from a run of
	  32-bit masks, 0 to leave it, 10 for V1 and 11 for V4.
	- 0x3200, a picture all of V1 blocks, an index each.
=============================================================================*/

#include <string.h>
#include "Cinepak.h"

static inline unsigned Read16( const uint8_t* P ) { return (P[0]<<8) | P[1]; }
static inline unsigned Read24( const uint8_t* P ) { return (P[0]<<16) | (P[1]<<8) | P[2]; }
static inline uint32_t Read32( const uint8_t* P ) { return ((uint32_t)P[0]<<24) | (P[1]<<16) | (P[2]<<8) | P[3]; }

static inline uint32_t Clamp255( int C ) { return C<0 ? 0 : C>255 ? 255 : C; }

//
// A pixel from Cinepak's luma and its signed U and V, by its own
// conversion: R = Y + 2V, G = Y - U/2 - V, B = Y + 2U.
//
static inline uint32_t Colour( int Y, int U, int V )
{
	return 0xFF000000 | (Clamp255(Y + 2*V) << 16) | (Clamp255(Y - (U>>1) - V) << 8) | Clamp255(Y + 2*U);
}

FCinepakDecoder::FCinepakDecoder( int InWidth, int InHeight )
:	Width( InWidth )
,	Height( InHeight )
,	Pixels( (size_t)InWidth*InHeight, 0xFF000000 )
,	Strips( MAX_STRIPS )
{
	memset( Strips.data(), 0, Strips.size()*sizeof(FCodebooks) );
}

bool FCinepakDecoder::DecodeFrame( const uint8_t* Data, size_t Size )
{
	if( Size<10 )
		return false;
	unsigned Flags     = Data[0];
	size_t   Length    = Read24( Data+1 );
	unsigned NumStrips = Read16( Data+8 );
	if( Length<Size )
		Size = Length;
	const uint8_t* P   = Data + 10;
	const uint8_t* End = Data + Size;

	// The strips go down the frame. A strip whose top is given as 0 starts
	// where the last one ended, and its bottom is then its height.
	int Bottom = 0;
	for( unsigned i=0; i<NumStrips && i<MAX_STRIPS; i++ )
	{
		if( End-P<12 )
			return false;
		size_t StripSize = Read16( P+2 );
		int Top   = Read16( P+4 );
		int Left  = Read16( P+6 );
		int Lower = Read16( P+8 );
		int Right = Read16( P+10 );
		if( StripSize<12 || StripSize>(size_t)(End-P) )
			return false;
		if( Top==0 )
		{
			Top    = Bottom;
			Lower += Bottom;
		}
		Bottom = Lower;

		// Unless the frame's flag says otherwise, a strip starts from the
		// codebooks of the one above it.
		if( i>0 && !(Flags & 1) )
			Strips[i] = Strips[i-1];

		if( !DecodeStrip( P+12, StripSize-12, i, Top, Lower, Left, Right ) )
			return false;
		P += StripSize;
	}
	return true;
}

bool FCinepakDecoder::DecodeStrip( const uint8_t* Data, size_t Size, int Strip, int Top, int Bottom, int Left, int Right )
{
	FCodebooks& Books = Strips[Strip];
	const uint8_t* P   = Data;
	const uint8_t* End = Data + Size;
	while( End-P>=4 )
	{
		unsigned Kind  = Read16( P );
		size_t   Chunk = Read16( P+2 );
		if( Chunk<4 || Chunk>(size_t)(End-P) )
			return false;
		const uint8_t* Body = P + 4;
		size_t BodySize     = Chunk - 4;
		switch( Kind & 0xF000 )
		{
			case 0x2000:
				LoadCodebook( (Kind & 0x0200) ? Books.V1 : Books.V4, Body, BodySize, !(Kind & 0x0400), (Kind & 0x0100)!=0 );
				break;
			case 0x3000:
				if( !DrawBlocks( Books, Body, BodySize, Kind, Top, Bottom, Left, Right ) )
					return false;
				break;
			default:
				// Nothing else is known; it is passed over.
				break;
		}
		P += Chunk;
	}
	return true;
}

void FCinepakDecoder::LoadCodebook( FEntry* Codebook, const uint8_t* Data, size_t Size, bool IsColour, bool Partial )
{
	const size_t EntrySize = IsColour ? 6 : 4;
	const uint8_t* P   = Data;
	const uint8_t* End = Data + Size;
	uint32_t Mask = 0, Bit = 0;
	for( int i=0; i<256; i++ )
	{
		if( Partial )
		{
			if( !Bit )
			{
				if( End-P<4 )
					return;
				Mask = Read32( P );
				P   += 4;
				Bit  = 0x80000000;
			}
			bool Given = (Mask & Bit)!=0;
			Bit >>= 1;
			if( !Given )
				continue;
		}
		if( (size_t)(End-P)<EntrySize )
			return;
		int U = 0, V = 0;
		if( IsColour )
		{
			U = (int8_t)P[4];
			V = (int8_t)P[5];
		}
		for( int j=0; j<4; j++ )
			Codebook[i].Pixel[j] = Colour( P[j], U, V );
		P += EntrySize;
	}
}

//
// Draws a codebook entry's 2x2 square at (X,Y), each of its pixels Scale
// pixels wide and high: 2 for a V1 block, 1 for a quarter of a V4 one.
//
void FCinepakDecoder::DrawSquare( int X, int Y, const FEntry& Entry, int Scale )
{
	for( int j=0; j<2*Scale; j++ )
	{
		int Row = Y + j;
		if( Row>=Height )
			return;
		uint32_t* Dest = &Pixels[(size_t)Row*Width];
		const uint32_t* Source = &Entry.Pixel[(j/Scale)*2];
		for( int i=0; i<2*Scale; i++ )
			if( X+i<Width )
				Dest[X+i] = Source[i/Scale];
	}
}

bool FCinepakDecoder::DrawBlocks( const FCodebooks& Books, const uint8_t* Data, size_t Size, unsigned Kind, int Top, int Bottom, int Left, int Right )
{
	const uint8_t* P   = Data;
	const uint8_t* End = Data + Size;
	const bool Update  = (Kind & 0x0100)!=0;
	const bool V1Only  = (Kind & 0x0200)!=0;
	uint32_t Mask = 0, Bit = 0;

	// The next bit of the masks; false at the end of the data.
	auto NextBit = [&]( bool& Out ) -> bool
	{
		if( !Bit )
		{
			if( End-P<4 )
				return false;
			Mask = Read32( P );
			P   += 4;
			Bit  = 0x80000000;
		}
		Out = (Mask & Bit)!=0;
		Bit >>= 1;
		return true;
	};

	for( int Y=Top; Y<Bottom; Y+=4 )
	{
		for( int X=Left; X<Right; X+=4 )
		{
			bool Four = false;
			if( !V1Only )
			{
				bool Coded = true;
				if( Update && !NextBit( Coded ) )
					return true;
				if( !Coded )
					continue;
				if( !NextBit( Four ) )
					return true;
			}
			if( Four )
			{
				if( End-P<4 )
					return true;
				DrawSquare( X,   Y,   Books.V4[P[0]], 1 );
				DrawSquare( X+2, Y,   Books.V4[P[1]], 1 );
				DrawSquare( X,   Y+2, Books.V4[P[2]], 1 );
				DrawSquare( X+2, Y+2, Books.V4[P[3]], 1 );
				P += 4;
			}
			else
			{
				if( End-P<1 )
					return true;
				DrawSquare( X, Y, Books.V1[P[0]], 2 );
				P += 1;
			}
		}
	}
	return true;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
