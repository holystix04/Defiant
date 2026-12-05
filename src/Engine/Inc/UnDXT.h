/*=============================================================================
	UnDXT.h: DXT1 texture compression.

	Replaces the S3TC library the original Engine.dll linked (PLAN.md M15).
	Pixels on both sides are 32-bit words 0xAARRGGBB, as the engine keeps
	RGBA8 textures; compressed data is DXT1 (BC1), 8 bytes per 4x4 block.
=============================================================================*/

// The bytes DXT1 takes for an image of this size.
ENGINE_API INT appDXT1Size( INT Width, INT Height );

// Compress an image to DXT1, without alpha. Dest holds appDXT1Size bytes.
ENGINE_API void appEncodeDXT1( const DWORD* Src, INT Width, INT Height, BYTE* Dest );

// Decompress DXT1 into Width*Height pixels. A block's transparent colour
// comes out as black with zero alpha; every other colour is opaque.
ENGINE_API void appDecodeDXT1( const BYTE* Src, INT Width, INT Height, DWORD* Dest );

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
