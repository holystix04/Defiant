/*=============================================================================
	UnBits.cpp: bit streams (FBitWriter, FBitReader).

	Build 338 still moves bits one at a time; appBitsCpy is here but
	nothing in Core calls it yet.
=============================================================================*/

#include "CorePrivate.h"

// One bit set, and the bits below it, for each bit position in a byte.
static BYTE GShift[8]={0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80};
static BYTE GMask [8]={0x00,0x01,0x03,0x07,0x0f,0x1f,0x3f,0x7f};

/*-----------------------------------------------------------------------------
	Copying a run of bits.
-----------------------------------------------------------------------------*/

// Copies BitCount bits from Src (starting SrcBit bits in) to Dest (starting
// DestBit bits in), leaving the other bits of Dest alone. Under 32 bits and
// at exactly 32 it works on whole DWORDs; above that, a byte at a time.
void appBitsCpy( BYTE* Dest, INT DestBit, BYTE* Src, INT SrcBit, INT BitCount )
{
	if( BitCount < 32 )
	{
		DWORD* D         = (DWORD*)Dest;
		DWORD* S         = (DWORD*)Src;
		INT    DestIndex = DestBit/32;
		INT    SrcIndex  = SrcBit/32;
		INT    LastDest  = (DestBit+BitCount)/32;
		INT    LastSrc   = (SrcBit+BitCount)/32;
		INT    SrcShift  = SrcBit & 31;
		INT    DestShift = DestBit & 31;
		DWORD  FirstMask = 0xFFFFFFFF << DestShift;
		DWORD  LastMask  = 0xFFFFFFFF << ((DestBit+BitCount) & 31);
		DWORD  Bits;
		if( SrcShift && SrcIndex!=LastSrc )
			Bits = (S[LastSrc] << (32-SrcShift)) | (S[SrcIndex] >> SrcShift);
		else
			Bits = S[SrcIndex] >> SrcShift;
		if( DestIndex==LastDest )
		{
			// All within one DWORD.
			DWORD Mask = FirstMask & ~LastMask;
			D[DestIndex] = ((Bits << DestShift) & Mask) | (D[DestIndex] & ~Mask);
		}
		else
		{
			D[DestIndex] = ((Bits << DestShift) & FirstMask) | (D[DestIndex] & ~FirstMask);
			if( LastMask )
				D[LastDest] = ((Bits >> (32-DestShift)) & ~LastMask) | (D[LastDest] & LastMask);
		}
	}
	else if( BitCount == 32 )
	{
		DWORD* D         = (DWORD*)Dest;
		DWORD* S         = (DWORD*)Src;
		INT    DestIndex = DestBit/32;
		INT    SrcIndex  = SrcBit/32;
		INT    SrcShift  = SrcBit & 31;
		INT    DestShift = DestBit & 31;
		DWORD  Bits;
		if( SrcShift==0 )
			Bits = S[SrcIndex];
		else
			Bits = (S[SrcIndex+1] << (32-SrcShift)) | (S[SrcIndex] >> SrcShift);
		if( DestShift==0 )
			D[DestIndex] = Bits;
		else
		{
			DWORD Mask = 0xFFFFFFFF << DestShift;
			D[DestIndex  ] = (D[DestIndex] & ~Mask) | (Bits << DestShift);
			D[DestIndex+1] = (Bits >> (32-DestShift)) | (D[DestIndex+1] & Mask);
		}
	}
	else
	{
		// Byte by byte: Bits holds the source shifted into place, and each
		// step takes in the next source byte above what is left of it.
		INT   DestIndex = DestBit/8;
		DWORD FirstMask = 0xFF << (DestBit & 7);
		INT   LastDest  = (DestBit+BitCount)/8;
		DWORD LastMask  = 0xFF << ((DestBit+BitCount) & 7);
		INT   SrcIndex  = SrcBit/8;
		INT   LastSrc   = (SrcBit+BitCount)/8;
		INT   Shift     = (DestBit & 7) - (SrcBit & 7);
		INT   DestCount = LastDest-DestIndex;
		INT   SrcCount  = LastSrc-SrcIndex;
		DWORD Count;
		DWORD Bits;
		if( Shift>=0 )
		{
			Count = Max( DestCount, SrcCount );
			Bits  = Src[SrcIndex] << Shift;
			Shift += 8;
		}
		else
		{
			// The first destination byte needs two source bytes.
			Shift += 8;
			Count = Max( DestCount, SrcCount-1 );
			Bits  = Src[SrcIndex] << Shift;
			SrcIndex++;
			Shift += 8;
			Bits  = (((DWORD)Src[SrcIndex] << Shift) + Bits) >> 8;
		}
		Dest[DestIndex] = (BYTE)((Bits & FirstMask) | (Dest[DestIndex] & ~FirstMask));
		SrcIndex++;
		DestIndex++;
		for( ; Count>1; Count-- )
		{
			Bits = (((DWORD)Src[SrcIndex] << Shift) + Bits) >> 8;
			SrcIndex++;
			Dest[DestIndex] = (BYTE)Bits;
			DestIndex++;
		}
		if( LastMask != 0xFF )
		{
			Bits = (((DWORD)Src[SrcIndex] << Shift) + Bits) >> 8;
			Dest[DestIndex] = (BYTE)((Dest[DestIndex] & LastMask) | (Bits & ~LastMask));
		}
	}
}

