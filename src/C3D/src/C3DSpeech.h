/*=============================================================================
	C3DSpeech.h: when the sounds of a spoken line fall, for the speaker's
	face.
=============================================================================*/

#ifndef _INC_C3DSPEECH
#define _INC_C3DSPEECH

#include "C3DString.h"

/*-----------------------------------------------------------------------------
	C3DSPEECH.
-----------------------------------------------------------------------------*/

// sizeof 16. A sound of a word.
class C3DPHONEME
{
public:
	C3DSTRING Name;
	unsigned short Code;		// The phoneme's sign (an IPA code point).
	float Time;					// When it starts, in seconds from the line's start.

	C3DPHONEME()
	{
		Code = 0;
		Time = 0;
	}
	~C3DPHONEME()
	{
	}
};

// sizeof 32.
class C3DWORD
{
public:
	C3DSTRING Text;
	float Start;				// Seconds from the line's start.
	float End;
	C3DSARRAY<C3DPHONEME> Phonemes;

	C3DWORD()
	{
		Start = 0;
		End = 0;
	}
	~C3DWORD()
	{
	}
};

// sizeof 24. The line and its words.
class C3DSPEECH
{
public:
	C3DSTRING Text;
	C3DSARRAY<C3DWORD> Words;

	C3DSPEECH()
	{
	}
};

#endif
