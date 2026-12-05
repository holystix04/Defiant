/*=============================================================================
	md5.h: the MD5 functions libunshield (vendor/unshield) checks the files
	it extracts with, by the names it calls them. Ours, in Hash.cpp, in
	place of the RSA reference code unshield ships, whose license is not one
	this project takes (AGENTS.md, Hard Rule 3).
=============================================================================*/

#ifndef _INC_DEFIANT_MD5
#define _INC_DEFIANT_MD5

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
	uint32_t State[4];
	uint64_t Length;			// Bytes hashed so far.
	unsigned char Block[64];	// The part of a block not hashed yet.
} MD5_CTX;

void MD5Init( MD5_CTX* Context );
void MD5Update( MD5_CTX* Context, const unsigned char* Data, size_t Size );
void MD5Final( unsigned char Digest[16], MD5_CTX* Context );

#ifdef __cplusplus
}
#endif

#endif