/*-----------------------------------------------------------------------------
	FBitWriter.
-----------------------------------------------------------------------------*/

FBitWriter::FBitWriter( INT InMaxBits )
:	Num			( 0 )
,	Max			( InMaxBits )
,	Buffer		( (InMaxBits+7)>>3 )
{
	guard(FBitWriter::FBitWriter);
	appMemzero( &Buffer(0), Buffer.Num() );
	ArIsPersistent = ArIsSaving = 1;
	ArNetVer |= 0x80000000;
	unguard;
}

void FBitWriter::SerializeBits( void* Src, INT LengthBits )
{
	guardSlow(FBitWriter::SerializeBits);
	if( Num+LengthBits<=Max )
	{
		for( INT i=0; i<LengthBits; i++,Num++ )
			if( ((BYTE*)Src)[i>>3] & GShift[i&7] )
				Buffer(Num>>3) |= GShift[Num&7];
	}
	else ArIsError = 1;
	unguardSlow;
}

// The same as SerializeBits, for whole bytes.
void FBitWriter::Serialize( void* Src, INT LengthBytes )
{
	guardSlow(FBitWriter::Serialize);
	INT LengthBits = LengthBytes*8;
	if( Num+LengthBits<=Max )
	{
		for( INT i=0; i<LengthBits; i++,Num++ )
			if( ((BYTE*)Src)[i>>3] & GShift[i&7] )
				Buffer(Num>>3) |= GShift[Num&7];
	}
	else ArIsError = 1;
	unguardSlow;
}

// Writes Value in as few bits as can hold anything below ValueMax.
void FBitWriter::SerializeInt( DWORD& Value, DWORD ValueMax )
{
	guardSlow(FBitWriter::SerializeInt);
	if( Num+appCeilLogTwo(ValueMax)<=Max )
	{
		DWORD NewValue=0;
		for( DWORD Mask=1; NewValue+Mask<ValueMax && Mask; Mask*=2,Num++ )
		{
			if( Value&Mask )
			{
				Buffer(Num>>3) += GShift[Num&7];
				NewValue += Mask;
			}
		}
	}
	else ArIsError = 1;
	unguardSlow;
}

void FBitWriter::WriteInt( DWORD Value, DWORD ValueMax )
{
	guardSlow(FBitWriter::WriteInt);
	if( Num+appCeilLogTwo(ValueMax)<=Max )
	{
		DWORD NewValue=0;
		for( DWORD Mask=1; NewValue+Mask<ValueMax && Mask; Mask*=2,Num++ )
		{
			if( Value&Mask )
			{
				Buffer(Num>>3) += GShift[Num&7];
				NewValue += Mask;
			}
		}
	}
	else ArIsError = 1;
	unguardSlow;
}

void FBitWriter::WriteBit( BYTE In )
{
	guardSlow(FBitWriter::WriteBit);
	if( Num+1<=Max )
	{
		if( In )
			Buffer(Num>>3) |= GShift[Num&7];
		Num++;
	}
	else ArIsError = 1;
	unguardSlow;
}

