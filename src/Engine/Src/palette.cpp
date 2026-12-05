/*=============================================================================
	palette.cpp: Reduces high and true color images to paletted ones.

	A median cut quantizer (Paul Heckbert's algorithm): a histogram of the
	image, reduced to sixteen bits per texel, is split into as many boxes of
	colors as the palette has entries, and each box's average becomes one.
=============================================================================*/

#include "Core.h"
#include <stdlib.h>
#include "Palette.h"

/*-----------------------------------------------------------------------------
	Globals.
-----------------------------------------------------------------------------*/

// Where each component sits in a sixteen bit color.
INT BShift, GShift, RShift, AShift;

// Each component's largest value.
INT BMul, GMul, RMul, AMul;

// A box of colors, its bounds inclusive.
struct FColorBox
{
	INT		AMin, AMax;
	INT		RMin, RMax;
	INT		GMin, GMax;
	INT		BMin, BMax;
	INT		Volume;			// Squared length of its weighted diagonal.
	INT		ColorCount;		// Number of different colors used in it.
};
FColorBox GBoxes[256];

// Number of different colors in the image.
static INT NumColors;

// Whether the palette holds a color.
static DWORD InPalette[65536];

// How often each color occurs; later, the palette entry that stands for it.
static DWORD Histogram[65536];

// Whether the colors have alpha.
static UBOOL bUseAlpha = 0;

// How much each component counts when a box is split.
DWORD AScale = 400;
DWORD RScale = 200;
DWORD GScale = 300;
DWORD BScale = 100;

// Components of sixteen bit colors, as eight bit values.
#define A4444(c) (((c) & 0xf000) >> 8)
#define R4444(c) (((c) & 0x0f00) >> 4)
#define G4444(c) ((c) & 0x00f0)
#define B4444(c) (((c) & 0x000f) << 4)

#define A1555(c) (((c) & 0x8000) ? 0xff : 0)
#define R1555(c) (((c) & 0x7c00) >> 7)
#define G1555(c) (((c) & 0x03e0) >> 2)
#define B1555(c) (((c) & 0x001f) << 3)

#define R565(c) (((c) & 0xf800) >> 8)
#define G565(c) (((c) & 0x07e0) >> 3)
#define B565(c) (((c) & 0x001f) << 3)

/*-----------------------------------------------------------------------------
	Histograms.
-----------------------------------------------------------------------------*/

// The image as 4444 colors, counted.
_WORD* Histogram8888( DWORD* Src, INT USize, INT VSize )
{
	INT i = USize * VSize;
	_WORD* Dest = (_WORD*)appMalloc( i*sizeof(_WORD), TEXT("Histogram8888") );
	while( i )
	{
		i--;
		DWORD Item = Src[i];
		Item = Dest[i] = (_WORD)( ((Item&0xf0000000)>>16) + ((Item&0x00f00000)>>12) + ((Item&0x0000f000)>>8) + ((Item&0x000000f0)>>4) );
		if( !Histogram[Item] )
			NumColors++;
		Histogram[Item]++;
	}
	return Dest;
}

// The image as 565 colors, counted.
_WORD* HistogramX888( DWORD* Src, INT USize, INT VSize )
{
	INT i = USize * VSize;
	_WORD* Dest = (_WORD*)appMalloc( i*sizeof(_WORD), TEXT("HistogramX888") );
	while( i )
	{
		i--;
		DWORD Item = Src[i];
		Item = Dest[i] = (_WORD)( ((Item&0x00f80000)>>8) + ((Item&0x0000fc00)>>5) + ((Item&0x000000f8)>>3) );
		if( !Histogram[Item] )
			NumColors++;
		Histogram[Item]++;
	}
	return Dest;
}

// Three bytes per texel.
_WORD* Histogram888( BYTE* Src, INT USize, INT VSize )
{
	INT Size = USize * VSize * 3;
	_WORD* Dest = (_WORD*)appMalloc( USize*VSize*sizeof(_WORD), TEXT("Histogram888") );
	INT i = 0;
	INT j = 0;
	while( i < Size )
	{
		DWORD R = Src[i++];
		DWORD G = Src[i++];
		DWORD B = Src[i++];
		R = R & 0xf8;
		G = G & 0xfc;
		B = B & 0xf8;
		DWORD Item = (R<<8) | (G<<3) | (B>>3);
		Dest[j] = (_WORD)Item;
		if( !Histogram[Item] )
			NumColors++;
		Histogram[Item]++;
		j++;
	}
	return Dest;
}

