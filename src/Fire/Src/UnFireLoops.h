/*=============================================================================
	UnFireLoops.h: the inner loops of the fire and water textures
	(UnFireLoops.cpp).
=============================================================================*/

// The widest fire texture.
enum {FIRE_MAX_WIDTH=256};

// One step of the fire, rising two rows (FireWrap) or one (FireSlow).
// XSize is a multiple of 4, at most FIRE_MAX_WIDTH; Table has 1024 entries.
void FireWrap( BYTE* Bits, const BYTE* Table, INT XSize, INT YSize );
void FireSlow( BYTE* Bits, const BYTE* Table, INT XSize, INT YSize );

// One field of the water: the even field when Parity is even, else the odd.
// Heights holds both fields (XSize*YSize/2 bytes); RenderTable has 1024
// entries and WaveTable 1536.
void Water( BYTE* Bits, BYTE* Heights, const BYTE* RenderTable, const BYTE* WaveTable, INT XSize, INT YSize, DWORD Parity );

// A row of the wet texture, displaced through Source in place.
void WetRow( BYTE* Line, const BYTE* Source, INT XSize, INT UMask );

// A row of the ice texture, with the glass or the source panned by UDisp.
void IceRowGlassPans( BYTE* Line, const BYTE* Source, const BYTE* Glass, INT XSize, INT UMask, INT UDisp );
void IceRowSourcePans( BYTE* Line, const BYTE* Source, const BYTE* Glass, INT XSize, INT UMask, INT UDisp );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