BYTE* FBitWriter::GetData()
{
	guardSlow(FBitWriter::GetData);
	return &Buffer(0);
	unguardSlow;
}

INT FBitWriter::GetNumBytes()
{
	return (Num+7)>>3;
}

INT FBitWriter::GetNumBits()
{
	return Num;
}

void FBitWriter::SetOverflowed()
{
	ArIsError = 1;
}

/*-----------------------------------------------------------------------------
	FBitWriterMark.
-----------------------------------------------------------------------------*/

// Rewinds the writer to the mark, clearing what was written since.
void FBitWriterMark::Pop( FBitWriter& Writer )
{
	guardSlow(FBitWriterMark::Pop);
	if( Num&7 )
		Writer.Buffer(Num>>3) &= GMask[Num&7];
	INT Start = (Num       +7)>>3;
	INT End   = (Writer.Num+7)>>3;
	appMemzero( &Writer.Buffer(Start), End-Start );
	Writer.ArIsError = Overflowed;
	Writer.Num       = Num;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FBitReader.
-----------------------------------------------------------------------------*/

FBitReader::FBitReader( BYTE* Src, INT CountBits )
:	Num			( CountBits )
,	Buffer		( (CountBits+7)>>3 )
,	Pos			( 0 )
{
	guard(FBitReader::FBitReader);
	ArIsPersistent = ArIsLoading = 1;
	ArNetVer |= 0x80000000;
	if( Src )
		appMemcpy( &Buffer(0), Src, (CountBits+7)>>3 );
	unguard;
}

// Takes CountBits bits from another reader.
void FBitReader::SetData( FBitReader& Src, INT CountBits )
{
	guard(FBitReader::SetData);
	Num        = CountBits;
	Pos        = 0;
	ArIsError  = 0;
	Buffer.Empty();
	Buffer.Add( (CountBits+7)>>3 );
	Src.SerializeBits( &Buffer(0), CountBits );
	unguard;
}

void FBitReader::SerializeBits( void* Dest, INT LengthBits )
{
	guardSlow(FBitReader::SerializeBits);
	appMemzero( Dest, (LengthBits+7)>>3 );
	if( Pos+LengthBits<=Num )
	{
		for( INT i=0; i<LengthBits; i++,Pos++ )
			if( Buffer(Pos>>3) & GShift[Pos&7] )
				((BYTE*)Dest)[i>>3] |= GShift[i&7];
	}
	else SetOverflowed();
	unguardSlow;
}

void FBitReader::SerializeInt( DWORD& Value, DWORD ValueMax )
{
	guardSlow(FBitReader::SerializeInt);
	Value=0;
	for( DWORD Mask=1; Value+Mask<ValueMax && Mask; Mask*=2,Pos++ )
	{
		if( Pos>=Num )
		{
			ArIsError = 1;
			break;
		}
		if( Buffer(Pos>>3) & GShift[Pos&7] )
			Value |= Mask;
	}
	unguardSlow;
}

DWORD FBitReader::ReadInt( DWORD Max )
{
	guardSlow(FBitReader::ReadInt);
	DWORD Value=0;
	SerializeInt( Value, Max );
	return Value;
	unguardSlow;
}

BYTE FBitReader::ReadBit()
{
	guardSlow(FBitReader::ReadBit);
	BYTE Bit=0;
	SerializeBits( &Bit, 1 );
	return Bit;
	unguardSlow;
}

void FBitReader::Serialize( void* Dest, INT LengthBytes )
{
	guardSlow(FBitReader::Serialize);
	SerializeBits( Dest, LengthBytes*8 );
	unguardSlow;
}

BYTE* FBitReader::GetData()
{
	guardSlow(FBitReader::GetData);
	return &Buffer(0);
	unguardSlow;
}

UBOOL FBitReader::AtEnd()
{
	return ArIsError || Pos==Num;
}

void FBitReader::SetOverflowed()
{
	ArIsError = 1;
}

INT FBitReader::GetNumBytes()
{
	return (Num+7)>>3;
}

INT FBitReader::GetNumBits()
{
	return Num;
}

INT FBitReader::GetPosBits()
{
	return Pos;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
