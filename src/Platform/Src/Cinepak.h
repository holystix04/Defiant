/*=============================================================================
	Cinepak.h: a decoder for Cinepak video, the codec of the intro movie
	(PLAN.md M33).

	Our own, written from the public description of the format (Tim
	Ferguson's notes, and the MultimediaWiki page that adds to them). It
	needs nothing from the engine, so that it can be built and checked on
	its own.

	A frame is cut into horizontal strips. A strip has two codebooks of up
	to 256 entries; an entry is four luma values and, in colour, one U and
	one V. The picture is drawn in blocks of 4x4 pixels: a V1 block is one
	entry of the V1 codebook, each luma value covering 2x2 pixels; a V4
	block is four entries of the V4 codebook, one for each 2x2 quarter. The
	codebooks and the picture carry over from frame to frame, and a later
	frame may change only parts of them.
=============================================================================*/

#ifndef _INC_CINEPAK
#define _INC_CINEPAK

#include <stddef.h>
#include <stdint.h>
#include <vector>

class FCinepakDecoder
{
public:
	// A decoder for frames of the given size, which start black.
	FCinepakDecoder( int InWidth, int InHeight );

	// Draws one frame's data over the picture. Returns false if the data
	// is not a Cinepak frame, or ends early; what could be read is drawn.
	bool DecodeFrame( const uint8_t* Data, size_t Size );

	// The picture: Width*Height pixels, a row after another, each 0xXXRRGGBB
	// (SDL's XRGB8888).
	const uint32_t* GetPixels() const { return Pixels.data(); }
	int GetWidth() const { return Width; }
	int GetHeight() const { return Height; }

private:
	enum { MAX_STRIPS = 32 };

	// A codebook entry, as the four pixels of its 2x2 square: top left, top
	// right, bottom left, bottom right.
	struct FEntry { uint32_t Pixel[4]; };
	struct FCodebooks { FEntry V1[256], V4[256]; };

	bool DecodeStrip( const uint8_t* Data, size_t Size, int Strip, int Top, int Bottom, int Left, int Right );
	void LoadCodebook( FEntry* Codebook, const uint8_t* Data, size_t Size, bool Colour, bool Partial );
	bool DrawBlocks( const FCodebooks& Books, const uint8_t* Data, size_t Size, unsigned Kind, int Top, int Bottom, int Left, int Right );
	void DrawSquare( int X, int Y, const FEntry& Entry, int Scale );

	int Width, Height;
	std::vector<uint32_t> Pixels;
	std::vector<FCodebooks> Strips;
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
