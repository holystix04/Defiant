/*=============================================================================
	UnUtf8.cpp: the game's text (Windows-1252) to UTF-8 and back, at the
	boundary with the operating system (PLAN.md M17).
=============================================================================*/

#include "CorePrivate.h"

// The characters of 0x80-0x9F, where Windows-1252 differs from Latin-1.
// 0 where 1252 has none.
static const _WORD GCp1252High[32] =
{
	0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
	0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

// The code point of a 1252 character.
static DWORD CodePointOf( BYTE Ch )
{
	if( Ch>=0x80 && Ch<0xA0 )
		return GCp1252High[Ch-0x80] ? GCp1252High[Ch-0x80] : '?';
	return Ch;
}

// The 1252 character of a code point, or '?'.
static BYTE CharacterOf( DWORD CodePoint )
{
	if( CodePoint<0x80 || (CodePoint>=0xA0 && CodePoint<0x100) )
		return (BYTE)CodePoint;
	for( INT i=0; i<32; i++ )
		if( GCp1252High[i] && GCp1252High[i]==CodePoint )
			return (BYTE)(0x80+i);
	return '?';
}

CORE_API char* appToUtf8( const TCHAR* In, char* Out, INT OutSize )
{
	INT Length = 0;
	for( ; *In; In++ )
	{
		DWORD C = CodePointOf( (BYTE)*In );
		char Bytes[3];
		INT Count;
		if( C<0x80 )
		{
			Bytes[0] = (char)C;
			Count    = 1;
		}
		else if( C<0x800 )
		{
			Bytes[0] = (char)(0xC0 | (C>>6));
			Bytes[1] = (char)(0x80 | (C&0x3F));
			Count    = 2;
		}
		else
		{
			Bytes[0] = (char)(0xE0 | (C>>12));
			Bytes[1] = (char)(0x80 | ((C>>6)&0x3F));
			Bytes[2] = (char)(0x80 | (C&0x3F));
			Count    = 3;
		}
		if( Length+Count>=OutSize )
			break;
		for( INT i=0; i<Count; i++ )
			Out[Length++] = Bytes[i];
	}
	if( OutSize>0 )
		Out[Length] = 0;
	return Out;
}

CORE_API TCHAR* appFromUtf8( const char* In, TCHAR* Out, INT OutSize )
{
	INT Length = 0;
	const BYTE* S = (const BYTE*)In;
	while( *S && Length+1<OutSize )
	{
		// One code point; a malformed sequence counts as one character.
		DWORD C;
		INT Extra;
		if     ( *S<0x80 )			{ C = *S;      Extra = 0; }
		else if( (*S&0xE0)==0xC0 )	{ C = *S&0x1F; Extra = 1; }
		else if( (*S&0xF0)==0xE0 )	{ C = *S&0x0F; Extra = 2; }
		else if( (*S&0xF8)==0xF0 )	{ C = *S&0x07; Extra = 3; }
		else						{ C = '?';     Extra = 0; }
		S++;
		for( ; Extra>0 && (*S&0xC0)==0x80; Extra-- )
			C = (C<<6) | (*S++ & 0x3F);
		if( Extra )
			C = '?';
		Out[Length++] = (TCHAR)CharacterOf( C );
	}
	if( OutSize>0 )
		Out[Length] = 0;
	return Out;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
