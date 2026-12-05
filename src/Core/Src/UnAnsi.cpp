/*=============================================================================
	UnAnsi.cpp: Core's wrappers around the C runtime (strings, memory, maths).

	The 8-bit build: TCHAR is char, so these map straight onto the ANSI
	C library.
=============================================================================*/

#include <time.h>
#include <stdio.h>
#include <stdarg.h>
#include <float.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	Time.
-----------------------------------------------------------------------------*/

CORE_API const TCHAR* appTimestamp()
{
	guard(appTimestamp);
	static TCHAR Result[1024];
	*Result = 0;
	// "MM/DD/YY HH:MM:SS", as Windows' _strdate and _strtime gave it.
	ANSICHAR Temp[1024]="";
	time_t Now = time( NULL );
	strftime( Temp, sizeof(Temp), "%m/%d/%y %H:%M:%S", localtime( &Now ) );
	appStrcpy( Result, appFromAnsi(Temp) );
	return Result;
	unguard;
}

// The offset of local time from GMT, in hours, as a string.
CORE_API FString appGetGMTRef()
{
	guard(appGetGMTRef);
	TCHAR* Result = appStaticString1024();
	time_t CurrentTime;
	time( &CurrentTime );
	FLOAT Hours = (CurrentTime - mktime(gmtime(&CurrentTime))) / 3600;
	appSprintf( Result, Hours>0 ? TEXT("+%1.1f") : TEXT("%1.1f"), Hours );
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	Maths.
-----------------------------------------------------------------------------*/

CORE_API DOUBLE appExp( DOUBLE Value )
{
	return exp(Value);
}

CORE_API DOUBLE appLoge( DOUBLE Value )
{
	return log(Value);
}

CORE_API DOUBLE appFmod( DOUBLE Y, DOUBLE X )
{
	return fmod(Y,X);
}

CORE_API DOUBLE appSin( DOUBLE Value )
{
	return sin(Value);
}

CORE_API DOUBLE appCos( DOUBLE Value )
{
	return cos(Value);
}

CORE_API DOUBLE appTan( DOUBLE Value )
{
	return tan(Value);
}

CORE_API DOUBLE appAtan( DOUBLE Value )
{
	return atan(Value);
}

CORE_API DOUBLE appAtan2( DOUBLE Y, DOUBLE X )
{
	return atan2(Y,X);
}

CORE_API DOUBLE appSqrt( DOUBLE Value )
{
	return sqrt(Value);
}

CORE_API DOUBLE appPow( DOUBLE A, DOUBLE B )
{
	return pow(A,B);
}

CORE_API UBOOL appIsNan( DOUBLE A )
{
	return isnan(A);
}

//
// Random numbers: the generator of Microsoft's C runtime, which the game
// was built with, on every platform, so that a seed gives the same numbers
// everywhere (the tests' replays depend on it). Its state is a 32-bit
// number; each call steps it by a linear congruence and returns 15 bits of
// it, 0 to RAND_MAX.
//
static DWORD GRandSeed = 1;
enum {APP_RAND_MAX = 0x7fff};

CORE_API void appSRand( DWORD Seed )
{
	GRandSeed = Seed;
}

CORE_API INT appRand()
{
	GRandSeed = GRandSeed*214013 + 2531011;
	return (GRandSeed >> 16) & APP_RAND_MAX;
}

CORE_API FLOAT appFrand()
{
	return appRand() / (FLOAT)APP_RAND_MAX;
}

CORE_API INT appCeil( FLOAT Value )
{
	return (INT)ceil(Value);
}

/*-----------------------------------------------------------------------------
	Memory.
-----------------------------------------------------------------------------*/

CORE_API INT appMemcmp( const void* Buf1, const void* Buf2, INT Count )
{
	return memcmp( Buf1, Buf2, Count );
}

CORE_API UBOOL appMemIsZero( const void* V, int Count )
{
	BYTE* B = (BYTE*)V;
	while( Count-- > 0 )
		if( *B++ != 0 )
			return 0;
	return 1;
}

CORE_API void* appMemmove( void* Dest, const void* Src, INT Count )
{
	return memmove( Dest, Src, Count );
}

CORE_API void appMemset( void* Dest, INT C, INT Count )
{
	memset( Dest, C, Count );
}

/*-----------------------------------------------------------------------------
	Strings.
-----------------------------------------------------------------------------*/

// Copies at most MaxLen characters, the terminator included. (The guard
// costs nothing here, but it keeps callers from inlining it.)
CORE_API TCHAR* appStrncpy( TCHAR* Dest, const TCHAR* Src, INT MaxLen )
{
	guard(appStrncpy);
	strncpy( Dest, Src, MaxLen );
	Dest[MaxLen-1]=0;
	return Dest;
	unguard;
}

// Appends Src while the whole string stays under MaxLen characters.
CORE_API TCHAR* appStrncat( TCHAR* Dest, const TCHAR* Src, INT MaxLen )
{
	guard(appStrncat);
	INT Len = appStrlen(Dest);
	TCHAR* NewDest = Dest + Len;
	if( (MaxLen-=Len) > 0 )
	{
		appStrncpy( NewDest, Src, MaxLen );
		NewDest[MaxLen-1] = 0;
	}
	return Dest;
	unguard;
}

CORE_API INT appSprintf( TCHAR* Dest, const TCHAR* Fmt, ... )
{
	va_list ArgPtr;
	va_start( ArgPtr, Fmt );
	INT Result = appGetVarArgs( Dest, 1024, Fmt, ArgPtr );
	va_end( ArgPtr );
	return Result;
}

// Formats into Dest, which holds Count characters. As Windows' _vsnprintf
// did, it returns -1 if the text didn't fit; the part that fit is kept, and
// always ends in a 0.
CORE_API INT appGetVarArgs( TCHAR* Dest, INT Count, const TCHAR* Fmt, va_list ArgPtr )
{
	INT Result = vsnprintf( Dest, Count, Fmt, ArgPtr );
	return Result>=Count ? -1 : Result;
}

CORE_API INT appStrlen( const TCHAR* String )
{
	return (INT)strlen( String );
}

CORE_API TCHAR* appStrstr( const TCHAR* String, const TCHAR* Find )
{
	return (TCHAR*)strstr( String, Find );
}

CORE_API TCHAR* appStrchr( const TCHAR* String, INT c )
{
	return (TCHAR*)strchr( String, c );
}

CORE_API TCHAR* appStrcat( TCHAR* Dest, const TCHAR* Src )
{
	return strcat( Dest, Src );
}

CORE_API INT appStrcmp( const TCHAR* String1, const TCHAR* String2 )
{
	return strcmp( String1, String2 );
}

CORE_API INT appStricmp( const TCHAR* String1, const TCHAR* String2 )
{
	// Letters compare as lower case, as Windows' _stricmp compared them in
	// the "C" locale: only A to Z, whatever the system's locale.
	for( ; ; String1++, String2++ )
	{
		INT A = (BYTE)*String1, B = (BYTE)*String2;
		if( A>='A' && A<='Z' ) A += 'a'-'A';
		if( B>='A' && B<='Z' ) B += 'a'-'A';
		if( A!=B || !A )
			return A-B;
	}
}

CORE_API TCHAR* appStrcpy( TCHAR* Dest, const TCHAR* Src )
{
	return strcpy( Dest, Src );
}

CORE_API TCHAR* appStrupr( TCHAR* String )
{
	// Only a to z, as Windows' _strupr in the "C" locale.
	for( TCHAR* c=String; *c; c++ )
		if( *c>='a' && *c<='z' )
			*c += 'A'-'a';
	return String;
}

CORE_API INT appAtoi( const TCHAR* Str )
{
	return atoi( Str );
}

CORE_API FLOAT appAtof( const TCHAR* Str )
{
	return atof( appToAnsi(Str) );
}

CORE_API INT appStrtoi( const TCHAR* Start, TCHAR** End, INT Base )
{
	return strtoul( Start, End, Base );
}

CORE_API INT appStrncmp( const TCHAR* A, const TCHAR* B, INT Count )
{
	return strncmp( A, B, Count );
}

CORE_API INT appStrnicmp( const TCHAR* A, const TCHAR* B, INT Count )
{
	// As appStricmp, for at most Count characters.
	for( ; Count>0; A++, B++, Count-- )
	{
		INT a = (BYTE)*A, b = (BYTE)*B;
		if( a>='A' && a<='Z' ) a += 'a'-'A';
		if( b>='A' && b<='Z' ) b += 'a'-'A';
		if( a!=b || !a )
			return a-b;
	}
	return 0;
}

/*-----------------------------------------------------------------------------
	Sorting.
-----------------------------------------------------------------------------*/

// The C runtime's qsort is free to leave elements that compare equal in any
// order, and the runtimes differ: glibc's merge sort keeps them as they came,
// while the Windows runtimes the game was written against reorder them. The
// game notices. MultiLineCheck sorts its hits by time, and the first one
// wins a trace, so a mover hit at the same time as the level is the trace's
// result on Windows and not on Linux. Core therefore sorts on its own, the
// way the Windows runtimes do, so equal elements end up in the same order on
// every platform (PLAN.md M62).

static void SwapElements( BYTE* A, BYTE* B, INT Width )
{
	if( A != B )
		for( INT i=0; i<Width; i++ )
			Exchange( A[i], B[i] );
}

// Up to this many elements are sorted by selection.
enum {SELECTION_SORT_MAX=8};

// Moves the greatest element to the end, then the next greatest before it,
// and so on. Of several equal greatest elements, the first is the one moved.
static void SelectionSort( BYTE* Lo, BYTE* Hi, INT Width, QSORT_COMPARE Compare )
{
	for( ; Hi>Lo; Hi-=Width )
	{
		BYTE* Max = Lo;
		for( BYTE* P=Lo+Width; P<=Hi; P+=Width )
			if( Compare( P, Max ) > 0 )
				Max = P;
		SwapElements( Max, Hi, Width );
	}
}

// Sorts the elements from Lo to Hi, both included: a quicksort that splits
// around the median of the first, middle and last elements.
static void QuickSort( BYTE* Lo, BYTE* Hi, INT Width, QSORT_COMPARE Compare )
{
	for( ;; )
	{
		PTRINT Count = (Hi-Lo)/Width + 1;
		if( Count <= SELECTION_SORT_MAX )
		{
			SelectionSort( Lo, Hi, Width, Compare );
			return;
		}

		// Put the three in order; the middle one is the pivot. The pivot is
		// an element of the array, so where it is has to be followed as
		// elements are swapped.
		BYTE* Pivot = Lo + (Count/2)*Width;
		if( Compare( Lo, Pivot ) > 0 )
			SwapElements( Lo, Pivot, Width );
		if( Compare( Lo, Hi ) > 0 )
			SwapElements( Lo, Hi, Width );
		if( Compare( Pivot, Hi ) > 0 )
			SwapElements( Pivot, Hi, Width );

		// Up walks from the start past what is no greater than the pivot,
		// Down from the end past what is greater, and the two elements they
		// stop at change places, until they cross. Up first stops at the
		// pivot itself, then carries on past it.
		BYTE* Up   = Lo;
		BYTE* Down = Hi;
		for( ;; )
		{
			if( Up < Pivot )
			{
				do Up += Width;
				while( Up<Pivot && Compare( Up, Pivot )<=0 );
			}
			if( Up >= Pivot )
			{
				do Up += Width;
				while( Up<=Hi && Compare( Up, Pivot )<=0 );
			}
			do Down -= Width;
			while( Down>Pivot && Compare( Down, Pivot )>0 );
			if( Down < Up )
				break;
			SwapElements( Up, Down, Width );
			if( Pivot == Down )
				Pivot = Up;
		}

		// Everything from Up on is greater than the pivot. Below it, leave
		// out the run of elements equal to the pivot that ends the lower
		// part: they are where they belong.
		Down += Width;
		if( Pivot < Down )
		{
			do Down -= Width;
			while( Down>Pivot && Compare( Down, Pivot )==0 );
		}
		if( Pivot >= Down )
		{
			do Down -= Width;
			while( Down>Lo && Compare( Down, Pivot )==0 );
		}

		// Sort the smaller part by recursion and the larger in this loop, so
		// that the recursion stays shallow.
		if( Down-Lo < Hi-Up )
		{
			if( Lo < Down )
				QuickSort( Lo, Down, Width, Compare );
			if( Up >= Hi )
				return;
			Lo = Up;
		}
		else
		{
			if( Up < Hi )
				QuickSort( Up, Hi, Width, Compare );
			if( Lo >= Down )
				return;
			Hi = Down;
		}
	}
}

CORE_API void appQsort( void* Base, INT Num, INT Width, QSORT_COMPARE Compare )
{
	if( Num > 1 )
		QuickSort( (BYTE*)Base, (BYTE*)Base + (Num-1)*(PTRINT)Width, Width, Compare );
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
