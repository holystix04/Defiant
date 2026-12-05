/*=============================================================================
	Hash.cpp: SHA-1 (FIPS 180-4) and MD5 (RFC 1321), our own.

	Both take the data in 64-byte blocks and pad the last one the same way:
	a 1 bit, zeros, and the length in bits in the last 8 bytes (big-endian
	for SHA-1, little-endian for MD5). MD5 is here only for libunshield,
	which checks each file it extracts against the MD5 the cabinet keeps
	(md5/md5.h).
=============================================================================*/

// The installer shares no layouts with the engine: the default packing,
// not the engine's /Zp4.
#pragma pack(push, 8)

#include <string.h>
#include "Hash.h"
#include "md5/md5.h"

static inline uint32_t RotateLeft( uint32_t X, int N ) { return (X << N) | (X >> (32-N)); }

/*-----------------------------------------------------------------------------
	SHA-1.
-----------------------------------------------------------------------------*/

FSha1::FSha1()
:	Length( 0 )
{
	State[0] = 0x67452301;
	State[1] = 0xEFCDAB89;
	State[2] = 0x98BADCFE;
	State[3] = 0x10325476;
	State[4] = 0xC3D2E1F0;
}

void FSha1::Transform( const uint8_t* Data )
{
	// The block's sixteen big-endian words, stretched to eighty.
	uint32_t W[80];
	for( int i=0; i<16; i++ )
		W[i] = ((uint32_t)Data[i*4]<<24) | (Data[i*4+1]<<16) | (Data[i*4+2]<<8) | Data[i*4+3];
	for( int i=16; i<80; i++ )
		W[i] = RotateLeft( W[i-3] ^ W[i-8] ^ W[i-14] ^ W[i-16], 1 );

	// Eighty rounds in four sets of twenty, each with its own function and
	// constant.
	uint32_t A=State[0], B=State[1], C=State[2], D=State[3], E=State[4];
	for( int i=0; i<80; i++ )
	{
		uint32_t F, K;
		if( i<20 )		{ F = (B & C) | (~B & D);			K = 0x5A827999; }
		else if( i<40 )	{ F = B ^ C ^ D;					K = 0x6ED9EBA1; }
		else if( i<60 )	{ F = (B & C) | (B & D) | (C & D);	K = 0x8F1BBCDC; }
		else			{ F = B ^ C ^ D;					K = 0xCA62C1D6; }
		uint32_t T = RotateLeft( A, 5 ) + F + E + K + W[i];
		E = D;
		D = C;
		C = RotateLeft( B, 30 );
		B = A;
		A = T;
	}
	State[0] += A;
	State[1] += B;
	State[2] += C;
	State[3] += D;
	State[4] += E;
}

void FSha1::Update( const void* InData, size_t Size )
{
	const uint8_t* Data = (const uint8_t*)InData;
	size_t Used = (size_t)(Length % 64);
	Length += Size;
	if( Used )
	{
		size_t Take = Size<64-Used ? Size : 64-Used;
		memcpy( Block+Used, Data, Take );
		Data += Take;
		Size -= Take;
		if( Used+Take<64 )
			return;
		Transform( Block );
	}
	for( ; Size>=64; Data+=64, Size-=64 )
		Transform( Data );
	memcpy( Block, Data, Size );
}

std::string FSha1::HexDigest()
{
	uint64_t Bits = Length * 8;
	uint8_t Pad[72] = { 0x80 };
	size_t PadSize = (Length % 64)<56 ? 56-(Length % 64) : 120-(Length % 64);
	for( int i=0; i<8; i++ )
		Pad[PadSize+i] = (uint8_t)(Bits >> (56-8*i));
	Update( Pad, PadSize+8 );

	static const char Hex[] = "0123456789abcdef";
	std::string Result;
	for( int i=0; i<20; i++ )
	{
		uint8_t Byte = (uint8_t)(State[i/4] >> (24-8*(i%4)));
		Result += Hex[Byte>>4];
		Result += Hex[Byte&15];
	}
	return Result;
}

/*-----------------------------------------------------------------------------
	MD5.
-----------------------------------------------------------------------------*/

// The sixty-four additive constants: the integer part of 2^32 times the
// absolute sine of 1 to 64, as RFC 1321 lists them.
static const uint32_t MD5Constants[64] =
{
	0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
	0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
	0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
	0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
	0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
	0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
	0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
	0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};

// How far each round rotates, by its set of sixteen and its place in a
// group of four.
static const int MD5Shifts[4][4] =
{
	{ 7, 12, 17, 22 },
	{ 5,  9, 14, 20 },
	{ 4, 11, 16, 23 },
	{ 6, 10, 15, 21 },
};

static void MD5Transform( uint32_t* State, const unsigned char* Data )
{
	uint32_t X[16];
	for( int i=0; i<16; i++ )
		X[i] = Data[i*4] | (Data[i*4+1]<<8) | (Data[i*4+2]<<16) | ((uint32_t)Data[i*4+3]<<24);

	uint32_t A=State[0], B=State[1], C=State[2], D=State[3];
	for( int i=0; i<64; i++ )
	{
		// Each set of sixteen has its own function and its own order of
		// the block's words.
		uint32_t F;
		int Word;
		switch( i/16 )
		{
			case 0:  F = (B & C) | (~B & D); Word = i;            break;
			case 1:  F = (B & D) | (C & ~D); Word = (5*i+1) % 16; break;
			case 2:  F = B ^ C ^ D;          Word = (3*i+5) % 16; break;
			default: F = C ^ (B | ~D);       Word = (7*i) % 16;   break;
		}
		uint32_t T = D;
		D = C;
		C = B;
		B = B + RotateLeft( A + F + MD5Constants[i] + X[Word], MD5Shifts[i/16][i%4] );
		A = T;
	}
	State[0] += A;
	State[1] += B;
	State[2] += C;
	State[3] += D;
}

extern "C" void MD5Init( MD5_CTX* Context )
{
	Context->State[0] = 0x67452301;
	Context->State[1] = 0xefcdab89;
	Context->State[2] = 0x98badcfe;
	Context->State[3] = 0x10325476;
	Context->Length   = 0;
}

extern "C" void MD5Update( MD5_CTX* Context, const unsigned char* Data, size_t Size )
{
	size_t Used = (size_t)(Context->Length % 64);
	Context->Length += Size;
	if( Used )
	{
		size_t Take = Size<64-Used ? Size : 64-Used;
		memcpy( Context->Block+Used, Data, Take );
		Data += Take;
		Size -= Take;
		if( Used+Take<64 )
			return;
		MD5Transform( Context->State, Context->Block );
	}
	for( ; Size>=64; Data+=64, Size-=64 )
		MD5Transform( Context->State, Data );
	memcpy( Context->Block, Data, Size );
}

extern "C" void MD5Final( unsigned char Digest[16], MD5_CTX* Context )
{
	uint64_t Bits = Context->Length * 8;
	unsigned char Pad[72] = { 0x80 };
	size_t PadSize = (Context->Length % 64)<56 ? 56-(Context->Length % 64) : 120-(Context->Length % 64);
	for( int i=0; i<8; i++ )
		Pad[PadSize+i] = (unsigned char)(Bits >> (8*i));
	MD5Update( Context, Pad, PadSize+8 );
	for( int i=0; i<16; i++ )
		Digest[i] = (unsigned char)(Context->State[i/4] >> (8*(i%4)));
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/

#pragma pack(pop)