// Sixteen bit images are counted as they are.
_WORD* Histogram16Bit( _WORD* Src, INT USize, INT VSize, INT Format )
{
	INT i = USize * VSize;
	switch( Format )
	{
		case RGB_565:
			while( i )
			{
				i--;
				if( !Histogram[Src[i]] )
					NumColors++;
				Histogram[Src[i]]++;
			}
			break;
		case ARGB_1555:
			while( i )
			{
				i--;
				if( !Histogram[Src[i]] )
					NumColors++;
				Histogram[Src[i]]++;
			}
			break;
		case ARGB_4444:
			while( i )
			{
				i--;
				if( !Histogram[Src[i]] )
					NumColors++;
				Histogram[Src[i]]++;
			}
			break;
	}
	return Src;
}

/*-----------------------------------------------------------------------------
	Weights.
-----------------------------------------------------------------------------*/

void SetupWeights( FLOAT A, FLOAT R, FLOAT G, FLOAT B )
{
	AScale = 100 * A;
	RScale = 100 * R;
	GScale = 100 * G;
	BScale = 100 * B;
}

// Weighs the components by how bright each one is in an image.
void OptimizeWeights( _WORD* Picture, INT Format, INT USize, INT VSize )
{
	FLOAT BaseA = 4.f;
	FLOAT BaseR = 2.f;
	FLOAT BaseG = 3.f;
	FLOAT BaseB = 1.f;
	DOUBLE R = 0.f;
	DOUBLE G = 0.f;
	DOUBLE B = 0.f;
	DOUBLE Max;
	INT i = USize * VSize;
	switch( Format )
	{
		case RGB_565:
			while( i-- )
			{
				R += R565(Picture[i]);
				G += G565(Picture[i]);
				B += B565(Picture[i]);
			}
			Max = R;
			if( G > Max )
				Max = G;
			if( B > Max )
				Max = B;
			R = (R * BaseR) / Max;
			G = (G * BaseG) / Max;
			B = (B * BaseB) / Max;
			SetupWeights( 0.f, R, G, B );
			break;
		case ARGB_1555:
			while( i-- )
			{
				R += R1555(Picture[i]);
				G += G1555(Picture[i]);
				B += B1555(Picture[i]);
			}
			Max = R;
			if( G > Max )
				Max = G;
			if( B > Max )
				Max = B;
			R = (R * BaseR) / Max;
			G = (G * BaseG) / Max;
			B = (B * BaseB) / Max;
			SetupWeights( BaseA, R, G, B );
			break;
		case ARGB_4444:
			while( i-- )
			{
				R += R4444(Picture[i]);
				G += G4444(Picture[i]);
				B += B4444(Picture[i]);
			}
			Max = R;
			if( G > Max )
				Max = G;
			if( B > Max )
				Max = B;
			R = (R * BaseR) / Max;
			G = (G * BaseG) / Max;
			B = (B * BaseB) / Max;
			SetupWeights( BaseA, R, G, B );
			break;
	}
}

/*-----------------------------------------------------------------------------
	Boxes.
-----------------------------------------------------------------------------*/

// The box that can be split with the most colors in it, or NULL.
FColorBox* FindMostColors( FColorBox* Boxes, INT NumBoxes )
{
	INT Max = 0;
	FColorBox* Result = NULL;
	FColorBox* Box = Boxes;
	for( INT i=0; i<NumBoxes; i++, Box++ )
	{
		if( Box->ColorCount > Max && Box->Volume > 0 )
		{
			Result = Box;
			Max = Box->ColorCount;
		}
	}
	return Result;
}

// The largest box, or NULL if none can be split.
FColorBox* FindLargest( FColorBox* Boxes, INT NumBoxes )
{
	INT Max = 0;
	FColorBox* Result = NULL;
	FColorBox* Box = Boxes;
	for( INT i=0; i<NumBoxes; i++, Box++ )
	{
		if( Box->Volume > Max )
		{
			Result = Box;
			Max = Box->Volume;
		}
	}
	return Result;
}

