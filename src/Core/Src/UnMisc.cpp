/*=============================================================================
	UnMisc.cpp: Core's general functions: output devices, strings, CRCs,
	MD5, command-line parsing, localization, files, start-up and shut-down.
=============================================================================*/

// (Before Core, whose clock() macro would break it.)
#include <chrono>
#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	Timing.
-----------------------------------------------------------------------------*/

// Both read the C++ steady clock. GSecondsPerCycle (Core.cpp) is its tick.
typedef std::chrono::steady_clock FSteadyClock;
static_assert( FSteadyClock::period::num==1 && FSteadyClock::period::den==1000000000, "GSecondsPerCycle assumes a nanosecond clock" );

CORE_API DWORD appCycles()
{
	return (DWORD)FSteadyClock::now().time_since_epoch().count();
}

CORE_API FTime appRealSeconds()
{
	return std::chrono::duration<DOUBLE>( FSteadyClock::now().time_since_epoch() ).count();
}

/*-----------------------------------------------------------------------------
	FArchive.
-----------------------------------------------------------------------------*/

// Serializes a zero-terminated string of at most MaxLength characters.
void FArchive::String( TCHAR* S, INT MaxLength )
{
	guardSlow(FArchive::String);
	check(MaxLength>0);
	INT Count;
	for( Count=0; Count<MaxLength-1; Count++ )
	{
		Serialize( &S[Count], sizeof(TCHAR) );
		if( S[Count] == 0 )
			break;
	}
	S[Count] = 0;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FOutputDevice.
-----------------------------------------------------------------------------*/

void FOutputDevice::Log( EName Event, const TCHAR* Str )
{
	if( !FName::SafeSuppressed(Event) )
		Serialize( Str, Event );
}

void FOutputDevice::Log( const TCHAR* Str )
{
	if( !FName::SafeSuppressed(NAME_Log) )
		Serialize( Str, NAME_Log );
}

void FOutputDevice::Log( const FString& S )
{
	if( !FName::SafeSuppressed(NAME_Log) )
		Serialize( *S, NAME_Log );
}

void FOutputDevice::Log( enum EName Type, const FString& S )
{
	if( !FName::SafeSuppressed(Type) )
		Serialize( *S, Type );
}

void FOutputDevice::Logf( EName Event, const TCHAR* Fmt, ... )
{
	if( !FName::SafeSuppressed(Event) )
	{
		TCHAR TempStr[4096];
		GET_VARARGS(TempStr,ARRAY_COUNT(TempStr),Fmt);
		Serialize( TempStr, Event );
	}
}

void FOutputDevice::Logf( const TCHAR* Fmt, ... )
{
	if( !FName::SafeSuppressed(NAME_Log) )
	{
		TCHAR TempStr[4096];
		GET_VARARGS(TempStr,ARRAY_COUNT(TempStr),Fmt);
		Serialize( TempStr, NAME_Log );
	}
}

/*-----------------------------------------------------------------------------
	FArray.
-----------------------------------------------------------------------------*/

void FArray::Realloc( INT ElementSize )
{
	guard(FArray::Realloc);
	Data = appRealloc( Data, ArrayMax*ElementSize, TEXT("FArray") );
	unguardf(( TEXT("%i*%i"), ArrayMax, ElementSize ));
}

// Removes Count elements at Index, shrinking the allocation when much of
// it is left unused.
void FArray::Remove( INT Index, INT Count, INT ElementSize )
{
	guardSlow(FArray::Remove);
	if( Count )
	{
		appMemmove
		(
			(BYTE*)Data + (Index      ) * ElementSize,
			(BYTE*)Data + (Index+Count) * ElementSize,
			(ArrayNum - Index - Count ) * ElementSize
		);
		ArrayNum -= Count;
		if
		(	(3*ArrayNum<2*ArrayMax || (ArrayMax-ArrayNum)*ElementSize>=16384)
		&&	(ArrayMax-ArrayNum>64 || ArrayNum==0) )
		{
			ArrayMax = ArrayNum;
			Realloc( ElementSize );
		}
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FString.
-----------------------------------------------------------------------------*/

FString FString::Chr( TCHAR Ch )
{
	guardSlow(FString::Chr);
	TCHAR Temp[2]={Ch,0};
	return FString(Temp);
	unguardSlow;
}

// The string padded to ChCount characters with spaces in front.
FString FString::LeftPad( INT ChCount )
{
	guardSlow(FString::LeftPad);
	INT Pad = ChCount - Len();
	if( Pad > 0 )
	{
		TCHAR* Ch = (TCHAR*)appAlloca((Pad+1)*sizeof(TCHAR));
		INT i;
		for( i=0; i<Pad; i++ )
			Ch[i] = ' ';
		Ch[i] = 0;
		return FString(Ch) + *this;
	}
	else return *this;
	unguardSlow;
}

FString FString::RightPad( INT ChCount )
{
	guardSlow(FString::RightPad);
	INT Pad = ChCount - Len();
	if( Pad > 0 )
	{
		TCHAR* Ch = (TCHAR*)appAlloca((Pad+1)*sizeof(TCHAR));
		INT i;
		for( i=0; i<Pad; i++ )
			Ch[i] = ' ';
		Ch[i] = 0;
		return *this + (const TCHAR*)Ch;
	}
	else return *this;
	unguardSlow;
}

// Numeric constructors (none of them does anything in this build).
FString::FString( BYTE Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( SBYTE Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( _WORD Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( SWORD Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( INT Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( DWORD Arg, INT Digits )
: TArray<TCHAR>()
{}
FString::FString( FLOAT Arg, INT Digits, INT RightDigits, UBOOL LeadZero )
: TArray<TCHAR>()
{}
FString::FString( DOUBLE Arg, INT Digits, INT RightDigits, UBOOL LeadZero )
: TArray<TCHAR>()
{}

FString FString::Printf( const TCHAR* Fmt, ... )
{
	TCHAR TempStr[4096];
	GET_VARARGS( TempStr, ARRAY_COUNT(TempStr), Fmt );
	return FString(TempStr);
}

// Strings are saved as a compact count (negative: 16-bit characters) and
// the characters, the terminator included.
CORE_API FArchive& operator<<( FArchive& Ar, FString& A )
{
	guard(FString<<);
	A.CountBytes( Ar );
	INT SaveNum = appIsPureAnsi(*A) ? A.Num() : -A.Num();
	Ar << AR_INDEX(SaveNum);
	if( Ar.IsLoading() )
	{
		A.ArrayMax = A.ArrayNum = Abs(SaveNum);
		A.Realloc( sizeof(TCHAR) );
		if( SaveNum>=0 )
			for( INT i=0; i<A.Num(); i++ )
				{ANSICHAR ACh; Ar << *(BYTE*)&ACh; A(i)=FromAnsi(ACh);}
		else
			for( INT i=0; i<A.Num(); i++ )
				{UNICHAR UCh; Ar << UCh; A(i)=FromUnicode(UCh);}
		if( Ar.IsLoading() && A.Num()==1 )
			A.Empty();
	}
	else
	{
		if( SaveNum>=0 )
			for( INT i=0; i<A.Num(); i++ )
				{ANSICHAR ACh=ToAnsi(A(i)); Ar << *(BYTE*)&ACh;}
		else
			for( INT i=0; i<A.Num(); i++ )
				{UNICHAR UCh=ToUnicode(A(i)); Ar << UCh;}
	}
	return Ar;
	unguard;
}

/*-----------------------------------------------------------------------------
	Strings.
-----------------------------------------------------------------------------*/

CORE_API UBOOL appIsPureAnsi( const TCHAR* Str )
{
	return 1;
}

// May be called before Core has started.
CORE_API void VARARGS appFailAssert( const ANSICHAR* Expr, const ANSICHAR* File, INT Line )
{
	appErrorf( TEXT("Assertion failed: %s [File:%s] [Line: %i]"), appFromAnsi(Expr), appFromAnsi(File), Line );
}

// A filename's extension.
CORE_API const TCHAR* appFExt( const TCHAR* fname )
{
	guard(appFExt);
	if( appStrchr(fname,':') )
		fname = appStrchr(fname,':')+1;
	while( appStrchr(fname,'/') )
		fname = appStrchr(fname,'/')+1;
	while( appStrchr(fname,'.') )
		fname = appStrchr(fname,'.')+1;
	return fname;
	unguard;
}

// One of 256 rotating 1024-character buffers.
CORE_API TCHAR* appStaticString1024()
{
	guard(appStaticString1024);
	static TCHAR Results[256][1024];
	static INT Count=0;
	TCHAR* Result = Results[Count++ & 255];
	*Result = 0;
	return Result;
	unguard;
}

CORE_API ANSICHAR* appAnsiStaticString1024()
{
	return (ANSICHAR*)appStaticString1024();
}

// Finds Find in Str as a word start, ignoring case.
const TCHAR* appStrfind( const TCHAR* Str, const TCHAR* Find )
{
	guard(appStrfind);
	UBOOL Alnum  = 0;
	TCHAR f      = (*Find<'a' || *Find>'z') ? (*Find) : (*Find+'A'-'a');
	INT   Length = appStrlen(Find++)-1;
	TCHAR c      = *Str++;
	while( c )
	{
		if( c>='a' && c<='z' )
			c += 'A'-'a';
		if( !Alnum && c==f && !appStrnicmp(Str,Find,Length) )
			return Str-1;
		Alnum = (c>='A' && c<='Z') || (c>='0' && c<='9');
		c = *Str++;
	}
	return NULL;
	unguard;
}

// Num spaces.
const TCHAR* appSpc( INT Num )
{
	guard(spc);
	static TCHAR Spacing[256];
	static INT OldNum=-1;
	if( Num != OldNum )
	{
		for( OldNum=0; OldNum<Num; OldNum++ )
			Spacing[OldNum] = ' ';
		Spacing[Num] = 0;
	}
	return Spacing;
	unguard;
}

/*-----------------------------------------------------------------------------
	Memory and CRCs.
-----------------------------------------------------------------------------*/

CORE_API void appMemswap( void* Ptr1, void* Ptr2, DWORD Size )
{
	void* Temp = appAlloca(Size);
	appMemcpy( Temp, Ptr1, Size );
	appMemcpy( Ptr1, Ptr2, Size );
	appMemcpy( Ptr2, Temp, Size );
}

#define CRC32_POLY 0x04c11db7
CORE_API DWORD GCRCTable[256];

DWORD appMemCrc( const void* InData, INT Length, DWORD CRC )
{
	guardSlow(appMemCrc);
	BYTE* Data = (BYTE*)InData;
	CRC = ~CRC;
	for( INT i=0; i<Length; i++ )
		CRC = (CRC << 8) ^ GCRCTable[(CRC >> 24) ^ Data[i]];
	return ~CRC;
	unguardSlow;
}

DWORD appStrCrc( const TCHAR* Data )
{
	guardSlow(appStrCrc);
	INT Length = appStrlen( Data );
	DWORD CRC = 0xFFFFFFFF;
	for( INT i=0; i<Length; i++ )
	{
		TCHAR C   = Data[i];
		INT   CL  = (C&255);
		CRC       = (CRC << 8) ^ GCRCTable[(CRC >> 24) ^ CL];
	}
	return ~CRC;
	unguardSlow;
}

DWORD appStrCrcCaps( const TCHAR* Data )
{
	guardSlow(appStrCrcCaps);
	INT Length = appStrlen( Data );
	DWORD CRC = 0xFFFFFFFF;
	for( INT i=0; i<Length; i++ )
	{
		TCHAR C   = appToUpper(Data[i]);
		INT   CL  = (C&255);
		CRC       = (CRC << 8) ^ GCRCTable[(CRC >> 24) ^ CL];
	}
	return ~CRC;
	unguardSlow;
}

// Base-two logarithms of 0..256, rounded up (built by appInit).
static BYTE GLogs[257];

CORE_API BYTE appCeilLogTwo( DWORD Arg )
{
	if( --Arg == MAXDWORD )
		return 0;
	BYTE Shift = Arg<=0x10000 ? (Arg<=0x100?0:8) : (Arg<=0x1000000?16:24);
	return Shift + GLogs[Arg>>Shift];
}

/*-----------------------------------------------------------------------------
	MD5 (RFC 1321).
-----------------------------------------------------------------------------*/

// Rotation amounts for each step of each round.
enum {S11=7,  S12=12, S13=17, S14=22};
enum {S21=5,  S22=9,  S23=14, S24=20};
enum {S31=4,  S32=11, S33=16, S34=23};
enum {S41=6,  S42=10, S43=15, S44=21};

// The padding: a 1 bit, then zeros.
static BYTE PADDING[64] =
{
	0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

// The four rounds' functions, and one step of each.
#define F(x, y, z) (((x) & (y)) | ((~x) & (z)))
#define G(x, y, z) (((x) & (z)) | ((y) & (~z)))
#define H(x, y, z) ((x) ^ (y) ^ (z))
#define I(x, y, z) ((y) ^ ((x) | (~z)))
#define ROTLEFT(x, n) (((x) << (n)) | ((x) >> (32-(n))))
#define FF(a, b, c, d, x, s, ac) { (a) += F ((b), (c), (d)) + (x) + (DWORD)(ac); (a) = ROTLEFT ((a), (s)); (a) += (b); }
#define GG(a, b, c, d, x, s, ac) { (a) += G ((b), (c), (d)) + (x) + (DWORD)(ac); (a) = ROTLEFT ((a), (s)); (a) += (b); }
#define HH(a, b, c, d, x, s, ac) { (a) += H ((b), (c), (d)) + (x) + (DWORD)(ac); (a) = ROTLEFT ((a), (s)); (a) += (b); }
#define II(a, b, c, d, x, s, ac) { (a) += I ((b), (c), (d)) + (x) + (DWORD)(ac); (a) = ROTLEFT ((a), (s)); (a) += (b); }

CORE_API void appMD5Init( FMD5Context* context )
{
	context->count[0] = context->count[1] = 0;
	context->state[0] = 0x67452301;
	context->state[1] = 0xefcdab89;
	context->state[2] = 0x98badcfe;
	context->state[3] = 0x10325476;
}

CORE_API void appMD5Update( FMD5Context* context, BYTE* input, INT inputLen )
{
	INT i, index, partLen;

	// Bytes already buffered, and the bit count.
	index = (INT)((context->count[0] >> 3) & 0x3F);
	if ((context->count[0] += ((DWORD)inputLen << 3)) < ((DWORD)inputLen << 3))
		context->count[1]++;
	context->count[1] += ((DWORD)inputLen >> 29);
	partLen = 64 - index;

	// Every whole block.
	if (inputLen >= partLen)
	{
		appMemcpy( &context->buffer[index], input, partLen );
		appMD5Transform( context->state, context->buffer );
		for (i = partLen; i + 63 < inputLen; i += 64)
			appMD5Transform( context->state, &input[i] );
		index = 0;
	}
	else
		i = 0;

	// What is left waits in the buffer.
	appMemcpy( &context->buffer[index], &input[i], inputLen-i );
}

CORE_API void appMD5Final( BYTE* digest, FMD5Context* context )
{
	BYTE bits[8];
	INT index, padLen;
	appMD5Encode( bits, context->count, 8 );
	index = (INT)((context->count[0] >> 3) & 0x3f);
	padLen = (index < 56) ? (56 - index) : (120 - index);
	appMD5Update( context, PADDING, padLen );
	appMD5Update( context, bits, 8 );
	appMD5Encode( digest, context->state, 16 );
	appMemset( context, 0, sizeof(*context) );
}

CORE_API void appMD5Transform( DWORD* state, BYTE* block )
{
	DWORD a = state[0], b = state[1], c = state[2], d = state[3], x[16];
	appMD5Decode( x, block, 64 );

	// Round 1.
	FF (a, b, c, d, x[ 0], S11, 0xd76aa478);
	FF (d, a, b, c, x[ 1], S12, 0xe8c7b756);
	FF (c, d, a, b, x[ 2], S13, 0x242070db);
	FF (b, c, d, a, x[ 3], S14, 0xc1bdceee);
	FF (a, b, c, d, x[ 4], S11, 0xf57c0faf);
	FF (d, a, b, c, x[ 5], S12, 0x4787c62a);
	FF (c, d, a, b, x[ 6], S13, 0xa8304613);
	FF (b, c, d, a, x[ 7], S14, 0xfd469501);
	FF (a, b, c, d, x[ 8], S11, 0x698098d8);
	FF (d, a, b, c, x[ 9], S12, 0x8b44f7af);
	FF (c, d, a, b, x[10], S13, 0xffff5bb1);
	FF (b, c, d, a, x[11], S14, 0x895cd7be);
	FF (a, b, c, d, x[12], S11, 0x6b901122);
	FF (d, a, b, c, x[13], S12, 0xfd987193);
	FF (c, d, a, b, x[14], S13, 0xa679438e);
	FF (b, c, d, a, x[15], S14, 0x49b40821);

	// Round 2.
	GG (a, b, c, d, x[ 1], S21, 0xf61e2562);
	GG (d, a, b, c, x[ 6], S22, 0xc040b340);
	GG (c, d, a, b, x[11], S23, 0x265e5a51);
	GG (b, c, d, a, x[ 0], S24, 0xe9b6c7aa);
	GG (a, b, c, d, x[ 5], S21, 0xd62f105d);
	GG (d, a, b, c, x[10], S22,  0x2441453);
	GG (c, d, a, b, x[15], S23, 0xd8a1e681);
	GG (b, c, d, a, x[ 4], S24, 0xe7d3fbc8);
	GG (a, b, c, d, x[ 9], S21, 0x21e1cde6);
	GG (d, a, b, c, x[14], S22, 0xc33707d6);
	GG (c, d, a, b, x[ 3], S23, 0xf4d50d87);
	GG (b, c, d, a, x[ 8], S24, 0x455a14ed);
	GG (a, b, c, d, x[13], S21, 0xa9e3e905);
	GG (d, a, b, c, x[ 2], S22, 0xfcefa3f8);
	GG (c, d, a, b, x[ 7], S23, 0x676f02d9);
	GG (b, c, d, a, x[12], S24, 0x8d2a4c8a);

	// Round 3.
	HH (a, b, c, d, x[ 5], S31, 0xfffa3942);
	HH (d, a, b, c, x[ 8], S32, 0x8771f681);
	HH (c, d, a, b, x[11], S33, 0x6d9d6122);
	HH (b, c, d, a, x[14], S34, 0xfde5380c);
	HH (a, b, c, d, x[ 1], S31, 0xa4beea44);
	HH (d, a, b, c, x[ 4], S32, 0x4bdecfa9);
	HH (c, d, a, b, x[ 7], S33, 0xf6bb4b60);
	HH (b, c, d, a, x[10], S34, 0xbebfbc70);
	HH (a, b, c, d, x[13], S31, 0x289b7ec6);
	HH (d, a, b, c, x[ 0], S32, 0xeaa127fa);
	HH (c, d, a, b, x[ 3], S33, 0xd4ef3085);
	HH (b, c, d, a, x[ 6], S34,  0x4881d05);
	HH (a, b, c, d, x[ 9], S31, 0xd9d4d039);
	HH (d, a, b, c, x[12], S32, 0xe6db99e5);
	HH (c, d, a, b, x[15], S33, 0x1fa27cf8);
	HH (b, c, d, a, x[ 2], S34, 0xc4ac5665);

	// Round 4.
	II (a, b, c, d, x[ 0], S41, 0xf4292244);
	II (d, a, b, c, x[ 7], S42, 0x432aff97);
	II (c, d, a, b, x[14], S43, 0xab9423a7);
	II (b, c, d, a, x[ 5], S44, 0xfc93a039);
	II (a, b, c, d, x[12], S41, 0x655b59c3);
	II (d, a, b, c, x[ 3], S42, 0x8f0ccc92);
	II (c, d, a, b, x[10], S43, 0xffeff47d);
	II (b, c, d, a, x[ 1], S44, 0x85845dd1);
	II (a, b, c, d, x[ 8], S41, 0x6fa87e4f);
	II (d, a, b, c, x[15], S42, 0xfe2ce6e0);
	II (c, d, a, b, x[ 6], S43, 0xa3014314);
	II (b, c, d, a, x[13], S44, 0x4e0811a1);
	II (a, b, c, d, x[ 4], S41, 0xf7537e82);
	II (d, a, b, c, x[11], S42, 0xbd3af235);
	II (c, d, a, b, x[ 2], S43, 0x2ad7d2bb);
	II (b, c, d, a, x[ 9], S44, 0xeb86d391);

	state[0] += a;
	state[1] += b;
	state[2] += c;
	state[3] += d;

	// Leave nothing sensitive on the stack.
	appMemset( x, 0, sizeof(x) );
}

// DWORDs to little-endian bytes.
CORE_API void appMD5Encode( BYTE* output, DWORD* input, INT len )
{
	INT i, j;
	for (i = 0, j = 0; j < len; i++, j += 4)
	{
		output[j  ] = (BYTE)(input[i] & 0xff);
		output[j+1] = (BYTE)((input[i] >> 8) & 0xff);
		output[j+2] = (BYTE)((input[i] >> 16) & 0xff);
		output[j+3] = (BYTE)((input[i] >> 24) & 0xff);
	}
}

// Little-endian bytes to DWORDs.
CORE_API void appMD5Decode( DWORD* output, BYTE* input, INT len )
{
	INT i, j;
	for (i = 0, j = 0; j < len; i++, j += 4)
		output[i] = ((DWORD)input[j]) | (((DWORD)input[j+1]) << 8) | (((DWORD)input[j+2]) << 16) | (((DWORD)input[j+3]) << 24);
}

/*-----------------------------------------------------------------------------
	Exceptions.
-----------------------------------------------------------------------------*/

// Throws a formatted message (caught by the guards).
CORE_API void VARARGS appThrowf( const TCHAR* Fmt, ... )
{
	static TCHAR TempStr[4096];
	GET_VARARGS(TempStr,ARRAY_COUNT(TempStr),Fmt);
	throw( TempStr );
}

/*-----------------------------------------------------------------------------
	Parsing parameters: Match is found in Stream (as a word) and what follows
	it is the value.
-----------------------------------------------------------------------------*/

// The value as a string: quoted, or up to a space, line end, tab or comma.
CORE_API UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, TCHAR* Value, INT MaxLen )
{
	guard(ParseString);
	const TCHAR* Found = appStrfind(Stream,Match);
	const TCHAR* Start;
	if( Found )
	{
		Start = Found + appStrlen(Match);
		if( *Start == '\x22' )
		{
			appStrncpy( Value, Start+1, MaxLen );
			Value[MaxLen-1]=0;
			TCHAR* Temp = appStrchr( Value, '\x22' );
			if( Temp != NULL )
				*Temp=0;
		}
		else
		{
			appStrncpy( Value, Start, MaxLen );
			Value[MaxLen-1]=0;
			TCHAR* Temp;
			Temp = appStrchr( Value, ' '  ); if( Temp ) *Temp=0;
			Temp = appStrchr( Value, '\r' ); if( Temp ) *Temp=0;
			Temp = appStrchr( Value, '\n' ); if( Temp ) *Temp=0;
			Temp = appStrchr( Value, '\t' ); if( Temp ) *Temp=0;
			Temp = appStrchr( Value, ','  ); if( Temp ) *Temp=0;
		}
		return 1;
	}
	else return 0;
	unguard;
}

// Whether Stream has the switch -Param or /Param.
UBOOL CORE_API ParseParam( const TCHAR* Stream, const TCHAR* Param )
{
	guard(GetParam);
	const TCHAR* Start = Stream;
	if( *Stream )
		while( (Start=appStrfind(Start+1,Param)) != NULL )
			if( Start>Stream && (Start[-1]=='-' || Start[-1]=='/') )
				return 1;
	return 0;
	unguard;
}

UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, FString& Value )
{
	guard(FString::Parse);
	TCHAR Temp[4096]=TEXT("");
	if( ::Parse( Stream, Match, Temp, ARRAY_COUNT(Temp) ) )
	{
		Value = Temp;
		return 1;
	}
	else return 0;
	unguard;
}

UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, QWORD& Value )
{
	guard(ParseQWORD);
	return Parse( Stream, Match, *(SQWORD*)&Value );
	unguard;
}

UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, SQWORD& Value )
{
	guard(ParseSQWORD);
	TCHAR Temp[4096]=TEXT(""), *Ptr=Temp;
	if( ::Parse( Stream, Match, Temp, ARRAY_COUNT(Temp) ) )
	{
		Value = 0;
		UBOOL Negative = (*Ptr=='-');
		Ptr += Negative;
		while( *Ptr>='0' && *Ptr<='9' )
			Value = Value*10 + *Ptr++ - '0';
		if( Negative )
			Value = -Value;
		return 1;
	}
	else return 0;
	unguard;
}

// An object of Class named by the value ("None" for none).
CORE_API UBOOL ParseObject( const TCHAR* Stream, const TCHAR* Match, UClass* Class, UObject*& DestRes, UObject* InParent )
{
	guard(ParseUObject);
	TCHAR TempStr[256];
	if( !Parse( Stream, Match, TempStr, NAME_SIZE ) )
	{
		return 0;
	}
	else if( appStricmp(TempStr,TEXT("NONE"))==0 )
	{
		DestRes = NULL;
		return 1;
	}
	else
	{
		UObject* Res;
		Res = UObject::StaticFindObject( Class, InParent, TempStr );
		if( !Res )
			return 0;
		DestRes = Res;
		return 1;
	}
	unguard;
}

CORE_API UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, FName& Name )
{
	guard(ParseFName);
	TCHAR TempStr[NAME_SIZE];
	if( !Parse(Stream,Match,TempStr,NAME_SIZE) )
		return 0;
	Name = FName( TempStr );
	return 1;
	unguard;
}

CORE_API UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, DWORD& Value )
{
	guard(ParseDWORD);
	const TCHAR* Temp = appStrfind(Stream,Match);
	TCHAR* End;
	if( Temp==NULL )
		return 0;
	Value = appStrtoi( Temp + appStrlen(Match), &End, 10 );
	return 1;
	unguard;
}

// The small integer parsers succeed on a nonzero value or a leading digit.
UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, BYTE& Value )
{
	guard(ParseBYTE);
	const TCHAR* Temp = appStrfind(Stream,Match);
	if( Temp==NULL )
		return 0;
	Temp += appStrlen( Match );
	Value = (BYTE)appAtoi( Temp );
	return Value!=0 || appIsDigit(Temp[0]);
	unguard;
}

UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, SBYTE& Value )
{
	guard(ParseCHAR);
	const TCHAR* Temp = appStrfind(Stream,Match);
	if( Temp==NULL )
		return 0;
	Temp += appStrlen( Match );
	Value = appAtoi( Temp );
	return Value!=0 || appIsDigit(Temp[0]);
	unguard;
}

UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, _WORD& Value )
{
	guard(ParseWORD);
	const TCHAR* Temp = appStrfind( Stream, Match );
	if( Temp==NULL )
		return 0;
	Temp += appStrlen( Match );
	Value = (_WORD)appAtoi( Temp );
	return Value!=0 || appIsDigit(Temp[0]);
	unguard;
}

UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, SWORD& Value )
{
	guard(ParseSWORD);
	const TCHAR* Temp = appStrfind( Stream, Match );
	if( Temp==NULL )
		return 0;
	Temp += appStrlen( Match );
	Value = (SWORD)appAtoi( Temp );
	return Value!=0 || appIsDigit(Temp[0]);
	unguard;
}

UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, FLOAT& Value )
{
	guard(ParseFLOAT);
	const TCHAR* Temp = appStrfind( Stream, Match );
	if( Temp==NULL )
		return 0;
	Value = appAtof( Temp+appStrlen(Match) );
	return 1;
	unguard;
}

UBOOL CORE_API Parse( const TCHAR* Stream, const TCHAR* Match, INT& Value )
{
	guard(ParseINT);
	const TCHAR* Temp = appStrfind( Stream, Match );
	if( Temp==NULL )
		return 0;
	Value = appAtoi( Temp + appStrlen(Match) );
	return 1;
	unguard;
}

// On, True, the localized True or 1.
UBOOL CORE_API ParseUBOOL( const TCHAR* Stream, const TCHAR* Match, UBOOL& OnOff )
{
	guard(ParseUBOOL);
	TCHAR TempStr[16];
	if( Parse( Stream, Match, TempStr, 16 ) )
	{
		OnOff
		=	!appStricmp(TempStr,TEXT("On"))
		||	!appStricmp(TempStr,TEXT("True"))
		||	!appStricmp(TempStr,GTrue)
		||	!appStricmp(TempStr,TEXT("1"));
		return 1;
	}
	else return 0;
	unguard;
}

