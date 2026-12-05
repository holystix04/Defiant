/*=============================================================================
	Hash.h: SHA-1, which the installer checks every file it writes with
	against the manifest (PLAN.md M30). Ours, from FIPS 180-4.
=============================================================================*/

#ifndef _INC_INSTALL_HASH
#define _INC_INSTALL_HASH

#include <stddef.h>
#include <stdint.h>
#include <string>

class FSha1
{
public:
	FSha1();
	void Update( const void* Data, size_t Size );

	// The digest of everything given, as 40 lowercase hex digits. The
	// hash is finished then; it takes nothing more.
	std::string HexDigest();

private:
	void Transform( const uint8_t* Block );

	uint32_t State[5];
	uint64_t Length;
	uint8_t  Block[64];
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
