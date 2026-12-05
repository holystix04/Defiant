/*=============================================================================
	C3DMan.h: animation sets. A set holds animations and the skeleton they
	were made for, kept apart from any mesh, and is loaded and saved in its
	own file.
=============================================================================*/

#ifndef _INC_C3DMAN
#define _INC_C3DMAN

#include "C3DString.h"
#include "C3DAnim.h"
#include "C3DBone.h"

class FArchive;
class C3DMESH;

// sizeof 380. AnimsOnly, set by C3DLoadManAnims, makes loading skip the
// skeleton. Files from library version 10 on add FootKeys.
class C3DMAN
{
public:
	int AnimsOnly;
	C3DSTRING Name;
	C3DSARRAY<C3DANIMINFO> AnimInfos;
	C3DBONE Root;
	C3DSARRAY<C3DPOSKEY> FootKeys;

	C3DMAN();
	~C3DMAN();
	int FindAnim( C3DSTRING AnimName );
};

FArchive& operator<<( FArchive& Ar, C3DMAN& M );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMAN& M );

// Files. The loaders return the new object (empty if the file can't be
// read); the savers return 1, or 2 if the file can't be written.
C3DMESH* C3DFindMesh( C3DSTRING* FileName );
C3DMAN* C3DLoadMan( C3DSTRING& FileName );
C3DMAN* C3DLoadManAnims( C3DSTRING& FileName );
int C3DSaveSkeleton( C3DSTRING& FileName, C3DSTRING& Header, C3DSARRAY<C3DMESH>& Meshes );
int C3DSaveMan( C3DSTRING& FileName, C3DSTRING& Header, C3DMAN& Man );

#endif
