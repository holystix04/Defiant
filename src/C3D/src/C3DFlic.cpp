/*=============================================================================
	C3DFlic.cpp: FLIC animations.
=============================================================================*/

#include "C3DPrivate.h"
#include <typeinfo>
#include "C3DString.h"
#include "C3DFile.h"
#include "C3DFlic.h"

// File and frame types.
#define FLIC_FLI		0xAF11
#define FLIC_FLC		0xAF12
#define FLIC_FRAME		0xF1FA

// Chunk types.
enum
{
	FLIC_COLOR256	= 4,
	FLIC_WORDDELTA	= 7,
	FLIC_BYTEDELTA	= 12,
	FLIC_RUNS		= 15,
	FLIC_COPY		= 16,
};

// The file's header, 128 bytes.
struct FLICHEADER
{
	DWORD Size;
	_WORD Type;
	_WORD Frames;
	_WORD Width;
	_WORD Height;
	_WORD Depth;
	_WORD Flags;
	DWORD Speed;		// FLI: ticks of 1/70 second (only a word); FLC: milliseconds.
	BYTE Unused14[60];
	DWORD FirstFrame;	// FLC only: the first frame's offset.
	BYTE Unused54[44];
};

#pragma pack(push,1)

struct FLICFRAME
{
	DWORD Size;
	_WORD Type;
	_WORD NumChunks;
	BYTE Unused08[8];
};

struct FLICCHUNK
{
	DWORD Size;
	_WORD Type;
};

#pragma pack(pop)

inline void* C3DAlloc( int Size )
{
	return appMalloc( Size, "C3DAlloc" );
}

/*-----------------------------------------------------------------------------
	C3DFLIC.
-----------------------------------------------------------------------------*/

int C3DFLIC::Load( C3DSTRING& FileName )
{
	C3DFILE File;
	if( File.Open( *FileName, C3DFILE_Read, 1 ) )
		return C3DFLIC_Failed;
	FLICHEADER Header;
	File.Read( &Header, sizeof(Header) );
	switch( Header.Type )
	{
		case FLIC_FLI:
			break;
		case FLIC_FLC:
			File.Seek( Header.FirstFrame, SEEK_SET );
			break;
		default:
			File.Close();
			return C3DFLIC_Failed;
	}
	DataSize = File.Size() - File.Tell();
	if( Data )
		appFree( Data );
	Data = (char*)C3DAlloc( DataSize );
	if( !Data )
	{
		File.Close();
		return C3DFLIC_Failed;
	}
	Frames = Header.Frames;
	Width = Header.Width;
	Height = Header.Height;
	if( Header.Type == FLIC_FLI )
		Speed = *(_WORD*)&Header.Speed;
	else
	{
		Speed = Header.Speed * 7 / 100;
		if( Speed < 1 )
			Speed = 1;
	}
	Cur = Data;
	Frame = 0;
	File.Read( Data, DataSize );
	File.Close();
	return C3DFLIC_OK;
}

// Where decoded frames go from now on; starts over at the first frame.
void C3DFLIC::SetOutput( int InPixelMode, char* InPixels, int InPitch, int InPaletteMode, char* InPalette )
{
	Frame = 0;
	Cur = Data;
	PixelMode = InPixelMode;
	PaletteMode = InPaletteMode;
	if( InPixelMode == C3DFLIC_Own )
	{
		if( Pixels )
			appFree( Pixels );
		Pixels = (char*)C3DAlloc( Height * Width );
		Pitch = Width;
	}
	else if( InPixelMode == C3DFLIC_Caller )
	{
		Pixels = InPixels;
		Pitch = InPitch;
	}
	if( InPaletteMode == C3DFLIC_Own )
	{
		if( Palette )
			appFree( Palette );
		Palette = (char*)C3DAlloc( 768 );
	}
	else if( InPaletteMode == C3DFLIC_Caller )
		Palette = InPalette;
}

// Runs of palette entries.
void C3DFLIC::DecodePalette()
{
	char* Dest = Palette;
	DWORD NumPackets = *Cur;
	DWORD Index = 0;
	Cur += 2;
	for( DWORD i=0; i<NumPackets; i++ )
	{
		Index += *Cur++;
		DWORD Count = *Cur++;
		if( !Count )
			Count = 256;
		for( DWORD j=Index; j<Index+Count; j++ )
		{
			if( PaletteMode == C3DFLIC_Own )
			{
				Dest[j*3] = *Cur++;
				Dest[j*3+1] = *Cur++;
				Dest[j*3+2] = *Cur++;
			}
			else if( PaletteMode == C3DFLIC_Caller )
			{
				Dest[j*4] = *Cur++;
				Dest[j*4+1] = *Cur++;
				Dest[j*4+2] = *Cur++;
				Dest[j*4+3] = (char)255;
			}
		}
	}
}

// A whole frame of run-length encoded lines.
void C3DFLIC::DecodeRuns( char* Dest, int DestPitch, int NumLines )
{
	for( short y=0; y<NumLines; y++ )
	{
		char* Line = Dest;
		char NumPackets = *Cur++;
		for( short i=0; i<NumPackets; i++ )
		{
			char Count = *Cur++;
			if( Count < 0 )
			{
				for( short j=0; j<-Count; j++ )
					*Dest++ = *Cur++;
			}
			else
			{
				char Pixel = *Cur++;
				for( short j=0; j<Count; j++ )
					*Dest++ = Pixel;
			}
		}
		Dest = Line + DestPitch;
	}
}