// Shrinks a box without alpha to the colors in use, and recounts them.
void ShrinkBox( FColorBox* Box )
{
	INT RMin = Box->RMin;
	INT RMax = Box->RMax;
	INT GMin = Box->GMin;
	INT GMax = Box->GMax;
	INT BMin = Box->BMin;
	INT BMax = Box->BMax;
	INT R, G, B;
	DWORD* H;

	if( RMax > RMin )
	{
		for( R=RMin; R<=RMax; R++ )
			for( G=GMin; G<=GMax; G++ )
			{
				H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
				for( B=BMin; B<=BMax; B++ )
					if( *H++ != 0 )
					{
						Box->RMin = RMin = R;
						goto HaveRMin;
					}
			}
	}
HaveRMin:
	if( RMax > RMin )
	{
		for( R=RMax; R>=RMin; R-- )
			for( G=GMin; G<=GMax; G++ )
			{
				H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
				for( B=BMin; B<=BMax; B++ )
					if( *H++ != 0 )
					{
						Box->RMax = RMax = R;
						goto HaveRMax;
					}
			}
	}
HaveRMax:

	if( GMax > GMin )
	{
		for( G=GMin; G<=GMax; G++ )
			for( R=RMin; R<=RMax; R++ )
			{
				H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
				for( B=BMin; B<=BMax; B++ )
					if( *H++ != 0 )
					{
						Box->GMin = GMin = G;
						goto HaveGMin;
					}
			}
	}
HaveGMin:
	if( GMax > GMin )
	{
		for( G=GMax; G>=GMin; G-- )
			for( R=RMin; R<=RMax; R++ )
			{
				H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
				for( B=BMin; B<=BMax; B++ )
					if( *H++ != 0 )
					{
						Box->GMax = GMax = G;
						goto HaveGMax;
					}
			}
	}
HaveGMax:

	if( BMax > BMin )
	{
		for( B=BMin; B<=BMax; B++ )
			for( R=RMin; R<=RMax; R++ )
			{
				H = &Histogram[(R<<RShift) + (GMin<<GShift) + B];
				for( G=GMin; G<=GMax; G++, H+=BMul+1 )
					if( *H != 0 )
					{
						Box->BMin = BMin = B;
						goto HaveBMin;
					}
			}
	}
HaveBMin:
	if( BMax > BMin )
	{
		for( B=BMax; B>=BMin; B-- )
			for( R=RMin; R<=RMax; R++ )
			{
				H = &Histogram[(R<<RShift) + (GMin<<GShift) + B];
				for( G=GMin; G<=GMax; G++, H+=BMul+1 )
					if( *H != 0 )
					{
						Box->BMax = BMax = B;
						goto HaveBMax;
					}
			}
	}
HaveBMax:

	INT RDist = (RMax-RMin) * RScale;
	INT GDist = (GMax-GMin) * GScale;
	INT BDist = (BMax-BMin) * BScale;
	Box->Volume = RDist*RDist + GDist*GDist + BDist*BDist;

	INT Count = 0;
	for( R=RMin; R<=RMax; R++ )
		for( G=GMin; G<=GMax; G++ )
		{
			H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
			for( B=BMin; B<=BMax; B++, H++ )
				if( *H != 0 )
					Count++;
		}
	if( !Count )
		GLog->Logf( TEXT("Unpopulated box!\n") );
	Box->ColorCount = Count;
}

// The same for a box with alpha.
void ShrinkBoxAlpha( FColorBox* Box )
{
	INT AMin = Box->AMin;
	INT AMax = Box->AMax;
	INT RMin = Box->RMin;
	INT RMax = Box->RMax;
	INT GMin = Box->GMin;
	INT GMax = Box->GMax;
	INT BMin = Box->BMin;
	INT BMax = Box->BMax;
	INT A, R, G, B;
	DWORD* H;

	if( AMax > AMin )
	{
		for( A=AMin; A<=AMax; A++ )
			for( R=RMin; R<=RMax; R++ )
				for( G=GMin; G<=GMax; G++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->AMin = AMin = A;
							goto HaveAMin;
						}
				}
	}
HaveAMin:
	if( AMax > AMin )
	{
		for( A=AMax; A>=AMin; A-- )
			for( R=RMin; R<=RMax; R++ )
				for( G=GMin; G<=GMax; G++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->AMax = AMax = A;
							goto HaveAMax;
						}
				}
	}
HaveAMax:

	if( RMax > RMin )
	{
		for( R=RMin; R<=RMax; R++ )
			for( A=AMin; A<=AMax; A++ )
				for( G=GMin; G<=GMax; G++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->RMin = RMin = R;
							goto HaveRMin;
						}
				}
	}
HaveRMin:
	if( RMax > RMin )
	{
		for( R=RMax; R>=RMin; R-- )
			for( A=AMin; A<=AMax; A++ )
				for( G=GMin; G<=GMax; G++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->RMax = RMax = R;
							goto HaveRMax;
						}
				}
	}
HaveRMax:

	if( GMax > GMin )
	{
		for( G=GMin; G<=GMax; G++ )
			for( A=AMin; A<=AMax; A++ )
				for( R=RMin; R<=RMax; R++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->GMin = GMin = G;
							goto HaveGMin;
						}
				}
	}
HaveGMin:
	if( GMax > GMin )
	{
		for( G=GMax; G>=GMin; G-- )
			for( A=AMin; A<=AMax; A++ )
				for( R=RMin; R<=RMax; R++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( B=BMin; B<=BMax; B++ )
						if( *H++ != 0 )
						{
							Box->GMax = GMax = G;
							goto HaveGMax;
						}
				}
	}
