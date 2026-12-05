/*=============================================================================
	C3DMesh.h: meshes, their materials and triangles, and the records a
	mesh keeps about its skeleton.
=============================================================================*/

#ifndef _INC_C3DMESH
#define _INC_C3DMESH

#include "C3DString.h"
#include "C3DVect2.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"
#include "C3DBox3.h"
#include "C3DCylinder.h"
#include "C3DAnim.h"
#include "C3DBone.h"
#include "C3DFile.h"
#include "C3DGlobals.h"

class C3DMESH;
class C3DMESHSTATE;

// The oldest files keep packed vertices as 32-bit integers (longs, to
// Windows), which FArchive's INT serializer reads.

/*-----------------------------------------------------------------------------
	Textures and materials.
-----------------------------------------------------------------------------*/

// sizeof 20.
class C3DTEXTURE
{
public:
	C3DSTRING Name;
	C3DSTRING Group;
	int Flags;

	C3DTEXTURE();
	~C3DTEXTURE();
};

FArchive& operator<<( FArchive& Ar, C3DTEXTURE& T );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTEXTURE& T );

// sizeof 44. Before library version 5 a material named its texture; from
// then on it holds the texture's index.
class C3DMATERIAL
{
public:
	C3DSTRING TextureName;
	int Flags;
	C3DSTRING Group;
	int Texture;
	int Unknown18;
	float Unknown1C;
	C3DSTRING Name;
	float Unknown28;

	C3DMATERIAL();
	~C3DMATERIAL();
};

FArchive& operator<<( FArchive& Ar, C3DMATERIAL& M );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMATERIAL& M );

/*-----------------------------------------------------------------------------
	Triangles.
-----------------------------------------------------------------------------*/

// sizeof 8. A triangle corner: a vertex and its texture coordinates.
class C3DTRIVERTEX
{
public:
	int Vert;
	int TexCoord;
};

FArchive& operator<<( FArchive& Ar, C3DTRIVERTEX& V );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRIVERTEX& V );

// sizeof 16. Three corners (indices into the mesh's TriVerts) and a material.
class C3DTRI
{
public:
	int Corners[3];
	int Material;
};

FArchive& operator<<( FArchive& Ar, C3DTRI& T );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRI& T );

/*-----------------------------------------------------------------------------
	Animation groups, events and inverse kinematics.
-----------------------------------------------------------------------------*/

// sizeof 8.
class C3DANIMGROUP
{
public:
	C3DSTRING Name;
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DANIMGROUP& G )
{
	Mem.AddType( C3DSTRING(typeid(C3DANIMGROUP).name()), sizeof(C3DANIMGROUP) );
	Mem << G.Name;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DANIMGROUP& G )
{
	Ar.TagStart( C3DSTRING(typeid(C3DANIMGROUP).name()) );
	Ar << G.Name;
	Ar.TagEnd();
	return Ar;
}

// sizeof 28. Something an animation triggers at a frame.
class C3DEVENT
{
public:
	C3DSTRING Name;
	C3DSTRING Group;
	C3DSTRING Param;
	float Frame;

	C3DEVENT()
	{
		Group = "NONACTIVE";
		Frame = 0;
	}
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DEVENT& E )
{
	Mem.AddType( C3DSTRING(typeid(C3DEVENT).name()), sizeof(C3DEVENT) );
	Mem << E.Name;
	Mem << E.Group;
	Mem << E.Param;
	Mem << E.Frame;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DEVENT& E )
{
	Ar.TagStart( C3DSTRING(typeid(C3DEVENT).name()) );
	Ar << E.Name;
	Ar << E.Group;
	Ar << E.Param;
	Ar << E.Frame;
	Ar.TagEnd();
	return Ar;
}

// sizeof 12. One bone of an IK chain.
class C3DIKITER
{
public:
	C3DSTRING Bone;
	int Unknown08;

	C3DIKITER()
	{
		Unknown08 = 0;
	}
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DIKITER& I )
{
	Mem.AddType( C3DSTRING(typeid(C3DIKITER).name()), sizeof(C3DIKITER) );
	Mem << I.Bone;
	Mem << I.Unknown08;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DIKITER& I )
{
	Ar.TagStart( C3DSTRING(typeid(C3DIKITER).name()) );
	Ar << I.Bone;
	Ar << I.Unknown08;
	Ar.TagEnd();
	return Ar;
}