// A GUID as 32 hexadecimal digits.
CORE_API UBOOL Parse( const TCHAR* Stream, const TCHAR* Match, class FGuid& Guid )
{
	guard(ParseGUID);
	TCHAR Temp[256];
	if( !Parse( Stream, Match, Temp, ARRAY_COUNT(Temp) ) )
		return 0;
	Guid.A = Guid.B = Guid.C = Guid.D = 0;
	if( appStrlen(Temp)==32 )
	{
		TCHAR* End;
		Guid.D = appStrtoi( Temp+24, &End, 16 ); Temp[24]=0;
		Guid.C = appStrtoi( Temp+16, &End, 16 ); Temp[16]=0;
		Guid.B = appStrtoi( Temp+8,  &End, 16 ); Temp[8 ]=0;
		Guid.A = appStrtoi( Temp+0,  &End, 16 ); Temp[0 ]=0;
	}
	return 1;
	unguard;
}

// Takes Match off the front of Stream if it is there as a whole word.
CORE_API UBOOL ParseCommand( const TCHAR** Stream, const TCHAR* Match )
{
	guard(ParseCommand);
	while( (**Stream==' ')||(**Stream==9) )
		(*Stream)++;
	if( appStrnicmp(*Stream,Match,appStrlen(Match))==0 )
	{
		*Stream += appStrlen(Match);
		if( !appIsAlnum(**Stream) )
		{
			while ((**Stream==' ')||(**Stream==9)) (*Stream)++;
			return 1;
		}
		else
		{
			*Stream -= appStrlen(Match);
			return 0;
		}
	}
	else return 0;
	unguard;
}