HaveGMax:

	if( BMax > BMin )
	{
		for( B=BMin; B<=BMax; B++ )
			for( A=AMin; A<=AMax; A++ )
				for( R=RMin; R<=RMax; R++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (GMin<<GShift) + B];
					for( G=GMin; G<=GMax; G++, H+=BMul+1 )
						if( *H != 0 )
						{
							Box->BMin = BMin = B;
							goto HaveBMin;
						}
				}
	}
HaveBMin:
	if( BMax > BMin )
	{
		for( B=BMax; B>=BMin; B-- )
			for( A=AMin; A<=AMax; A++ )
				for( R=RMin; R<=RMax; R++ )
				{
					H = &Histogram[(A<<AShift) + (R<<RShift) + (GMin<<GShift) + B];
					for( G=GMin; G<=GMax; G++, H+=BMul+1 )
						if( *H != 0 )
						{
							Box->BMax = BMax = B;
							goto HaveBMax;
						}
				}
	}
HaveBMax:

	INT ADist = (AMax-AMin) * AScale;
	INT RDist = (RMax-RMin) * RScale;
	INT GDist = (GMax-GMin) * GScale;
	INT BDist = (BMax-BMin) * BScale;
	Box->Volume = ADist*ADist + RDist*RDist + GDist*GDist + BDist*BDist;

	INT Count = 0;
	for( A=AMin; A<=AMax; A++ )
		for( R=RMin; R<=RMax; R++ )
			for( G=GMin; G<=GMax; G++ )
			{
				H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
				for( B=BMin; B<=BMax; B++, H++ )
					if( *H != 0 )
						Count++;
			}
	if( !Count )
		GLog->Logf( TEXT("Unpopulated box!\n") );
	Box->ColorCount = Count;
}

/*-----------------------------------------------------------------------------
	Palette and texels.
-----------------------------------------------------------------------------*/

// Each box's average color becomes an entry. Entry 0 is left alone if it is
// the color key.
void BuildPalette( _WORD* Palette, INT NumEntries, INT NumBoxes, INT HasKey )
{
	INT Base;
	if( HasKey )
	{
		Base = 1;
		NumBoxes--;
	}
	else Base = 0;
	for( INT i=0; i<NumBoxes; i++ )
	{
		FColorBox* Box = &GBoxes[i];
		DWORD Total = 0, RTotal = 0, GTotal = 0, BTotal = 0;
		INT RMin = Box->RMin, RMax = Box->RMax;
		INT GMin = Box->GMin, GMax = Box->GMax;
		INT BMin = Box->BMin, BMax = Box->BMax;
		for( INT R=RMin; R<=RMax; R++ )
			for( INT G=GMin; G<=GMax; G++ )
			{
				DWORD* H = &Histogram[(R<<RShift) + (G<<GShift) + BMin];
				DWORD* P = &InPalette[(R<<RShift) + (G<<GShift) + BMin];
				for( INT B=BMin; B<=BMax; B++ )
				{
					DWORD Count = *H;
					if( Count )
					{
						Total += Count;
						RTotal += Count * R;
						GTotal += Count * G;
						BTotal += Count * B;
					}
					*H++ = i + Base;
					*P++ = 1;
				}
			}
		if( Total )
			Palette[i+Base] = (_WORD)( ((RTotal/Total)<<RShift) | ((GTotal/Total)<<GShift) | ((BTotal/Total)<<BShift) );
		else
			Palette[i+Base] = 0;
	}
}

