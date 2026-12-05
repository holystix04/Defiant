/*=============================================================================
	UnDXT.cpp: DXT1 texture compression (UnDXT.h).

	Compression is stb_dxt's (vendor/stb), block by block; decompression
	follows the BC1 format description.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnDXT.h"

// stb_dxt's other compressors (BC4, BC5) go unused.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4505)
#endif
#define STB_DXT_STATIC
#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

INT appDXT1Size( INT Width, INT Height )
{
	return Max((Width+3)/4,1) * Max((Height+3)/4,1) * 8;
}

void appEncodeDXT1( const DWORD* Src, INT Width, INT Height, BYTE* Dest )
{
	guard(appEncodeDXT1);
	for( INT BlockY=0; BlockY<Height; BlockY+=4 )
	{
		for( INT BlockX=0; BlockX<Width; BlockX+=4 )
		{
			// The block in stb_dxt's byte order (R, G, B, A), with the image's
			// last row and column repeated past its edge.
			BYTE Block[16*4];
			for( INT y=0; y<4; y++ )
			{
				for( INT x=0; x<4; x++ )
				{
					DWORD Pixel = Src[ Min(BlockY+y,Height-1)*Width + Min(BlockX+x,Width-1) ];
					BYTE* Out   = &Block[(y*4+x)*4];
					Out[0] = (BYTE)(Pixel >> 16);
					Out[1] = (BYTE)(Pixel >> 8);
					Out[2] = (BYTE)(Pixel);
					Out[3] = 255;
				}
			}
			stb_compress_dxt_block( Dest, Block, 0, STB_DXT_HIGHQUAL );
			Dest += 8;
		}
	}
	unguard;
}

// A 5:6:5 colour as 0xFFRRGGBB, each channel widened by repeating its top bits.
static DWORD Expand565( _WORD C )
{
	DWORD R = (C >> 11) & 31, G = (C >> 5) & 63, B = C & 31;
	return 0xFF000000 | ((R<<3 | R>>2) << 16) | ((G<<2 | G>>4) << 8) | (B<<3 | B>>2);
}

// Weighted mix of two colours, channel by channel: (A*WA + B*WB) / (WA+WB).
static DWORD Mix( DWORD A, DWORD B, INT WA, INT WB )
{
	DWORD Result = 0xFF000000;
	for( INT Shift=0; Shift<24; Shift+=8 )
	{
		INT CA = (A >> Shift) & 255, CB = (B >> Shift) & 255;
		Result |= (DWORD)((CA*WA + CB*WB) / (WA+WB)) << Shift;
	}
	return Result;
}

void appDecodeDXT1( const BYTE* Src, INT Width, INT Height, DWORD* Dest )
{
	guard(appDecodeDXT1);
	for( INT BlockY=0; BlockY<Height; BlockY+=4 )
	{
		for( INT BlockX=0; BlockX<Width; BlockX+=4 )
		{
			_WORD C0 = Src[0] | (Src[1] << 8);
			_WORD C1 = Src[2] | (Src[3] << 8);
			DWORD Indices = Src[4] | (Src[5] << 8) | (Src[6] << 16) | ((DWORD)Src[7] << 24);
			Src += 8;

			// Four colours when the first endpoint is the larger; else three
			// and transparent black.
			DWORD Colors[4];
			Colors[0] = Expand565( C0 );
			Colors[1] = Expand565( C1 );
			if( C0 > C1 )
			{
				Colors[2] = Mix( Colors[0], Colors[1], 2, 1 );
				Colors[3] = Mix( Colors[0], Colors[1], 1, 2 );
			}
			else
			{
				Colors[2] = Mix( Colors[0], Colors[1], 1, 1 );
				Colors[3] = 0;
			}

			for( INT y=0; y<4; y++ )
				for( INT x=0; x<4; x++, Indices>>=2 )
					if( BlockX+x<Width && BlockY+y<Height )
						Dest[(BlockY+y)*Width + BlockX+x] = Colors[Indices & 3];
		}
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
