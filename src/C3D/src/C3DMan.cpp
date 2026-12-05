/*=============================================================================
	C3DMan.cpp: animation sets.
=============================================================================*/

#include "C3DPrivate.h"
#include <typeinfo>
#include "C3DString.h"
#include "C3DGlobals.h"
#include "C3DFile.h"
#include "C3DMesh.h"
#include "C3DMan.h"

/*-----------------------------------------------------------------------------
	C3DMAN.
-----------------------------------------------------------------------------*/

C3DMAN::C3DMAN()
{
	AnimsOnly = 0;
	AnimInfos.Init( 4, 0 );
}

C3DMAN::~C3DMAN()
{
}

// Index of the animation called AnimName, or -1.
int C3DMAN::FindAnim( C3DSTRING AnimName )
{
	for( int i=0; i<AnimInfos.Num; i++ )
		if( AnimInfos[i].Name == AnimName )
			return i;
	return -1;
}

FArchive& operator<<( FArchive& Ar, C3DMAN& M )
{
	if( Ar.GetLibVersion() < 10 )
	{
		Ar.TagStart( C3DSTRING(typeid(C3DMAN).name()) );
		Ar << M.Name;
		Ar.Tag( C3DSTRING("AINF") );
		Ar << M.AnimInfos;
		if( !M.AnimsOnly )
		{
			M.AnimsOnly = 0;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << M.Root;
		}
	}
	else
	{
		Ar.TagStart( C3DSTRING(typeid(C3DMAN).name()) );
		Ar << M.Name;
		Ar.Tag( C3DSTRING("AINF") );
		Ar << M.AnimInfos;
		if( !M.AnimsOnly )
		{
			M.AnimsOnly = 0;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << M.Root;
		}
		Ar.Tag( C3DSTRING("FOOT") );
		Ar << M.FootKeys;
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMAN& M )
{
	Mem.AddType( C3DSTRING(typeid(C3DMAN).name()), sizeof(C3DMAN) );
	Mem << M.AnimsOnly;
	Mem << M.Name;
	Mem << M.AnimInfos;
	Mem << M.Root;
	Mem << M.FootKeys;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Files.
-----------------------------------------------------------------------------*/

// Reads only the name, the animations and the skeleton of the first mesh
// in a mesh file. Both file versions are read the same way; each branch
// closes the file itself.
C3DMESH* C3DFindMesh( C3DSTRING* FileName )
{
	C3DMESH* Mesh = new C3DMESH;
	C3DARCHIVE Ar;
	if( Ar.OpenRead( *FileName ) == 0 )
	{
		if( Ar.GetLibVersion() < 10 )
		{
			Ar.TagStart( C3DSTRING(typeid(C3DMESH).name()) );
			Ar << Mesh->Name;
			Ar.Tag( C3DSTRING("AINF") );
			Ar << Mesh->AnimInfos;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << Mesh->Root;
			Ar.Close();
		}
		else
		{
			Ar.TagStart( C3DSTRING(typeid(C3DMESH).name()) );
			Ar << Mesh->Name;
			Ar.Tag( C3DSTRING("AINF") );
			Ar << Mesh->AnimInfos;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << Mesh->Root;
			Ar.Close();
		}
	}
	return Mesh;
}

C3DMAN* C3DLoadMan( C3DSTRING& FileName )
{
	C3DMAN* Man = new C3DMAN;
	C3DARCHIVE Ar;
	if( Ar.OpenRead( FileName ) == 0 )
	{
		Ar << *Man;
		Ar.Close();
	}
	return Man;
}

// Like C3DLoadMan, without the skeleton.
C3DMAN* C3DLoadManAnims( C3DSTRING& FileName )
{
	C3DMAN* Man = new C3DMAN;
	C3DARCHIVE Ar;
	if( Ar.OpenRead( FileName ) == 0 )
	{
		Man->AnimsOnly = 1;
		Ar << *Man;
		Ar.Close();
	}
	return Man;
}

// Writes the first mesh's name, animations and skeleton as a set.
int C3DSaveSkeleton( C3DSTRING& FileName, C3DSTRING& Header, C3DSARRAY<C3DMESH>& Meshes )
{
	C3DARCHIVE Ar;
	if( Ar.OpenWrite( FileName, Header ) == 0 )
	{
		Ar.TagStart( C3DSTRING(typeid(C3DMAN).name()) );
		Ar << Meshes[0].Name;
		Ar.Tag( C3DSTRING("AINF") );
		Ar << Meshes[0].AnimInfos;
		Ar.Tag( C3DSTRING("BONS") );
		Ar << Meshes[0].Root;
		Ar.Close();
		return 1;
	}
	return 2;
}

int C3DSaveMan( C3DSTRING& FileName, C3DSTRING& Header, C3DMAN& Man )
{
	C3DARCHIVE Ar;
	if( Ar.OpenWrite( FileName, Header ) == 0 )
	{
		if( Ar.GetLibVersion() < 10 )
		{
			Ar.TagStart( C3DSTRING(typeid(C3DMAN).name()) );
			Ar << Man.Name;
			Ar.Tag( C3DSTRING("AINF") );
			Ar << Man.AnimInfos;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << Man.Root;
		}
		else
		{
			Ar.TagStart( C3DSTRING(typeid(C3DMAN).name()) );
			Ar << Man.Name;
			Ar.Tag( C3DSTRING("AINF") );
			Ar << Man.AnimInfos;
			Ar.Tag( C3DSTRING("BONS") );
			Ar << Man.Root;
			Ar.Tag( C3DSTRING("FOOT") );
			Ar << Man.FootKeys;
		}
		Ar.Close();
		return 1;
	}
	return 2;
}