// The changed stretches of lines, in bytes (FLI).
void C3DFLIC::DecodeByteDelta( char* Dest, int DestPitch, char* End )
{
	do
	{
		short Skip = *(short*)Cur;
		Cur += 2;
		Dest += Skip * DestPitch;
		short NumLines = *(short*)Cur;
		Cur += 2;
		for( short y=0; y<NumLines; y++ )
		{
			char* Line = Dest;
			BYTE NumPackets = *Cur++;
			for( short i=0; i<NumPackets; i++ )
			{
				Dest += *Cur++;
				char Count = *Cur++;
				if( Count > 0 )
				{
					for( short j=0; j<Count; j++ )
						*Dest++ = *Cur++;
				}
				if( Count < 0 )
				{
					char Pixel = *Cur++;
					for( short j=0; j<-Count; j++ )
						*Dest++ = Pixel;
				}
				if( Cur >= End )
					return;
			}
			Dest = Line + DestPitch;
		}
	}
	while( Cur < End );
}

// The changed stretches of lines, in words (FLC).
void C3DFLIC::DecodeWordDelta( char* Dest, int DestPitch )
{
	short NumLines = *(short*)Cur;
	Cur += 2;
	for( short y=0; y<NumLines; y++ )
	{
		short Word = *(short*)Cur;
		Cur += 2;
		while( (Word & 0xC000) == 0xC000 )
		{
			Dest -= Word * (short)DestPitch;
			Word = *(short*)Cur;
			Cur += 2;
		}
		char* Line = Dest;
		short NumPackets = Word;
		if( Word < 0 )
		{
			NumPackets = *(short*)Cur;
			Cur += 2;
		}
		for( short i=0; i<NumPackets; i++ )
		{
			Dest += (BYTE)*Cur++;
			char Count = *Cur++;
			if( Count > 0 )
			{
				for( short j=0; j<Count; j++ )
				{
					*(short*)Dest = *(short*)Cur;
					Dest += 2;
					Cur += 2;
				}
			}
			if( Count < 0 )
			{
				short Pixels = *(short*)Cur;
				Cur += 2;
				for( short j=0; j<-Count; j++ )
				{
					*(short*)Dest = Pixels;
					Dest += 2;
				}
			}
		}
		// A set top bit alone gives the line's last byte.
		if( Word < 0 )
			*Dest = (char)Word;
		Dest = Line + (short)DestPitch;
	}
}

// Decodes the next frame; starts over after the last.
void C3DFLIC::NextFrame()
{
	FLICFRAME* Header = (FLICFRAME*)Cur;
	char* Next = Cur + Header->Size;
	Cur += sizeof(FLICFRAME);
	Frame++;
	if( Header->Type == FLIC_FRAME )
	{
		for( short i=0; i<Header->NumChunks; i++ )
		{
			FLICCHUNK* Chunk = (FLICCHUNK*)Cur;
			char* NextChunk = Cur + Chunk->Size;
			Cur += sizeof(FLICCHUNK);
			switch( Chunk->Type )
			{
				case FLIC_COLOR256:
					DecodePalette();
					break;
				case FLIC_WORDDELTA:
					DecodeWordDelta( Pixels, Pitch );
					break;
				case FLIC_BYTEDELTA:
					DecodeByteDelta( Pixels, Pitch, (char*)Chunk + Chunk->Size - 1 );
					break;
				case FLIC_RUNS:
					DecodeRuns( Pixels, Pitch, Height );
					break;
				case FLIC_COPY:
					DecodeCopy();
					break;
			}
			Cur = NextChunk;
		}
		Cur = Next;
		if( Frame > Frames )
		{
			Cur = Data;
			Frame = 1;
			Cur = Cur + ((FLICFRAME*)Cur)->Size;
		}
	}
}

// A whole frame of plain pixels.
void C3DFLIC::DecodeCopy()
{
	char* Line = Pixels;
	for( int y=0; y<Height; y++ )
	{
		char* Dest = Line;
		Line += Pitch;
		for( int x=0; x<Width; x++ )
			*Dest++ = *Cur++;
	}
}

/*-----------------------------------------------------------------------------
	Serialization.
-----------------------------------------------------------------------------*/

FArchive& operator<<( FArchive& Ar, C3DFLIC* F )
{
	Ar.TagStart( C3DSTRING(typeid(C3DFLIC).name()) );
	Ar << F->Frames;
	Ar << F->Width;
	Ar << F->Height;
	Ar << F->Speed;
	if( Ar.IsLoading() )
		F->Frame = 0;
	Ar << F->DataSize;
	if( Ar.IsLoading() )
		F->Data = (char*)C3DAlloc( F->DataSize );
	Ar.Serialize( F->Data, F->DataSize );
	if( Ar.IsLoading() )
		F->Cur = F->Data;
	Ar << F->PixelMode;
	Ar << F->Pitch;
	if( F->PixelMode == C3DFLIC_Own )
	{
		if( Ar.IsLoading() )
			F->Pixels = (char*)C3DAlloc( F->Width * F->Height );
		Ar.Serialize( F->Pixels, F->Width * F->Height );
	}
	Ar << F->PaletteMode;
	if( F->PaletteMode == C3DFLIC_Own )
	{
		if( Ar.IsLoading() )
			F->Palette = (char*)C3DAlloc( 768 );
		Ar.Serialize( F->Palette, 768 );
	}
	Ar.TagEnd();
	return Ar;
}