// Skips white space and ;-comments.
CORE_API void ParseNext( const TCHAR** Stream )
{
	guard(ParseNext);
	SkipJunk:
	while( **Stream==' ' || **Stream==9 || **Stream==13 || **Stream==10 )
		++*Stream;
	if( **Stream==';' )
	{
		while( **Stream!=0 && **Stream!=10 && **Stream!=13 )
			++*Stream;
		goto SkipJunk;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Tokens and lines.
-----------------------------------------------------------------------------*/

// One word or quoted string, with backslash escapes inside quotes when
// UseEscape is set. Returns whether anything was read.
CORE_API UBOOL ParseToken( const TCHAR*& Str, TCHAR* Result, INT MaxLen, UBOOL UseEscape )
{
	guard(ParseToken);
	INT Len=0;

	while( *Str==' ' || *Str==9 )
		Str++;
	if( *Str == '\x22' )
	{
		Str++;
		while( *Str && *Str!='\x22' && (Len+1)<MaxLen )
		{
			TCHAR c = *Str++;
			if( c=='\\' && UseEscape )
			{
				c = *Str++;
				if( !c )
					break;
			}
			if( (Len+1)<MaxLen )
				Result[Len++] = c;
		}
		if( *Str=='\x22' )
			Str++;
	}
	else
	{
		for( ; *Str && *Str!=' ' && *Str!=9; Str++ )
			if( (Len+1)<MaxLen )
				Result[Len++] = *Str;
	}
	Result[Len]=0;
	return Len!=0;
	unguard;
}

// One field of a tab-separated line. Quotes around the field are dropped (a
// doubled quote inside stays), and the Windows em dash and ellipsis become
// plain characters.
CORE_API UBOOL ParseTabDelimitedToken( const TCHAR*& Str, TCHAR* Result, INT MaxLen, UBOOL UseEscape )
{
	guard(ParseTabDelimitedToken);
	INT Len=0;
	for( INT i=0; *Str && *Str!=9 && Len<MaxLen; Str++, i++ )
	{
		if( *Str=='\x22' && (i==0 || Str[1]==9 || Str[1]==0 || (Str[1]=='\x22' && Str[2]!='\x22')) )
			continue;
		INT Ch = *Str;
		if( Ch=='\x97' )
			Result[Len++] = '-';
		else if( Ch=='\x85' )
		{
			if( Len<MaxLen-3 )
			{
				Result[Len++] = '.';
				Result[Len++] = '.';
				Result[Len++] = '.';
			}
		}
		else Result[Len++] = *Str;
	}
	if( *Str==9 )
		Str++;
	Result[Len]=0;
	return Len!=0;
	unguard;
}

CORE_API UBOOL ParseToken( const TCHAR*& Str, FString& Arg, UBOOL UseEscape )
{
	TCHAR Buffer[1024];
	if( ParseToken( Str, Buffer, ARRAY_COUNT(Buffer), UseEscape ) )
	{
		Arg = Buffer;
		return 1;
	}
	return 0;
}

CORE_API FString ParseToken( const TCHAR*& Str, UBOOL UseEscape )
{
	TCHAR Buffer[1024];
	if( ParseToken( Str, Buffer, ARRAY_COUNT(Buffer), UseEscape ) )
		return Buffer;
	else
		return TEXT("");
}

// One line, up to a line break. Unless Exact, a | ends the command early
// and // starts a comment that is skipped.
CORE_API UBOOL ParseLine( const TCHAR** Stream, TCHAR* Result, INT MaxLen, UBOOL Exact )
{
	guard(ParseLine);
	UBOOL GotStream=0;
	UBOOL IsQuoted=0;
	UBOOL Ignore=0;

	*Result=0;
	while( **Stream!=0 && **Stream!=10 && **Stream!=13 && --MaxLen>0 )
	{
		if( !IsQuoted && !Exact && (*Stream)[0]=='/' && (*Stream)[1]=='/' )
			Ignore = 1;
		if( !IsQuoted && !Exact && **Stream=='|' )
			break;
		IsQuoted = IsQuoted ^ (**Stream==34);
		GotStream=1;
		if( !Ignore )
			*(Result++) = *((*Stream)++);
		else
			(*Stream)++;
	}
	if( Exact )
	{
		// One line break.
		if( **Stream == 13 )
			(*Stream)++;
		if( **Stream == 10 )
			(*Stream)++;
	}
	else
	{
		// Every line break and separator.
		while( **Stream==10 || **Stream==13 || **Stream=='|' )
			(*Stream)++;
	}
	*Result=0;
	return **Stream!=0 || GotStream;
	unguard;
}

CORE_API UBOOL ParseLine( const TCHAR** Stream, FString& Result, UBOOL Exact )
{
	guard(ParseLine);
	TCHAR Temp[4096]=TEXT("");
	UBOOL Success = ParseLine( Stream, Temp, ARRAY_COUNT(Temp), Exact );
	Result = Temp;
	return Success;
	unguard;
}

/*-----------------------------------------------------------------------------
	Substitution.
-----------------------------------------------------------------------------*/

// Replaces each %Name% in Src with Map's value for Name; unknown names stay.
CORE_API FString appFormat( FString Src, const TMultiMap<FString,FString>& Map )
{
	guard(appFormat);
	FString Result;
	for( INT Toggle=0; ; Toggle^=1 )
	{
		INT Pos=Src.InStr(TEXT("%")), NewPos=Pos>=0 ? Pos : Src.Len();
		FString Str = Src.Left( NewPos );
		if( Toggle )
		{
			const FString* Ptr = Map.Find( Str );
			if( Ptr )
				Result += *Ptr;
			else if( NewPos!=Src.Len() )
				Result += US + TEXT("%") + Str + TEXT("%");
			else
				Result += US + TEXT("%") + Str;
		}
		else Result += Str;
		Src = Src.Mid( NewPos+1 );
		if( Pos<0 )
			break;
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Localization.
-----------------------------------------------------------------------------*/

// Looks Key up in Section of Package's file for the language (falling back
// to "int"); a missing key gives a visible placeholder unless Optional.
CORE_API const TCHAR* Localize( const TCHAR* Section, const TCHAR* Key, const TCHAR* Package, const TCHAR* LangExt, UBOOL Optional )
{
	guard(Localize);
	TCHAR* Result = appStaticString1024();
	if( !GIsStarted || !GConfig )
	{
		appStrcpy( Result, Key );
		return Result;
	}
	TCHAR Filename[256];
	LangExt = LangExt ? LangExt : UObject::GetLanguage();
TryAgain:
	appSprintf( Filename, TEXT("%s.%s"), Package, LangExt );
	if( !GConfig->GetString( Section, Key, Result, 1024, Filename ) )
	{
		if( appStricmp(LangExt,TEXT("int"))!=0 )
		{
			LangExt = TEXT("int");
			goto TryAgain;
		}
		if( const TCHAR* Builtin = FBuiltinLocalization::Find( Package, Section, Key ) )
		{
			appStrncpy( Result, Builtin, 1024 );
		}
		else if( !Optional )
		{
			debugf( NAME_Localization, TEXT("No localization: %s.%s.%s (%s)"), Package, Section, Key, LangExt );
			appSprintf( Result, TEXT("<?%s?%s.%s.%s?>"), LangExt, Package, Section, Key );
		}
	}
	return Result;
	unguard;
}

// The built-in text, newest first. Static objects add to it before main.
static FBuiltinLocalization* GBuiltinLocalization = NULL;

FBuiltinLocalization::FBuiltinLocalization( const TCHAR* InPackage, const TCHAR* InSection, const TCHAR* InKey, const TCHAR* InValue )
:	Package( InPackage )
,	Section( InSection )
,	Key( InKey )
,	Value( InValue )
,	Next( GBuiltinLocalization )
{
	GBuiltinLocalization = this;
}

const TCHAR* FBuiltinLocalization::Find( const TCHAR* Package, const TCHAR* Section, const TCHAR* Key )
{
	for( FBuiltinLocalization* It=GBuiltinLocalization; It; It=It->Next )
		if( appStricmp(It->Package,Package)==0 && appStricmp(It->Section,Section)==0 && appStricmp(It->Key,Key)==0 )
			return It->Value;
	return NULL;
}

CORE_API const TCHAR* LocalizeError( const TCHAR* Key, const TCHAR* Package, const TCHAR* LangExt )
{
	return Localize( TEXT("Errors"), Key, Package, LangExt );
}

CORE_API const TCHAR* LocalizeProgress( const TCHAR* Key, const TCHAR* Package, const TCHAR* LangExt )
{
	return Localize( TEXT("Progress"), Key, Package, LangExt );
}

CORE_API const TCHAR* LocalizeQuery( const TCHAR* Key, const TCHAR* Package, const TCHAR* LangExt )
{
	return Localize( TEXT("Query"), Key, Package, LangExt );
}

CORE_API const TCHAR* LocalizeGeneral( const TCHAR* Key, const TCHAR* Package, const TCHAR* LangExt )
{
	return Localize( TEXT("General"), Key, Package, LangExt );
}

/*-----------------------------------------------------------------------------
	Whole files.
-----------------------------------------------------------------------------*/

// Opening a file for appending touches its time stamp.
CORE_API UBOOL appUpdateFileModTime( TCHAR* Filename )
{
	guard(appUpdateFileModTime);
	FArchive* Ar = GFileManager->CreateFileWriter(Filename,FILEWRITE_Append,GNull);
	if( Ar )
	{
		delete Ar;
		return 1;
	}
	return 0;
	unguard;
}

CORE_API UBOOL appLoadFileToArray( TArray<BYTE>& Result, const TCHAR* Filename, FFileManager* FileManager )
{
	guard(appLoadFileToArray);
	FArchive* Reader = FileManager->CreateFileReader( Filename );
	if( !Reader )
		return 0;
	Result.Empty();
	Result.Add( Reader->TotalSize() );
	Reader->Serialize( &Result(0), Result.Num() );
	UBOOL Success = Reader->Close();
	delete Reader;
	return Success;
	unguard;
}

// Reads a text file in either Unicode byte order or ANSI. Unicode characters
// outside Latin-1 become 127.
CORE_API UBOOL appLoadFileToString( FString& Result, const TCHAR* Filename, FFileManager* FileManager )
{
	guard(appLoadFileToString);
	FArchive* Reader = FileManager->CreateFileReader( Filename );
	if( !Reader )
		return 0;
	INT Size = Reader->TotalSize();
	TArray<ANSICHAR> Ch( Size+2 );
	Reader->Serialize( &Ch(0), Size );
	UBOOL Success = Reader->Close();
	delete Reader;
	Ch( Size+0 )=0;
	Ch( Size+1 )=0;
	TArray<TCHAR>& ResultArray = Result.GetCharArray();
	ResultArray.Empty();
	if( Size>=2 && !(Size&1) && (BYTE)Ch(0)==0xff && (BYTE)Ch(1)==0xfe )
	{
		// Little-endian Unicode.
		ResultArray.Add( Size/sizeof(TCHAR) );
		for( INT i=0; i<ResultArray.Num()-1; i++ )
			ResultArray( i ) = FromUnicode( (_WORD)(ANSICHARU)Ch(i*2+2) + (_WORD)(ANSICHARU)Ch(i*2+3)*256 );
	}
	else if( Size>=2 && !(Size&1) && (BYTE)Ch(0)==0xfe && (BYTE)Ch(1)==0xff )
	{
		// Big-endian Unicode.
		ResultArray.Add( Size/sizeof(TCHAR) );
		for( INT i=0; i<ResultArray.Num()-1; i++ )
			ResultArray( i ) = FromUnicode( (_WORD)(ANSICHARU)Ch(i*2+3) + (_WORD)(ANSICHARU)Ch(i*2+2)*256 );
	}
	else
	{
		// ANSI.
		ResultArray.Add( Size+1 );
		for( INT i=0; i<ResultArray.Num()-1; i++ )
			ResultArray( i ) = FromAnsi( Ch(i) );
	}
	ResultArray.Last() = 0;
	return Success;
	unguard;
}

CORE_API UBOOL appSaveArrayToFile( const TArray<BYTE>& Array, const TCHAR* Filename, FFileManager* FileManager )
{
	guard(appSaveArrayToFile);
	FArchive* Ar = FileManager->CreateFileWriter( Filename );
	if( !Ar )
		return 0;
	Ar->Serialize( const_cast<BYTE*>(&Array(0)), Array.Num() );
	delete Ar;
	return 1;
	unguard;
}

// Writes the string as ANSI text.
CORE_API UBOOL appSaveStringToFile( const FString& String, const TCHAR* Filename, FFileManager* FileManager )
{
	guard(appSaveStringToFile);
	if( !String.Len() )
		return 0;
	FArchive* Ar = FileManager->CreateFileWriter( Filename );
	if( !Ar )
		return 0;
	Ar->Serialize( const_cast<TCHAR*>(*String), String.Len() );
	delete Ar;
	return 1;
	unguard;
}

/*-----------------------------------------------------------------------------
	Finding packages.
-----------------------------------------------------------------------------*/

// Finds the file of a package: as given, then along GSys->Paths (and the
// cache when a Guid is given), first on disk and then on the CD, trying the
// language-specific name first. Last comes a case-insensitive search.
UBOOL appFindPackageFile( const TCHAR* In, const FGuid* Guid, TCHAR* Out )
{
	guard(appFindPackageFile);
	TCHAR Temp[256];

	// Libraries are never packages.
	if( appStrlen(In)>appStrlen(DLLEXT) && appStricmp( In + appStrlen(In)-appStrlen(DLLEXT), DLLEXT )==0 )
		return 0;

	UBOOL International = (appStricmp(UObject::GetLanguage(),TEXT("int"))!=0);

	// The name as it stands, if it has an extension. A name without one is
	// never a package's file, and on Linux, "DS9" is the executable's.
	const TCHAR* Name = In;
	for( const TCHAR* c=In; *c; c++ )
		if( *c=='\\' || *c=='/' )
			Name = c+1;
	UBOOL HasExt = appStrchr( Name, '.' )!=NULL;
	appStrcpy( Out, In );
	if( HasExt && GFileManager->FileSize( Out ) >= 0 )
		return 1;

	// Each path.
	for( INT i=0; i<GSys->Paths.Num()+(Guid!=NULL); i++ )
	{
		for( INT j=0; j<International+1; j++ )
		{
			const TCHAR* Ext;
			*Temp = 0;
			if( i<GSys->Paths.Num() )
			{
				appStrcat( Temp, *GSys->Paths(i) );
				TCHAR* Ext2 = appStrstr(Temp,TEXT("*"));
				if( Ext2 )
					*Ext2++ = 0;
				Ext = Ext2;
				appStrcpy( Out, Temp );
				appStrcat( Out, In );
			}
			else
			{
				appStrcat( Temp, *GSys->CachePath );
				appStrcat( Temp, PATH_SEPARATOR );
				Ext = *GSys->CacheExt;
				appStrcpy( Out, Temp );
				appStrcat( Out, Guid->String() );
			}

			UBOOL Found = HasExt && GFileManager->FileSize(Out)>=0;
			if( !Found && Ext )
			{
				appStrcat( Out, TEXT(".") );
				if( International-j )
				{
					appStrcat( Out, UObject::GetLanguage() );
					appStrcat( Out, TEXT("_") );
				}
				appStrcat( Out, Ext+1 );
				Found = (GFileManager->FileSize( Out )>=0);
			}
			if( Found )
			{
				if( i==GSys->Paths.Num() )
					appUpdateFileModTime( Out );
				return 1;
			}
		}
	}

	// The same places again, ignoring case.
	for( INT i=0; i<GSys->Paths.Num()+(Guid!=NULL); i++ )
	{
		const TCHAR* Ext;
		*Temp = 0;
		if( i<GSys->Paths.Num() )
		{
			appStrcat( Temp, *GSys->Paths(i) );
			TCHAR* Ext2 = appStrstr(Temp,TEXT("*"));
			if( Ext2 )
				*Ext2++ = 0;
			Ext = Ext2;
			appStrcpy( Out, Temp );
			appStrcat( Out, In );
		}
		else
		{
			appStrcat( Temp, *GSys->CachePath );
			appStrcat( Temp, PATH_SEPARATOR );
			Ext = *GSys->CacheExt;
			appStrcpy( Out, Temp );
			appStrcat( Out, Guid->String() );
		}

		// Every file in that directory with the extension.
		TCHAR Spec[256];
		*Spec = 0;
		TArray<FString> Files;
		appStrcpy( Spec, Temp );
		appStrcat( Spec, TEXT("*") );
		if( Ext )
			appStrcat( Spec, Ext );
		Files = GFileManager->FindFiles( Spec, 1, 0 );

		UBOOL Found = 0;
		TCHAR InExt[256];
		*InExt = 0;
		if( Ext )
		{
			appStrcpy( InExt, In );
			appStrcat( InExt, Ext );
		}
		for( INT j=0; Files.IsValidIndex(j); j++ )
		{
			if( (appStricmp( *(Files(j)), In )==0) ||
				(appStricmp( *(Files(j)), InExt)==0) )
			{
				appStrcpy( Out, Temp );
				appStrcat( Out, *(Files(j)));
				Found = (GFileManager->FileSize( Out )>=0);
			}
		}
		if( Found )
		{
			debugf( TEXT("Case-insensitive search: %s -> %s"), In, Out );
			if( i==GSys->Paths.Num() )
				appUpdateFileModTime( Out );
			return 1;
		}
	}
	return 0;
	unguard;
}

// The first free Path####.tmp name.
CORE_API void appCreateTempFilename( const TCHAR* Path, TCHAR* Result256 )
{
	guard(appCreateTempFilename);
	static INT i=0;
	do
		appSprintf( Result256, TEXT("%s%04X.tmp"), Path, i++ );
	while( GFileManager->FileSize(Result256)>0 );
	unguard;
}

/*-----------------------------------------------------------------------------
	Start-up and shut-down.
-----------------------------------------------------------------------------*/

static TCHAR GCmdLine[1024]=TEXT("");

// The command line without the program name.
CORE_API const TCHAR* appCmdLine()
{
	return GCmdLine;
}

// This build: its version, as git describes it (cmake/version.cmake), its
// platform and its compiler, for the log.
extern const char GDefiantVersion[];
#if _WIN32
	#define DEFIANT_PLATFORM TEXT("64-bit Windows")
#else
	#define DEFIANT_PLATFORM TEXT("64-bit Linux")
#endif
#if defined(__clang__)
	#define DEFIANT_COMPILER TEXT("Clang ") TEXT(__clang_version__)
#elif defined(__GNUC__)
	#define DEFIANT_COMPILER TEXT("GCC ") TEXT(__VERSION__)
#elif defined(_MSC_VER)
	#define DEFIANT_STR2(x) #x
	#define DEFIANT_STR(x) DEFIANT_STR2(x)
	#define DEFIANT_COMPILER TEXT("MSVC ") TEXT(DEFIANT_STR(_MSC_FULL_VER))
#else
	#define DEFIANT_COMPILER TEXT("an unknown compiler")
#endif

// Brings Core up: tables, globals, memory, names, the ini files, the
// configuration and the object system.
CORE_API void appInit( const TCHAR* InPackage, const TCHAR* InCmdLine, FMalloc* InMalloc, FOutputDevice* InLog, FOutputDeviceError* InError, FFeedbackContext* InWarn, FFileManager* InFileManager, FConfigCache*(*ConfigFactory)(), UBOOL RequireConfig )
{
	guard(appInit);

	// The CRC table.
	for( DWORD iCRC=0; iCRC<256; iCRC++ )
		for( DWORD c=iCRC<<24, j=8; j!=0; j-- )
			GCRCTable[iCRC] = c = c & 0x80000000 ? (c << 1) ^ CRC32_POLY : (c << 1);

	// The base-two logarithms.
	{for( INT i=0,e=-1,c=0; i<=256; i++ )
	{
		GLogs[i] = e+1;
		if( !i || ++c>=(1<<e) )
			c=0, e++;
	}}

	// Drop the program name, quoted or not.
	if( *InCmdLine=='\x22' )
	{
		InCmdLine++;
		while( *InCmdLine && *InCmdLine!='\x22' )
			InCmdLine++;
		if( *InCmdLine )
			InCmdLine++;
	}
	while( *InCmdLine && *InCmdLine!=' ' )
		InCmdLine++;
	if( *InCmdLine )
		InCmdLine++;
	appStrcpy( GCmdLine, InCmdLine );

	// What a fault reports if the crash handler has nothing better.
	appStrcpy( GErrorHist, TEXT("General protection fault!") );

	GLog         = InLog;
	GError       = InError;
	GWarn        = InWarn;
	GFileManager = InFileManager;
	// The launcher may have started the allocator already, for what runs
	// before this (the installer).
	if( GMalloc!=InMalloc )
	{
		GMalloc = InMalloc;
		GMalloc->Init();
	}
	FName::StaticInit();
	appPlatformPreInit();
	GFileManager->SetDefaultDirectory( appBaseDir() );

	debugf( NAME_Init, TEXT("Build: %i"), ENGINE_BUILD );
	debugf( NAME_Init, TEXT("Version: %i"), ENGINE_VERSION );
	debugf( NAME_Init, TEXT("Compiled: %s %s"), TEXT("Nov  6 2000"), TEXT("12:41:50") );
	debugf( NAME_Init, TEXT("Defiant: %s, %s, built with %s"), ANSI_TO_TCHAR(GDefiantVersion), DEFIANT_PLATFORM, DEFIANT_COMPILER );
	debugf( NAME_Init, TEXT("Command line: %s"), appCmdLine() );
	debugf( NAME_Init, TEXT("Base directory: %s"), appBaseDir() );
	debugf( NAME_Init, TEXT("Character set: %s"), sizeof(TCHAR)==1 ? TEXT("ANSI") : TEXT("Unicode") );

	GIsStrict = ParseParam( appCmdLine(), TEXT("STRICT") );

	// The game's ini, made from Default.ini when missing.
	TCHAR GIni[256]=TEXT("");
	if( !Parse( appCmdLine(), TEXT("INI="), GIni, 256 ) )
		appSprintf( GIni, TEXT("%s.ini"), InPackage );
	if( GFileManager->FileSize(GIni)<0 && RequireConfig )
	{
		FString S;
		if( !appLoadFileToString( S, TEXT("Default.ini"), GFileManager ) )
			appErrorf( LocalizeError(TEXT("MisingIni")), TEXT("Default.ini") );
		appSaveStringToFile( S, GIni );
	}

	// The user's ini, made from DefUser.ini when missing.
	TCHAR GUserIni[256]=TEXT("");
	if( !Parse( appCmdLine(), TEXT("USERINI="), GUserIni, 256 ) )
		appStrcpy( GUserIni, TEXT("User.ini") );
	if( GFileManager->FileSize(GUserIni)<0 && RequireConfig )
	{
		FString S;
		if( !appLoadFileToString( S, TEXT("DefUser.ini"), GFileManager ) )
			appErrorf( LocalizeError(TEXT("MisingIni")), TEXT("DefUser.ini") );
		appSaveStringToFile( S, GUserIni );
	}

	GConfig = ConfigFactory();
	GConfig->Init( GIni, GUserIni, RequireConfig );

	TCHAR Temp[256];
	if( GConfig->GetString( TEXT("Engine.Engine"), TEXT("Language"), Temp, ARRAY_COUNT(Temp) ) )
		UObject::SetLanguage( Temp );

	UObject::StaticInit();
	GMem.Init( 65536 );
	appPlatformInit();
	unguard;
}

// The orderly first half of shutting down.
CORE_API void appPreExit()
{
	guard(appPreExit);
	debugf( NAME_Exit, TEXT("appPreExit") );
	appPlatformPreExit();
	GMem.Exit();
	UObject::StaticExit();
	unguard;
}

// The last of shutting down; runs on every exit, errors included.
CORE_API void appExit()
{
	guard(appExit);
	debugf( NAME_Exit, TEXT("appExit") );
	appPlatformExit();
	if( GConfig )
	{
		GConfig->Exit();
		delete GConfig;
		GConfig = NULL;
	}
	FName::StaticExit();
	if( !GIsCriticalError )
		GMalloc->DumpAllocs();
	unguard;
}

/*-----------------------------------------------------------------------------
	Character sets. TCHAR is ANSI in this build.
-----------------------------------------------------------------------------*/

CORE_API const ANSICHAR* appToAnsi( const TCHAR* Str )
{
	return Str;
}

CORE_API const UNICHAR* appToUnicode( const TCHAR* Str )
{
	guard(appToUnicode);
	if( !Str )
		return NULL;
	static UNICHAR UCh[1024];
	INT Count;
	for( Count=0; Count<ARRAY_COUNT(UCh)-1 && Str[Count]; Count++ )
		UCh[Count] = ToUnicode( Str[Count] );
	UCh[Count] = 0;
	return UCh;
	unguard;
}

CORE_API const TCHAR* appFromAnsi( const ANSICHAR* ACh )
{
	return ACh;
}

CORE_API const TCHAR* appFromUnicode( const UNICHAR* UCh )
{
	guard(appFromUnicode);
	if( !UCh )
		return NULL;
	TCHAR* Ch = appStaticString1024();
	INT Count;
	for( Count=0; Count<1024-1 && UCh[Count]; Count++ )
		Ch[Count] = FromUnicode( UCh[Count] );
	Ch[Count] = 0;
	return Ch;
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