// sizeof 100.
class C3DIKCHAIN
{
public:
	C3DSTRING Name;
	C3DSTRING Root;
	C3DSTRING Effector;
	C3DTRMATRIX Matrix;
	C3DSARRAY<C3DIKITER> Iters;
	int Iterations;
	float Unknown60;

	C3DIKCHAIN()
	{
		Iters.Init( 10, 0 );
		Iterations = 2;
		Unknown60 = 1.f;
	}
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DIKCHAIN& C )
{
	Mem.AddType( C3DSTRING(typeid(C3DIKCHAIN).name()), sizeof(C3DIKCHAIN) );
	Mem << C.Name;
	Mem << C.Root;
	Mem << C.Effector;
	Mem << C.Matrix;
	Mem << C.Iters;
	Mem << C.Iterations;
	Mem << C.Unknown60;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DIKCHAIN& C )
{
	Ar.TagStart( C3DSTRING(typeid(C3DIKCHAIN).name()) );
	Ar << C.Name;
	Ar << C.Root;
	Ar << C.Effector;
	Ar << C.Matrix;
	Ar << C.Iters;
	Ar << C.Iterations;
	Ar << C.Unknown60;
	Ar.TagEnd();
	return Ar;
}

/*-----------------------------------------------------------------------------
	Attachment points and alternative meshes.
-----------------------------------------------------------------------------*/

// sizeof 68. A point other meshes attach to: on a triangle (Type 1) or
// fixed (Type 2).
class C3DATTACHPT
{
public:
	C3DSTRING Name;
	int Type;
	int Tri;
	C3DTRMATRIX Matrix;

	C3DATTACHPT()
	{
		Tri = 0;
		Type = 1;
	}
	void GetTriMatrix( C3DMESH& Mesh, C3DMESHSTATE& State, C3DTRMATRIX& Out );
	void GetMatrix( C3DMESH& Mesh, C3DMESHSTATE& State, C3DTRMATRIX& Out );
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DATTACHPT& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DATTACHPT).name()), sizeof(C3DATTACHPT) );
	Mem << A.Name;
	Mem << A.Type;
	Mem << A.Tri;
	Mem << A.Matrix;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DATTACHPT& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DATTACHPT).name()) );
	Ar << A.Name;
	Ar << A.Type;
	Ar << A.Tri;
	Ar << A.Matrix;
	Ar.TagEnd();
	return Ar;
}

// sizeof 16. Another mesh whose animations a group can play. Only the
// name is saved; nothing in Miles fills Mesh, which C3DBONE::Animate reads.
class C3DALTMESH
{
public:
	C3DSTRING Name;
	void* Unknown08;
	C3DMESH* Mesh;

	C3DALTMESH()
	{
		Unknown08 = NULL;
		Mesh = NULL;
	}
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DALTMESH& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DALTMESH).name()), sizeof(C3DALTMESH) );
	Mem << A.Name;
	Mem << A.Unknown08;
	Mem << A.Mesh;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DALTMESH& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DALTMESH).name()) );
	Ar << A.Name;
	Ar.TagEnd();
	return Ar;
}

// sizeof 60.
class C3DATTACHPRE
{
public:
	C3DSTRING Name;
	C3DTRMATRIX Matrix;
};

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DATTACHPRE& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DATTACHPRE).name()), sizeof(C3DATTACHPRE) );
	Mem << A.Name;
	Mem << A.Matrix;
	return Mem;
}

inline FArchive& operator<<( FArchive& Ar, C3DATTACHPRE& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DATTACHPRE).name()) );
	Ar << A.Name;
	Ar << A.Matrix;
	Ar.TagEnd();
	return Ar;
}

/*-----------------------------------------------------------------------------
	C3DMESH.
-----------------------------------------------------------------------------*/