void BuildPaletteAlpha( _WORD* Palette, INT NumEntries, INT NumBoxes )
{
	for( INT i=0; i<NumBoxes; i++ )
	{
		FColorBox* Box = &GBoxes[i];
		DWORD Total = 0, ATotal = 0, RTotal = 0, GTotal = 0, BTotal = 0;
		INT AMin = Box->AMin, AMax = Box->AMax;
		INT RMin = Box->RMin, RMax = Box->RMax;
		INT GMin = Box->GMin, GMax = Box->GMax;
		INT BMin = Box->BMin, BMax = Box->BMax;
		for( INT A=AMin; A<=AMax; A++ )
			for( INT R=RMin; R<=RMax; R++ )
				for( INT G=GMin; G<=GMax; G++ )
				{
					DWORD* H = &Histogram[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					DWORD* P = &InPalette[(A<<AShift) + (R<<RShift) + (G<<GShift) + BMin];
					for( INT B=BMin; B<=BMax; B++ )
					{
						DWORD Count = *H;
						if( Count )
						{
							Total += Count;
							ATotal += Count * A;
							RTotal += Count * R;
							GTotal += Count * G;
							BTotal += Count * B;
						}
						*H++ = i;
						*P++ = 1;
					}
				}
		if( Total )
			Palette[i] = (_WORD)( ((ATotal/Total)<<AShift) | ((RTotal/Total)<<RShift) | ((GTotal/Total)<<GShift) | ((BTotal/Total)<<BShift) );
		else
			Palette[i] = 0;
	}
}

// Replaces colors by palette entries; texels of the key color get entry 0.
INT MapTexels( void* Src, _WORD* Colors, BYTE* Dest, INT Format, INT USize, INT VSize, INT HasKey, DWORD Key )
{
	INT i = USize * VSize;
	while( i )
	{
		i--;
		Dest[i] = (BYTE)Histogram[Colors[i]];
	}
	if( HasKey )
	{
		INT j, k;
		DWORD R, G, B;
		switch( Format )
		{
			case XRGB_8888:
				i = USize * VSize;
				while( i )
				{
					i--;
					if( ((DWORD*)Src)[i] == Key )
						Dest[i] = 0;
				}
				break;
			case RGB_888:
				i = USize * VSize * 3;
				j = 0;
				k = 0;
				while( j < i )
				{
					R = ((BYTE*)Src)[j++];
					G = ((BYTE*)Src)[j++];
					B = ((BYTE*)Src)[j++];
					if( ((R<<16) | (G<<8) | B) == Key )
						Dest[k] = 0;
					k++;
				}
				break;
			case RGB_565:
				i = USize * VSize;
				while( i )
				{
					i--;
					if( ((_WORD*)Src)[i] == Key )
						Dest[i] = 0;
				}
				break;
			default:
				return 0;
		}
	}
	return 1;
}

// Finds the entry closest to a color the palette lacks, and lets it stand
// for the color from now on.
INT FindNearest( _WORD Color, _WORD* Palette, INT Format, INT HasKey, INT NumEntries )
{
	INT Best = 0;
	INT MinDist = 500000;
	INT A, R, G, B, i, Dist;
	if( Format == ARGB_4444 )
	{
		A = A4444(Color);
		R = R4444(Color);
		G = G4444(Color);
		B = B4444(Color);
		for( i=0; i<NumEntries; i++ )
		{
			Dist = 2*abs(A - A4444(Palette[i])) + abs(R - R4444(Palette[i])) + abs(G - G4444(Palette[i])) + abs(B - B4444(Palette[i]));
			if( Dist < MinDist )
			{
				if( Dist == 0 )
				{
					Best = i;
					break;
				}
				MinDist = Dist;
				Best = i;
			}
		}
	}
	else if( Format == ARGB_1555 )
	{
		A = A1555(Color);
		R = R1555(Color);
		G = G1555(Color);
		B = B1555(Color);
		for( i=0; i<NumEntries; i++ )
		{
			if( abs(A - A1555(Palette[i])) == 0 )
			{
				Dist = abs(R - R1555(Palette[i])) + abs(G - G1555(Palette[i])) + abs(B - B1555(Palette[i]));
				if( Dist < MinDist )
				{
					if( Dist == 0 )
					{
						Best = i;
						break;
					}
					MinDist = Dist;
					Best = i;
				}
			}
		}
	}
	else
	{
		R = R565(Color);
		G = G565(Color);
		B = B565(Color);
		for( i=(HasKey != 0); i<NumEntries; i++ )
		{
			Dist = abs(R - R565(Palette[i])) + abs(G - G565(Palette[i])) + abs(B - B565(Palette[i]));
			if( Dist < MinDist )
			{
				if( Dist == 0 )
				{
					Best = i;
					break;
				}
				MinDist = Dist;
				Best = i;
			}
		}
	}
	InPalette[Color] = 1;
	Histogram[Color] = Best;
	return 1;
}

/*-----------------------------------------------------------------------------
	Mipmaps.
-----------------------------------------------------------------------------*/

// Halves a paletted image into the memory behind it, and so on down to the
// smallest. Averages the palette lacks are added while it has room. Returns
// the number of entries in use.
INT BuildMipmaps( unsigned char* srcdata, unsigned char* dstdata, unsigned short* palette, int pal_format, int width, int height, int has_colourkey, int nboxes, int maxboxes )
{
	unsigned short    texel_colour;
	unsigned char     *in,*out;
	unsigned short    c1,c2,c3,c4;
	DWORD     a,r,g,b;
	int   x,y;

	in = srcdata;
	out = dstdata;

	if(width < 2)
		return(nboxes);
	if(height < 2)
		return(nboxes);

	if(pal_format == ARGB_4444)
	{
		for(y=0;y<height;y+=2)
		{
			in  = &(srcdata[y*width]);
			out = &(dstdata[(y>>1)*(width>>1)]);

			for(x=0;x<width;x+=2)
			{
				c1 = palette[in[x]];
				c2 = palette[in[x+1]];
				c3 = palette[in[x+width]];
				c4 = palette[in[x+width+1]];

				a = A4444(c1) + A4444(c2) + A4444(c3) + A4444(c4);
				r = R4444(c1) + R4444(c2) + R4444(c3) + R4444(c4);
				g = G4444(c1) + G4444(c2) + G4444(c3) + G4444(c4);
				b = B4444(c1) + B4444(c2) + B4444(c3) + B4444(c4);

				a = a >> 2;
				r = r >> 2;
				g = g >> 2;
				b = b >> 2;

				texel_colour = (unsigned short)(((a & 0xf0) << 8) | ((r & 0xf0) << 4) | (g & 0xf0) | ((b & 0xf0) >> 4));

				if(!InPalette[texel_colour])
				{
					if(nboxes < maxboxes)
					{
						palette[nboxes] = texel_colour;
						InPalette[texel_colour] = 1;
						Histogram[texel_colour] = nboxes;
						nboxes++;
					}
					else
					{
						FindNearest(texel_colour,palette,pal_format,has_colourkey,nboxes);
						out[x>>1] = (unsigned char)Histogram[texel_colour];
					}
				}
				else
					out[x>>1] = (unsigned char)Histogram[texel_colour];
			}
		}
	}
	else if(pal_format == ARGB_1555)
	{
		for(y=0;y<height;y+=2)
		{
			in  = &(srcdata[y*width]);
			out = &(dstdata[(y>>1)*(width>>1)]);

			for(x=0;x<width;x+=2)
			{
				c1 = palette[in[x]];
				c2 = palette[in[x+1]];
				c3 = palette[in[x+width]];
				c4 = palette[in[x+width+1]];

				a = A1555(c1) + A1555(c2) + A1555(c3) + A1555(c4);
				r = R1555(c1) + R1555(c2) + R1555(c3) + R1555(c4);
				g = G1555(c1) + G1555(c2) + G1555(c3) + G1555(c4);
				b = B1555(c1) + B1555(c2) + B1555(c3) + B1555(c4);

				a = a >> 2;
				r = r >> 2;
				g = g >> 2;
				b = b >> 2;

				if(a > 0x80)
					texel_colour = (unsigned short)(0x8000 | ((r & 0xf8) << 7) | ((g & 0xf8) << 2) | ((b & 0xf8) >> 3));
				else
					texel_colour = (unsigned short)(((r & 0xf8) << 7) | ((g & 0xf8) << 2) | ((b & 0xf8) >> 3));

				if(!InPalette[texel_colour])
				{
					if(nboxes < maxboxes)
					{
						palette[nboxes] = texel_colour;
						InPalette[texel_colour] = 1;
						Histogram[texel_colour] = nboxes;
						nboxes++;
					}
					else
					{
						FindNearest(texel_colour,palette,pal_format,has_colourkey,nboxes);
						out[x>>1] = (unsigned char)Histogram[texel_colour];
					}
				}
				else
					out[x>>1] = (unsigned char)Histogram[texel_colour];
			}
		}
	}
	else      {
		for(y=0;y<height;y+=2)
		{
			in  = &(srcdata[y*width]);
			out = &(dstdata[(y>>1) * (width>>1)]);

			for(x=0;x<width;x+=2)
			{
				if(has_colourkey)
				{
					int   cktest = 0;
					cktest += in[x] ? 0 : 1;
					c1 = palette[in[x]];
					cktest += in[x+1] ? 0 : 1;
					c2 = palette[in[x+1]];
					cktest += in[x+width] ? 0 : 1;
					c3 = palette[in[x+width]];
					cktest += in[x+width+1] ? 0 : 1;
					c4 = palette[in[x+width+1]];

					if(cktest > 2)
					{
						out[x>>1] = 0;
						continue;
					}
				}
				else
				{
					c1 = palette[in[x]];
					c2 = palette[in[x+1]];
					c3 = palette[in[x+width]];
					c4 = palette[in[x+width+1]];
				}

				r = R565(c1) + R565(c2) + R565(c3) + R565(c4);
				g = G565(c1) + G565(c2) + G565(c3) + G565(c4);
				b = B565(c1) + B565(c2) + B565(c3) + B565(c4);

				r = r >> 2;
				g = g >> 2;
				b = b >> 2;

				texel_colour = (unsigned short)(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | ((b & 0xf8) >> 3));

				if(!InPalette[texel_colour])
				{
					if(nboxes < maxboxes)
					{
						palette[nboxes] = texel_colour;
						InPalette[texel_colour] = 1;
						Histogram[texel_colour] = nboxes;
						nboxes++;
					}
					else
					{
						FindNearest(texel_colour,palette,pal_format,has_colourkey,nboxes);
						out[x>>1] = (unsigned char)Histogram[texel_colour];
					}
				}
				else
					out[x>>1] = (unsigned char)Histogram[texel_colour];
			}
		}
	}


	nboxes = BuildMipmaps(srcdata + (width*height),
									dstdata + ((width>>1)*(height>>1)),
									palette,
									pal_format,
									width>>1,
									height>>1,
									has_colourkey,
									nboxes,
									maxboxes);

	return(nboxes);
}

// Turns an image with one palette into the same with another.
void Repalette( char* Picture, INT USize, INT VSize, _WORD* OldPalette, INT NumOld, _WORD* NewPalette, INT NumNew, INT Format )
{
	char Map[256];
	INT A, R, G, B, i, j, Best, Dist, MinDist;
	switch( Format )
	{
		case RGB_565:
			for( i=0; i<NumOld; i++ )
			{
				MinDist = 100000;
				Best = 0;
				R = R565(OldPalette[i]);
				G = G565(OldPalette[i]);
				B = B565(OldPalette[i]);
				for( j=0; j<NumNew; j++ )
				{
					Dist = abs(R - R565(NewPalette[j])) + abs(G - G565(NewPalette[j])) + abs(B - B565(NewPalette[j]));
					if( Dist == 0 )
					{
						Best = j;
						break;
					}
					if( Dist < MinDist )
					{
						Best = j;
						MinDist = Dist;
					}
				}
				Map[i] = (char)Best;
			}
			break;
		case ARGB_1555:
			for( i=0; i<NumOld; i++ )
			{
				MinDist = 100000;
				Best = 0;
				A = A1555(OldPalette[i]);
				R = R1555(OldPalette[i]);
				G = G1555(OldPalette[i]);
				B = B1555(OldPalette[i]);
				for( j=0; j<NumNew; j++ )
				{
					if( A == A1555(NewPalette[j]) )
					{
						Dist = abs(R - R1555(NewPalette[j])) + abs(G - G1555(NewPalette[j])) + abs(B - B1555(NewPalette[j]));
						if( Dist == 0 )
						{
							Best = j;
							break;
						}
						if( Dist < MinDist )
						{
							MinDist = Dist;
							Best = j;
						}
					}
				}
				Map[i] = (char)Best;
			}
			break;
		case ARGB_4444:
			for( i=0; i<NumOld; i++ )
			{
				MinDist = 100000;
				Best = 0;
				A = A4444(OldPalette[i]);
				R = R4444(OldPalette[i]);
				G = G4444(OldPalette[i]);
				B = B4444(OldPalette[i]);
				for( j=0; j<NumNew; j++ )
				{
					Dist = 2*abs(A - A4444(NewPalette[j])) + abs(R - R4444(NewPalette[j])) + abs(G - G4444(NewPalette[j])) + abs(B - B4444(NewPalette[j]));
					if( Dist == 0 )
					{
						Best = j;
						break;
					}
					if( Dist < MinDist )
					{
						MinDist = Dist;
						Best = j;
					}
				}
				Map[i] = (char)Best;
			}
			break;
	}
	i = USize * VSize;
	while( i-- )
		Picture[i] = Map[(BYTE)Picture[i]];
}

/*-----------------------------------------------------------------------------
	Entry point.
-----------------------------------------------------------------------------*/

// Reduces an image to at most nentries colors. dstdata gets its texels (and
// its mipmaps, if wanted), paldata the palette in a sixteen bit format: 4444
// for images with alpha, the image's own for sixteen bit ones, else 565.
// Returns the number of entries in use, or 0.
int HeckbertQuantize( void* srcdata, unsigned char* dstdata, unsigned short* paldata, int srcformat, int nentries, int width, int height, int has_colourkey, DWORD keyval, int generate_mipmaps )
{
	int   hist_format;
	int   nboxes = 1;
	int   la,lr,lg,lb;
	int   split, max;
	FColorBox   *b;
	unsigned short *quantise_data;

	bUseAlpha = false;

	appMemset(GBoxes,0,256*sizeof(FColorBox));

	appMemset(Histogram, 0, 65536 * sizeof(DWORD));
	NumColors = 0;

	if(generate_mipmaps)
		appMemset(InPalette, 0, 65536 * sizeof(DWORD));

	switch(srcformat)
	{
		case  ARGB_8888:
			quantise_data = Histogram8888((DWORD*) srcdata,width,height);
			bUseAlpha = true;
			hist_format = ARGB_4444;
			AMul = RMul = GMul = BMul = 15;
			AShift = 12;
			RShift = 8;
			GShift = 4;
			BShift = 0;
			break;
		case  XRGB_8888:
			quantise_data = HistogramX888((DWORD*) srcdata,width,height);
			hist_format = RGB_565;
			AMul = 0;
			RMul = 31;
			GMul = 63;
			BMul = 31;
			AShift = 0;
			RShift = 11;
			GShift = 5;
			BShift = 0;
			break;
		case  RGB_888:
			quantise_data = Histogram888((unsigned char*) srcdata,width,height);
			hist_format = RGB_565;
			AMul = 0;
			RMul = 31;
			GMul = 63;
			BMul = 31;
			AShift = 0;
			RShift = 11;
			GShift = 5;
			BShift = 0;
			break;
		case  ARGB_1555:
			bUseAlpha = true;
			quantise_data = Histogram16Bit((unsigned short*) srcdata,width,height,srcformat);
			hist_format = ARGB_1555;
			AMul = 1;
			RMul = 31;
			GMul = 31;
			BMul = 31;
			AShift = 15;
			RShift = 10;
			GShift = 5;
			BShift = 0;
			break;
		case  ARGB_4444:
			bUseAlpha = true;
			quantise_data = Histogram16Bit((unsigned short*) srcdata,width,height,srcformat);
			hist_format = ARGB_4444;
			AMul = RMul = GMul = BMul = 15;
			AShift = 12;
			RShift = 8;
			GShift = 4;
			BShift = 0;
			break;
		case  RGB_565:
			quantise_data = Histogram16Bit((unsigned short*) srcdata,width,height,srcformat);
			hist_format = RGB_565;
			AMul = 0;
			RMul = 31;
			GMul = 63;
			BMul = 31;
			AShift = 0;
			RShift = 11;
			GShift = 5;
			BShift = 0;
			break;
		default:
			return 0;
	}

	GBoxes[0].AMin = 0;
	GBoxes[0].AMax = AMul;
	GBoxes[0].RMin = 0;
	GBoxes[0].RMax = RMul;
	GBoxes[0].GMin = 0;
	GBoxes[0].GMax = GMul;
	GBoxes[0].BMin = 0;
	GBoxes[0].BMax = BMul;
	GBoxes[0].ColorCount = NumColors;

	if(bUseAlpha)
	{
		has_colourkey = false;
		GBoxes[0].Volume = (AMul * AScale) * (RMul * RScale) * (GMul * GScale) * (BMul * BScale);
	}
	else
		GBoxes[0].Volume = (RMul * RScale) * (GMul * GScale) * (BMul * BScale);

	if(has_colourkey)
	{
		if(nentries > 1)
			nentries -= 1;
		else
			return(0);
	}

	if(bUseAlpha)
		ShrinkBoxAlpha(GBoxes);
	else
		ShrinkBox(GBoxes);

	while(nboxes < nentries)
	{
		if(nboxes < (nentries/2))
			b = FindMostColors(GBoxes,nboxes);
		else
			b = FindLargest(GBoxes,nboxes);

		if(!b)
			break;

		GBoxes[nboxes] = *b;

		lr = (b->RMax - b->RMin) * RScale;
		lg = (b->GMax - b->GMin) * GScale;
		lb = (b->BMax - b->BMin) * BScale;

		if(bUseAlpha)
		{
			la = (b->AMax - b->AMin) * AScale;
			split = 0;
			max = la;
			if(lg > max)
			{
				max = lg;
				split = 2;
			}
		}
		else
		{
			split = 2;
			max = lg;
		}
		if(lr > max)
		{
			max = lr;
			split = 1;
		}
		if(lb > max)
		{
			max = lb;
			split = 3;
		}

		switch(split)
		{
			case  0:
				split = (b->AMax + b->AMin) >> 1;
				b->AMax = split;
				GBoxes[nboxes].AMin = split + 1;
				break;
			case  1:
				split = (b->RMax + b->RMin) >> 1;
				b->RMax = split;
				GBoxes[nboxes].RMin = split + 1;
				break;
			case  2:
				split = (b->GMax + b->GMin) >> 1;
				b->GMax = split;
				GBoxes[nboxes].GMin = split + 1;
				break;
			case  3:
				split = (b->BMax + b->BMin) >> 1;
				b->BMax = split;
				GBoxes[nboxes].BMin = split + 1;
				break;
		}

		if(bUseAlpha)
		{
			ShrinkBoxAlpha(b);
			ShrinkBoxAlpha(&GBoxes[nboxes]);
		}
		else
		{
			ShrinkBox(b);
			ShrinkBox(&GBoxes[nboxes]);
		}
		nboxes++;
	}

	if(has_colourkey)
		nboxes++;

	if(bUseAlpha)
		BuildPaletteAlpha(paldata,nentries,nboxes);
	else
		BuildPalette(paldata,nentries,nboxes,has_colourkey);

	MapTexels( srcdata, quantise_data, dstdata, srcformat, width, height, has_colourkey, keyval );

	if(generate_mipmaps)
		nboxes = BuildMipmaps( dstdata, dstdata+(width*height), paldata, hist_format, width, height, has_colourkey, nboxes, nentries );

	appFree(quantise_data);

	return(nboxes);
}
