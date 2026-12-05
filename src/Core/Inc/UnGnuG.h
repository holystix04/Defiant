/*=============================================================================
	UnGnuG.h: Unreal definitions for GNU G++ and Clang on Linux x86-64.
	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.

	Epic's header for g++, brought up to date for phase 6 (PLAN.md §8): a
	64-bit Linux build with GCC 13+ or Clang 17+, the counterpart of
	UnVcWin32.h.
=============================================================================*/

/*----------------------------------------------------------------------------
	Platform compiler definitions.
----------------------------------------------------------------------------*/

#if defined(__linux__) && defined(__x86_64__)
	#define __UNIX__  1
	#define __LINUX__ 1
	#define __INTEL__ 1
	#define __INTEL_BYTE_ORDER__ 1
#else
	#error Unsupported platform.
#endif

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <alloca.h>

/*----------------------------------------------------------------------------
	Platform specifics types and defines.
----------------------------------------------------------------------------*/

// Undo any Windows defines.
#undef BYTE
#undef WORD
#undef DWORD
#undef INT
#undef FLOAT
#undef MAXBYTE
#undef MAXWORD
#undef MAXDWORD
#undef MAXINT
#undef VOID
#undef CDECL

// Make sure HANDLE is defined.
#define HANDLE void*
#define HINSTANCE void*

// Sizes.
enum {DEFAULT_ALIGNMENT = 8 }; // Default boundary to align memory allocations on.
enum {CACHE_LINE_SIZE   = 32}; // Cache line size.

// Optimization macros (preceded by #pragma). GCC's and Clang's pragmas
// differ, and nothing needs them, so they ask for nothing.
#define DISABLE_OPTIMIZATION message("")
#define ENABLE_OPTIMIZATION  message("")

// Function type macros. Every module is linked into the one executable
// (PLAN.md M10), so nothing is imported from or exported to a library.
#define DLL_IMPORT
#define DLL_EXPORT
#define DLL_EXPORT_CLASS
#define VARARGS
#define CDECL
#define STDCALL
#define FORCEINLINE inline __attribute__((always_inline))
#define ZEROARRAY                           /* Zero-length arrays in structs */
#define __cdecl
#define __stdcall

// Variable arguments: formats a variadic function's arguments after `fmt`,
// its last named parameter.
#define GET_VARARGS(msg,len,fmt)	\
{	\
	va_list ArgPtr;	\
	va_start( ArgPtr, fmt );	\
	appGetVarArgs( msg, len, fmt, ArgPtr );	\
	va_end( ArgPtr );	\
}

// Compiler name.
#if defined(__clang__)
	#define COMPILER "Compiled with Clang " __clang_version__
#else
	#define COMPILER "Compiled with GNU g++ " __VERSION__
#endif

// Unsigned base types.
typedef unsigned char		BYTE;		// 8-bit  unsigned.
typedef unsigned short		_WORD;		// 16-bit unsigned.
typedef unsigned int		DWORD;		// 32-bit unsigned.
typedef unsigned long long	QWORD;		// 64-bit unsigned.

// Signed base types.
typedef	signed char			SBYTE;		// 8-bit  signed.
typedef signed short		SWORD;		// 16-bit signed.
typedef signed int  		INT;		// 32-bit signed.
typedef signed long long	SQWORD;		// 64-bit signed.

// Character types.
typedef char				ANSICHAR;	// An ANSI character.
typedef unsigned short      UNICHAR;	// A unicode character.
typedef unsigned char		ANSICHARU;	// An ANSI character.
typedef unsigned short      UNICHARU;	// A unicode character.

// Other base types.
typedef signed int			UBOOL;		// Boolean 0 (false) or 1 (true).
typedef float				FLOAT;		// 32-bit IEEE floating point.
typedef double				DOUBLE;		// 64-bit IEEE double.

// Pointer-sized types (PLAN.md §4, M22): an address, or the difference
// between two, held as an integer.
typedef intptr_t			PTRINT;		// Pointer-sized signed.
typedef uintptr_t			UPTRINT;	// Pointer-sized unsigned.
typedef size_t				SIZE_T;		// Corresponds to C SIZE_T.

// Bitfield type.
typedef unsigned int		BITFIELD;	// For bitfields.

// Make sure characters are signed.
#ifdef __CHAR_UNSIGNED__
	#error "Bad compiler option: Characters must be signed"
#endif

// Strings. Paths keep Windows' separator, as the game's own (the inis'
// "..\Maps\*.dsm") and its code have it; the file manager takes either
// separator, and gives the system '/' (FFileManagerStd.cpp).
#define LINE_TERMINATOR TEXT("\n")
#define PATH_SEPARATOR TEXT("\\")

// DLL file extension.
#define DLLEXT TEXT(".so")

// Pathnames.
#define PATH(s) s

// NULL.
#undef NULL
#define NULL 0

// Package implementation.
#define IMPLEMENT_PACKAGE_PLATFORM(pkgname)

// Platform support options.
#define PLATFORM_NEEDS_ARRAY_NEW 1
#define FORCE_ANSI_LOG           1

// OS unicode function calling: the system takes the game's 8-bit text,
// converted to UTF-8 where it reaches the system (PLAN.md M17).
#define TCHAR_CALL_OS(funcW,funcA) (funcA)
#define TCHAR_TO_ANSI(str) str
#define ANSI_TO_TCHAR(str) str

// Bitfield alignment. A member marked GCC_PACK starts a new storage unit,
// at least n-aligned, where a bitfield's ends, as MSVC lays them out: the
// System V ABI would otherwise put it in the bitfield's unit, or a bitfield
// in the unit of the member before it. (Epic's definition also had
// `packed`, which would put a pointer on a 4-byte boundary where script and
// MSVC put it on its own, PLAN.md M57.)
#define GCC_PACK(n) __attribute__((aligned(n)))
#define GCC_ALIGN(n) __attribute__((aligned(n)))

// A derived class's first member, marked GCC_BASE(base), starts after all
// of the base, its tail padding too, as MSVC and script place it; the
// Itanium C++ ABI would put a small member in that padding.
#define GCC_BASE(cls) __attribute__((aligned(alignof(cls))))

/*----------------------------------------------------------------------------
	Globals.
----------------------------------------------------------------------------*/

// System identification.
extern "C"
{
	extern HINSTANCE      hInstance;
}

/*----------------------------------------------------------------------------
	Functions.
----------------------------------------------------------------------------*/

#define DEFINED_appDebugBreak
inline void appDebugBreak()
{
	__builtin_trap();
}

#define appAlloca(size) alloca((size+7)&~7)

/*----------------------------------------------------------------------------
	The End.
----------------------------------------------------------------------------*/
