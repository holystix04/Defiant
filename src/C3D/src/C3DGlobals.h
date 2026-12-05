/*=============================================================================
	C3DGlobals.h: the C3D library's settings.
=============================================================================*/

#ifndef _INC_C3DGLOBALS
#define _INC_C3DGLOBALS

#include "C3DError.h"

class C3DMEMORY;

// sizeof 8. The library keeps one; Version starts at 22.
class C3DGLOBALS
{
public:
	int Version;
	int Unknown04;

	C3DGLOBALS();
};

extern C3DGLOBALS C3DGlobals;

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DGLOBALS& Globals );

#endif
