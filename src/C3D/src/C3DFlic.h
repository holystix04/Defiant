/*=============================================================================
	C3DFlic.h: FLIC animations.
=============================================================================*/

#ifndef _INC_C3DFLIC
#define _INC_C3DFLIC

class FArchive;
class C3DSTRING;

/*-----------------------------------------------------------------------------
	C3DFLIC.
-----------------------------------------------------------------------------*/

// Where the decoded pixels or palette go.
enum
{
	C3DFLIC_Own		= 1,	// A buffer the animation allocates (the palette as RGB).
	C3DFLIC_Caller	= 2,	// The caller's (the palette as RGBA).
};

// Load's results.
enum
{
	C3DFLIC_OK		= 1,
	C3DFLIC_Failed	= 2,
};

// sizeof 44. An Autodesk FLI or FLC file in memory, decoded one frame at a
// time. Engine's UC3DFLIC derives from it.
class C3DFLIC
{
public:
	_WORD Frames;
	_WORD Width;
	_WORD Height;
	_WORD Speed;			// Ticks of 1/70 second per frame.
	_WORD Frame;			// The frame decoded last, counted from 1.
	int DataSize;			// The file from its first frame on.
	char* Data;
	char* Cur;				// What's decoded next.
	int PixelMode;
	int Pitch;
	char* Pixels;
	int PaletteMode;
	char* Palette;

	C3DFLIC()
	{
		Frames = 0;
		Width = 0;
		Height = 0;
		Speed = 1;
		Frame = 0;
		DataSize = 0;
		Data = NULL;
		Cur = NULL;
		PixelMode = C3DFLIC_Own;
		Pitch = 0;
		Pixels = NULL;
		PaletteMode = C3DFLIC_Own;
		Palette = NULL;
	}
	~C3DFLIC()
	{
		if( Data )
			delete Data;
		if( Pixels && PixelMode == C3DFLIC_Own )
			delete Pixels;
		if( Palette && PaletteMode == C3DFLIC_Own )
			delete Palette;
	}

	int Load( C3DSTRING& FileName );
	void SetOutput( int InPixelMode, char* InPixels, int InPitch, int InPaletteMode, char* InPalette );
	void NextFrame();

	// One chunk of a frame each, from Cur.
	void DecodePalette();
	void DecodeRuns( char* Dest, int DestPitch, int NumLines );
	void DecodeByteDelta( char* Dest, int DestPitch, char* End );
	void DecodeWordDelta( char* Dest, int DestPitch );
	void DecodeCopy();
};

FArchive& operator<<( FArchive& Ar, C3DFLIC* F );

#endif