// sizeof 616.
class C3DMESH
{
public:
	C3DSTRING Name;
	int Unknown008;
	float Scale;
	C3DSARRAY<C3DTEXTURE> Textures;
	C3DSARRAY<C3DMATERIAL> Materials;
	C3DSARRAY<C3DTRI> Tris;
	C3DSARRAY<C3DTRIVERTEX> TriVerts;
	C3DSARRAY<C3DVECT2> TexCoords;
	C3DSARRAY<C3DANIMINFO> AnimInfos;
	C3DSARRAY<C3DMESHANIM> MeshAnims;
	C3DSARRAY<C3DSKINANIM> SkinAnims;
	C3DTARRAY<int> FxVerts;
	C3DBONE Root;
	C3DSARRAY<C3DSPHERE> Spheres;
	C3DSARRAY<C3DANIMGROUP> Groups;
	C3DSARRAY<C3DEVENT> Events;
	C3DSARRAY<C3DIKCHAIN> IKChains;
	C3DSARRAY<C3DATTACHPT> AttachPts;
	C3DSARRAY<C3DALTMESH> AltMeshes;
	C3DSARRAY<C3DATTACHPRE> AttachPres;
	float Unknown264;

	C3DMESH();
	~C3DMESH();
	C3DMESH& operator=( const C3DMESH& M );

	// Animations.
	void GetAnimKeyCounts( int& MeshKeys, int& BoneKeys, int& SkinKeys, int Anim );
	int FindAnim( C3DSTRING Name );
	int FindAnimNoCase( C3DSTRING Name );
	void AddAnims( C3DMESH& Src );
	void MergeAnims( C3DMESH& Src );
	void DeleteAnim( int Type, int Anim );
	void SortAnims();
	void SwapAnims( int A, int B );
	void CopyGroup( C3DMESH& Src, int Group );

	// The skeleton.
	void RebaseTo( C3DMESH& Other );
	void AlignTo( C3DMESH& Other );
	void AlignToExceptThumbs( C3DMESH& Other );
	C3DVECT3 GetOffset();
	void PruneGroups();
	void NormalizeWeights();
};

// Reads and writes C3D files: a C3DFILE behind an FArchive.
class C3DARCHIVE : public FArchive
{
public:
	C3DFILE File;
	C3DSTRING Header;

	C3DARCHIVE()
	{
		ArC3DMode = 0;
		ArLibVersion = C3DGlobals.Version;
	}
	void Serialize( void* V, INT Length )
	{
		if( ArIsLoading )
			File.Read( V, Length );
		else if( ArIsSaving )
			File.Write( V, Length );
	}
	// These return the status of opening the file, 0 for success. The header
	// is read or written too.
	int OpenRead( C3DSTRING& FileName )
	{
		checkSlow(!ArIsLoading);
		checkSlow(!ArIsSaving);
		int Status = File.Open( *FileName, C3DFILE_Read, 1 );
		if( Status == 0 )
		{
			ArIsLoading = 1;
			*this << ArC3DMode;
			*this << Header;
			*this << ArLibVersion;
			return 0;
		}
		else
			return Status;
	}
	int OpenWrite( C3DSTRING& FileName, C3DSTRING& InHeader )
	{
		char* Name = *FileName;
		int Status = File.Open( Name, C3DFILE_Write, 1 );
		if( Status == 0 )
		{
			ArIsSaving = 1;
			SetFormat( 0 );
			Header = InHeader;
			*this << ArC3DMode;
			*this << Header;
			*this << ArLibVersion;
			return 0;
		}
		else
		{
			return Status;
		}
	}
	UBOOL Close()
	{
		File.Close();
		ArIsLoading = 0;
		ArIsSaving = 0;
		return 1;
	}
	void TagStart( const C3DSTRING& Name )
	{
	}
	void TagEnd()
	{
	}
	// Old files have no tags; later ones have a name before each chunk.
	void Tag( const C3DSTRING& Name )
	{
		if( IsLoading() )
		{
			if( GetFormat() != 1 )
			{
				C3DSTRING Skipped;
				*this << Skipped;
			}
		}
		else if( IsSaving() )
			*this << const_cast<C3DSTRING&>( Name );
	}
};

C3DSARRAY<C3DMESH>* C3DLoadMesh( C3DSTRING& FileName );
C3DSARRAY<C3DMESH>* C3DLoadMeshes( C3DSTRING& FileName );
int C3DSaveMeshes( C3DSTRING& FileName, C3DSTRING& Header, C3DSARRAY<C3DMESH>& Meshes );
C3DMESHSTATE* C3DLoadMeshState( C3DSTRING& FileName, C3DSARRAY<C3DSTRING>& AnimFiles );

// C3DMan.cpp.
C3DMESH* C3DFindMesh( C3DSTRING* FileName );

FArchive& operator<<( FArchive& Ar, C3DMESH& M );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESH& M );

#endif
