/*=============================================================================
	AudioLib.h: miniaudio (vendor/miniaudio), as the Miles shim uses it.

	Every file that includes miniaudio does it through here, so that they
	agree on its options, which change its structures.
=============================================================================*/

#ifndef _INC_MINIAUDIO_CONFIG
#define _INC_MINIAUDIO_CONFIG

// The shim decodes wave and MP3 data and plays it; it never records, writes
// files, generates tones or reads FLAC.
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_FLAC

// miniaudio wants its own packing and the Windows headers theirs, not the
// engine's /Zp4.
#pragma pack(push, 8)
#include "miniaudio.h"
#pragma pack(pop)

#endif
