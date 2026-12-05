/*=============================================================================
	C3DMesh.cpp: meshes, their materials and triangles, and the records a
	mesh keeps about its skeleton.
=============================================================================*/

#include "C3DPrivate.h"


#include <stdio.h>
#include <string.h>
#include <typeinfo>
#include "C3DString.h"
#include "C3DGlobals.h"
#include "C3DFile.h"
#include "C3DMesh.h"
#include "C3DMeshState.h"

// Appends copies of A's elements. It belongs with C3DSARRAY's members in
// C3DSArray.h; declared there it shifts VC6's symbol numbering in every
// file that includes the C3D headers (register ties in unrelated functions
// follow that numbering), so it is kept beside its two users for now.
template< class T > inline C3DSARRAY<T>& operator+=( C3DSARRAY<T>& D, const C3DSARRAY<T>& A )
{
	for( int i=0; i<A.Num; i++ )
		D.Add( A[i] );
	return D;
}

/*-----------------------------------------------------------------------------
	Textures and materials.
-----------------------------------------------------------------------------*/

C3DMATERIAL::C3DMATERIAL()
{
	Group = "NOGROUP";
}

C3DMATERIAL::~C3DMATERIAL()
{
}

C3DTEXTURE::C3DTEXTURE()
{
	Group = "NOGROUP";
}

C3DTEXTURE::~C3DTEXTURE()
{
}

/*-----------------------------------------------------------------------------
	Attachment points.
-----------------------------------------------------------------------------*/

// The frame of triangle Tri as State poses it: X along its first edge,
// the origin at its first corner. FxVerts maps the triangle's vertices to
// the posed ones.
void C3DATTACHPT::GetTriMatrix( C3DMESH& Mesh, C3DMESHSTATE& State, C3DTRMATRIX& Out )
{
	int V0 = Mesh.TriVerts[Mesh.Tris[Tri].Corners[0]].Vert;
	int V1 = Mesh.TriVerts[Mesh.Tris[Tri].Corners[1]].Vert;
	int V2 = Mesh.TriVerts[Mesh.Tris[Tri].Corners[2]].Vert;
	int Index = 0;
	int i;
	for( i=0; i<Mesh.FxVerts.Num; i++ )
		if( Mesh.FxVerts[i] == V0 )
		{
			Index = i;
			break;
		}
	C3DVECT3& P0 = State.FxVerts[Index];
	for( i=0; i<Mesh.FxVerts.Num; i++ )
		if( Mesh.FxVerts[i] == V1 )
		{
			Index = i;
			break;
		}
	C3DVECT3& P1 = State.FxVerts[Index];
	for( i=0; i<Mesh.FxVerts.Num; i++ )
		if( Mesh.FxVerts[i] == V2 )
		{
			Index = i;
			break;
		}
	C3DVECT3& P2 = State.FxVerts[Index];

	C3DVECT3 Edge = P2 - P0;
	C3DVECT3 X = C3DNormalize( Edge );
	C3DVECT3 Z = C3DNormalize( C3DCross( P1 - P0, Edge ) );
	Out.SetRow( 0, X );
	Out.SetRow( 1, Z );
	Out.SetRow( 2, C3DCross( X, Z ) );
	Out.SetRow( 3, P0 );
	Out.Flags = 4;
}

void C3DATTACHPT::GetMatrix( C3DMESH& Mesh, C3DMESHSTATE& State, C3DTRMATRIX& Out )
{
	if( Type == 1 )
	{
		GetTriMatrix( Mesh, State, Out );
		Out = Matrix * Out;
	}
	else if( Type == 2 )
	{
		Out = Matrix;
	}
}

/*-----------------------------------------------------------------------------
	Serialization and memory accounting of the small records.
-----------------------------------------------------------------------------*/

// The old format (1) has no group name.
FArchive& operator<<( FArchive& Ar, C3DTEXTURE& T )
{
	Ar.TagStart( C3DSTRING(typeid(C3DTEXTURE).name()) );
	if( Ar.GetFormat()==1 && Ar.IsLoading() )
	{
		Ar << T.Name;
		Ar << T.Flags;
	}
	else
	{
		Ar << T.Name;
		Ar << T.Group;
		Ar << T.Flags;
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTEXTURE& T )
{
	Mem.AddType( C3DSTRING(typeid(C3DTEXTURE).name()), sizeof(C3DTEXTURE) );
	Mem << T.Name;
	Mem << T.Group;
	Mem << T.Flags;
	return Mem;
}

FArchive& operator<<( FArchive& Ar, C3DMATERIAL& M )
{
	Ar.TagStart( C3DSTRING(typeid(C3DMATERIAL).name()) );
	if( Ar.GetFormat()==1 && Ar.IsLoading() )
	{
		if( Ar.GetLibVersion() < 5 )
		{
			Ar << M.TextureName;
			Ar << M.Flags;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
		}
		else if( Ar.GetLibVersion() < 6 )
		{
			Ar << M.Texture;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
		}
		else
		{
			Ar << M.Texture;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
			Ar << M.Unknown28;
		}
	}
	else
	{
		if( Ar.GetLibVersion() < 5 )
		{
			Ar << M.TextureName;
			Ar << M.Group;
			Ar << M.Flags;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
		}
		else if( Ar.GetLibVersion() < 6 )
		{
			Ar << M.Texture;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
		}
		else
		{
			Ar << M.Texture;
			Ar << M.Unknown18;
			Ar << M.Unknown1C;
			Ar << M.Name;
			Ar << M.Unknown28;
		}
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMATERIAL& M )
{
	Mem.AddType( C3DSTRING(typeid(C3DMATERIAL).name()), sizeof(C3DMATERIAL) );
	Mem << M.TextureName;
	Mem << M.Flags;
	Mem << M.Group;
	Mem << M.Texture;
	Mem << M.Unknown18;
	Mem << M.Unknown1C;
	Mem << M.Name;
	Mem << M.Unknown28;
	return Mem;
}

FArchive& operator<<( FArchive& Ar, C3DTRIVERTEX& V )
{
	Ar.TagStart( C3DSTRING(typeid(C3DTRIVERTEX).name()) );
	Ar << V.Vert;
	Ar << V.TexCoord;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRIVERTEX& V )
{
	Mem.AddType( C3DSTRING(typeid(C3DTRIVERTEX).name()), sizeof(C3DTRIVERTEX) );
	Mem << V.Vert;
	Mem << V.TexCoord;
	return Mem;
}

FArchive& operator<<( FArchive& Ar, C3DTRI& T )
{
	Ar.TagStart( C3DSTRING(typeid(C3DTRI).name()) );
	Ar << T.Corners[0];
	Ar << T.Corners[1];
	Ar << T.Corners[2];
	Ar << T.Material;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRI& T )
{
	Mem.AddType( C3DSTRING(typeid(C3DTRI).name()), sizeof(C3DTRI) );
	Mem.Total += sizeof(T.Corners);
	Mem << T.Material;
	return Mem;
}

/*-----------------------------------------------------------------------------
	C3DMESH.
-----------------------------------------------------------------------------*/

C3DMESH::C3DMESH()
{
	Unknown008 = 0;
	Scale = 1.f;
	Materials.Init( 4, 0 );
	Tris.Init( 100, 0 );
	TriVerts.Init( 100, 0 );
	TexCoords.Init( 100, 0 );
	AnimInfos.Init( 4, 0 );
	MeshAnims.Init( 4, 0 );
	SkinAnims.Init( 4, 0 );
	Groups.Init( 10, 1 );
	Groups[0].Name = "FullBody";
	Events.Init( 10, 0 );
	IKChains.Init( 10, 0 );
	AttachPts.Init( 5, 0 );
	AltMeshes.Init( 5, 0 );
	AttachPres.Init( 4, 0 );
	Unknown264 = 1.f;
}

C3DMESH::~C3DMESH()
{
}

C3DMESH& C3DMESH::operator=( const C3DMESH& M )
{
	Name = M.Name;
	Unknown008 = M.Unknown008;
	Scale = M.Scale;
	Textures = M.Textures;
	Materials = M.Materials;
	Tris = M.Tris;
	TriVerts = M.TriVerts;
	TexCoords = M.TexCoords;
	AnimInfos = M.AnimInfos;
	MeshAnims = M.MeshAnims;
	SkinAnims = M.SkinAnims;
	FxVerts = M.FxVerts;
	Root = M.Root;
	Spheres = M.Spheres;
	Groups = M.Groups;
	Events = M.Events;
	IKChains = M.IKChains;
	AttachPts = M.AttachPts;
	AltMeshes = M.AltMeshes;
	AttachPres = M.AttachPres;
	Unknown264 = M.Unknown264;
	return *this;
}

/*-----------------------------------------------------------------------------
	Serialization.
-----------------------------------------------------------------------------*/

// The oldest files (format 1) keep one vertex animation as a list of key
// times and a list of packed vertices, NumVerts per key. The three versions
// of that block share this text; each supplies the key reference itself.
#define C3D_OLD_ANIMATION_HEAD \
		C3DANIMINFO& Info = M.AnimInfos[M.AnimInfos.Add()]; \
		Ar << Info.Name; \
		Ar << Info.Rate; \
		C3DSARRAY<float> Times; \
		Ar << Times; \
		C3DSARRAY<INT> Packed; \
		Ar << Packed; \
		int Index = M.MeshAnims.Add(); \
		C3DMESHANIM& Anim = M.MeshAnims[Index]; \
		M.SkinAnims.Add(); \
		int Next = 0; \
		for( i=0; i<Times.Num; i++ ) \
		{

#define C3D_OLD_ANIMATION_KEYS \
			Key.Time = Times[i]; \
			for( int j=0; j<M.Unknown008; j++ ) \
				((C3DSARRAY<INT>&)Key.Packed).Add( Packed[Next++] ); \
		}

// Older files name a material's texture; give each material a texture
// record of its own and point the material at it. The record belongs to the
// block that uses the macro, like the one the oldest format declares itself.
#define C3D_TEXTURES_FROM_MATERIALS \
	C3DTEXTURE Texture; \
	for( i=0; i<M.Materials.Num; i++ ) \
	{ \
		Texture.Name = M.Materials[i].TextureName; \
		Texture.Group = M.Materials[i].Group; \
		Texture.Flags = M.Materials[i].Flags; \
		M.Materials[i].Texture = M.Textures.Add( Texture ); \
	}

// Before FXVI was saved, the vertices the attachment points' triangles
// use are collected here.
#define C3D_FXVERTS_FROM_ATTACHPTS \
	{ \
		for( i=0; i<M.AttachPts.Num; i++ ) \
		{ \
			int Tri = M.AttachPts[i].Tri; \
			for( int j=0; j<3; j++ ) \
			{ \
				int V = M.TriVerts[M.Tris[Tri].Corners[j]].Vert; \
				M.FxVerts.Add( V ); \
			} \
		} \
	}

// ...and the vertex animations' packed keys are unpacked for them. This
// file reads the packed keys as longs.
#define C3D_UNPACK_FXVERTS \
	{ \
		for( i=0; i<M.AnimInfos.Num; i++ ) \
		{ \
			for( int k=0; k<M.MeshAnims[i].Keys.Num; k++ ) \
			{ \
				M.MeshAnims[i].Keys[k].FxVerts.Empty(); \
				for( int f=0; f<M.FxVerts.Num; f++ ) \
				{ \
					int V = M.FxVerts[f]; \
					M.MeshAnims[i].Keys[k].FxVerts.Add( C3DVECT3( \
						((C3DCOMPVECT3&)((C3DSARRAY<INT>&)M.MeshAnims[i].Keys[k].Packed)[V]).x * M.Scale * 0.125, \
						((C3DCOMPVECT3&)((C3DSARRAY<INT>&)M.MeshAnims[i].Keys[k].Packed)[V]).y * M.Scale * 0.125, \
						((C3DCOMPVECT3&)((C3DSARRAY<INT>&)M.MeshAnims[i].Keys[k].Packed)[V]).z * M.Scale * 0.25 ) ); \
				} \
			} \
		} \
	}

#define C3D_CHUNK( Name, Member ) \
	Ar.Tag( C3DSTRING(Name) ); \
	Ar << Member;

FArchive& operator<<( FArchive& Ar, C3DMESH& M )
{
	// One counter serves every loop of the function.
	int i;

	Ar.TagStart( C3DSTRING(typeid(C3DMESH).name()) );
	if( Ar.GetFormat()==1 && Ar.IsLoading() )
	{
		if( Ar.GetLibVersion() < 5 )
		{
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			{
			C3D_OLD_ANIMATION_HEAD
				int KeyIndex = Anim.Keys.Add();
				C3DMESHKEY& Key = Anim.Keys[KeyIndex];
			C3D_OLD_ANIMATION_KEYS
			Ar << M.Materials;
			Ar << M.Tris;
			Ar << M.TriVerts;
			Ar << M.TexCoords;
			Ar << M.Root;
			C3DTEXTURE Texture;
			for( i=0; i<M.Materials.Num; i++ )
			{
				Texture.Name = M.Materials[i].TextureName;
				Texture.Flags = M.Materials[i].Flags;
				M.Materials[i].Texture = M.Textures.Add( Texture );
			}
			}
		}
		else if( Ar.GetLibVersion() < 20 )
		{
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			{
			C3D_OLD_ANIMATION_HEAD
				C3DMESHKEY& Key = Anim.Keys[Anim.Keys.Add()];
			C3D_OLD_ANIMATION_KEYS
			Ar << M.Textures;
			Ar << M.Materials;
			Ar << M.Tris;
			Ar << M.TriVerts;
			Ar << M.TexCoords;
			Ar << M.Root;
			}
		}
		else
		{
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			{
			C3D_OLD_ANIMATION_HEAD
				C3DMESHKEY& Key = Anim.Keys[Anim.Keys.Add()];
			C3D_OLD_ANIMATION_KEYS
			Ar << M.Textures;
			Ar << M.Materials;
			Ar << M.Tris;
			Ar << M.TriVerts;
			Ar << M.TexCoords;
			Ar << M.Root;
			}
		}
	}
	if( Ar.GetFormat() != 1 )
	{
		if( Ar.GetLibVersion() < 2 )
		{
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			M.SkinAnims.Init( 4, M.MeshAnims.Num );
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			M.FxVerts.Empty();
			C3D_FXVERTS_FROM_ATTACHPTS
			C3D_UNPACK_FXVERTS
			C3D_TEXTURES_FROM_MATERIALS
		}
		else if( Ar.GetLibVersion() < 4 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			M.SkinAnims.Init( 4, M.MeshAnims.Num );
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			M.FxVerts.Empty();
			C3D_FXVERTS_FROM_ATTACHPTS
			C3D_UNPACK_FXVERTS
			C3D_TEXTURES_FROM_MATERIALS
		}
		else if( Ar.GetLibVersion() < 5 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			M.SkinAnims.Init( 4, M.MeshAnims.Num );
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_FXVERTS_FROM_ATTACHPTS
			C3D_UNPACK_FXVERTS
			C3D_TEXTURES_FROM_MATERIALS
		}
		else if( Ar.GetLibVersion() < 7 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			M.SkinAnims.Init( 4, M.MeshAnims.Num );
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_FXVERTS_FROM_ATTACHPTS
			C3D_UNPACK_FXVERTS
		}
		else if( Ar.GetLibVersion() < 8 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			M.FxVerts.Empty();
			C3D_FXVERTS_FROM_ATTACHPTS
			C3D_UNPACK_FXVERTS
		}
		else if( Ar.GetLibVersion() < 11 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
		}
		else if( Ar.GetLibVersion() < 13 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_CHUNK( "ALTM", M.AltMeshes )
		}
		else if( Ar.GetLibVersion() < 14 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_CHUNK( "ALTM", M.AltMeshes )
			float UnusedScale = 0.f;
			C3D_CHUNK( "CHSC", UnusedScale )
		}
		else if( Ar.GetLibVersion() < 18 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3DVECT3 Unused;
			Ar << Unused;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_CHUNK( "ALTM", M.AltMeshes )
			float UnusedScale = 0.f;
			C3D_CHUNK( "CHSC", UnusedScale )
			C3D_CHUNK( "PRAT", M.AttachPres )
		}
		else if( Ar.GetLibVersion() < 19 )
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_CHUNK( "ALTM", M.AltMeshes )
			C3D_CHUNK( "PRAT", M.AttachPres )
		}
		else
		{
			Ar.IsSaving();
			Ar << M.Name;
			Ar << M.Unknown008;
			Ar << M.Scale;
			C3D_CHUNK( "TXTR", M.Textures )
			C3D_CHUNK( "MTRL", M.Materials )
			C3D_CHUNK( "TRIS", M.Tris )
			C3D_CHUNK( "TRVS", M.TriVerts )
			C3D_CHUNK( "TEXC", M.TexCoords )
			C3D_CHUNK( "AINF", M.AnimInfos )
			C3D_CHUNK( "MANS", M.MeshAnims )
			C3D_CHUNK( "SANS", M.SkinAnims )
			C3D_CHUNK( "FXVI", M.FxVerts )
			C3D_CHUNK( "BONS", M.Root )
			C3D_CHUNK( "GRPL", M.Groups )
			C3D_CHUNK( "EVNT", M.Events )
			C3D_CHUNK( "IKCL", M.IKChains )
			C3D_CHUNK( "ATCH", M.AttachPts )
			C3D_CHUNK( "ALTM", M.AltMeshes )
			C3D_CHUNK( "PRAT", M.AttachPres )
			C3D_CHUNK( "CHSC", M.Unknown264 )
		}
	}

	// Texture coordinates stay within 0..1.
	for( i=0; i<M.TexCoords.Num; i++ )
	{
		if( M.TexCoords[i].x < 0.0 )
			M.TexCoords[i].x = 0.f;
		else if( M.TexCoords[i].x > 1.0 )
			M.TexCoords[i].x = 1.f;
		if( M.TexCoords[i].y < 0.0 )
			M.TexCoords[i].y = 0.f;
		else if( M.TexCoords[i].y > 1.0 )
			M.TexCoords[i].y = 1.f;
	}
	Ar.TagEnd();
	return Ar;
}

/*-----------------------------------------------------------------------------
	Memory accounting.
-----------------------------------------------------------------------------*/

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESH& M )
{
	Mem.AddType( C3DSTRING(typeid(C3DMESH).name()), sizeof(C3DMESH) );
	Mem << M.Name;
	Mem << M.Unknown008;
	Mem << M.Scale;
	Mem << M.Textures;
	Mem << M.Materials;
	Mem << M.Tris;
	Mem << M.TriVerts;
	Mem << M.TexCoords;
	Mem << M.AnimInfos;
	Mem << M.MeshAnims;
	Mem << M.SkinAnims;
	Mem << M.FxVerts;
	Mem << M.Root;
	Mem << M.Spheres;
	Mem << M.Groups;
	Mem << M.Events;
	Mem << M.IKChains;
	Mem << M.AttachPts;
	Mem << M.AltMeshes;
	Mem << M.AttachPres;
	Mem << M.Unknown264;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Animations.
-----------------------------------------------------------------------------*/

// How many keys animation Anim has: vertex, bone and skin keys.
void C3DMESH::GetAnimKeyCounts( int& MeshKeys, int& BoneKeys, int& SkinKeys, int Anim )
{
	if( Anim > AnimInfos.Num )
	{
		SkinKeys = 0;
		BoneKeys = 0;
		MeshKeys = 0;
		return;
	}
	SkinKeys = 0;
	BoneKeys = 0;
	MeshKeys = 0;
	if( MeshAnims.Num )
		MeshKeys = MeshAnims[Anim].Keys.Num;
	if( SkinAnims.Num )
		SkinKeys = SkinAnims[Anim].Keys.Num;
	Root.CountKeys( Anim, BoneKeys );
}

int C3DMESH::FindAnim( C3DSTRING Name )
{
	for( int i=0; i<AnimInfos.Num; i++ )
		if( AnimInfos[i].Name == Name )
			return i;
	return -1;
}

int C3DMESH::FindAnimNoCase( C3DSTRING Name )
{
	for( int i=0; i<AnimInfos.Num; i++ )
		if( AnimInfos[i].Name.EqualsNoCase(Name) )
			return i;
	return -1;
}

// Appends Src's animations. Names that are already taken get "(2)",
// "(3)"... appended until they're unique.
void C3DMESH::AddAnims( C3DMESH& Src )
{
	for( int i=0; i<Src.AnimInfos.Num; i++ )
	{
		C3DSTRING Name( Src.AnimInfos[i].Name );
		int Suffix = 2;
		for( int j=0; j<AnimInfos.Num; j++ )
		{
			if( Src.AnimInfos[i].Name.EqualsNoCase(AnimInfos[j].Name) )
			{
				Src.AnimInfos[i].Name = Name + C3DSTRING((char*)"(%d)", Suffix);
				j = -1;
				Suffix++;
			}
		}
	}
	Root.CopyAnims( Src.Root, -1 );
	AnimInfos += Src.AnimInfos;
	MeshAnims += Src.MeshAnims;
	SkinAnims += Src.SkinAnims;
}

// Like AddAnims, but an animation whose name is taken replaces the old one
// (which keeps its type and group).
void C3DMESH::MergeAnims( C3DMESH& Src )
{
	for( int i=0; i<Src.AnimInfos.Num; i++ )
	{
		int j;
		for( j=0; j<AnimInfos.Num; j++ )
			if( AnimInfos[j].Name.EqualsNoCase(Src.AnimInfos[i].Name) )
				break;
		if( j < AnimInfos.Num )
		{
			Root.CopyAnim( Src.Root, i, j );
			int Type = AnimInfos[j].Type;
			C3DSTRING Group( AnimInfos[j].Group );
			AnimInfos[j] = Src.AnimInfos[i];
			AnimInfos[j].Type = Type;
			AnimInfos[j].Group = Group;
			MeshAnims[j] = Src.MeshAnims[i];
			SkinAnims[j] = Src.SkinAnims[i];
		}
		else
		{
			Root.CopyAnims( Src.Root, -1 );
			AnimInfos.Add( Src.AnimInfos[i] );
			MeshAnims.Add( Src.MeshAnims[i] );
			SkinAnims.Add( Src.SkinAnims[i] );
		}
	}
}

/*-----------------------------------------------------------------------------
	The skeleton.
-----------------------------------------------------------------------------*/

void C3DMESH::RebaseTo( C3DMESH& Other )
{
	Root.RebaseTo( *this, Other.Root );
}

void C3DMESH::AlignTo( C3DMESH& Other )
{
	Root.AlignTo( *this, Other.Root );
}

void C3DMESH::AlignToExceptThumbs( C3DMESH& Other )
{
	Root.AlignToExceptThumbs( *this, Other.Root );
}

C3DVECT3 C3DMESH::GetOffset()
{
	return C3DVECT3( 0.f, 0.f, 0.f );
}

// Deletes animation Anim (-1: all of them) of one kind: the skeleton's
// (Type 1) or the vertex animations (Type 2).
void C3DMESH::DeleteAnim( int Type, int Anim )
{
	if( Anim == -1 )
	{
		if( Type == 1 )
		{
			Root.EmptyAnims( -1 );
			Root.Children.Empty();
		}
		else if( Type == 2 )
		{
			for( int i=0; i<MeshAnims.Num; i++ )
				MeshAnims[i].Empty();
		}
	}
	else if( Type == 1 )
		Root.EmptyAnims( Anim );
	else if( Type == 2 )
		MeshAnims[Anim].Empty();
}

// Sorts the animations by name.
void C3DMESH::SortAnims()
{
	for( int i=0; i<AnimInfos.Num; i++ )
		for( int j=i+1; j<AnimInfos.Num; j++ )
			if( AnimInfos[i].Name.CompareNoCase(AnimInfos[j].Name) > 0 )
				SwapAnims( i, j );
}

void C3DMESH::SwapAnims( int A, int B )
{
	C3DANIMINFO Info;
	Info = AnimInfos[A];
	AnimInfos[A] = AnimInfos[B];
	AnimInfos[B] = Info;

	C3DMESHANIM MeshAnim;
	MeshAnim = MeshAnims[A];
	MeshAnims[A] = MeshAnims[B];
	MeshAnims[B] = MeshAnim;

	C3DSKINANIM SkinAnim;
	SkinAnim = SkinAnims[A];
	SkinAnims[A] = SkinAnims[B];
	SkinAnims[B] = SkinAnim;

	Root.SwapAnims( A, B );
}

// Takes Src's group Group over, and points Src's bones' use of it at ours.
void C3DMESH::CopyGroup( C3DMESH& Src, int Group )
{
	Root.AddGroup( Src.Root, Group, Groups.Add(Src.Groups[Group]) );
}

void C3DMESH::PruneGroups()
{
	Root.PruneGroups( *this );
}

// Scales each vertex's bone weights so they add up to one.
void C3DMESH::NormalizeWeights()
{
	C3DSARRAY<int> Indices;
	C3DSARRAY<C3DBONE*> Bones;
	Root.MergeVerts();
	for( int v=0; v<Unknown008; v++ )
	{
		Indices.Empty();
		Bones.Empty();
		Root.FindVert( v, Indices, Bones );
		if( !Indices.Num )
			C3DError( "C3DMesh.cpp", __LINE__, "A vert in this model has no influences." );
		float Total = 0.f;
		int i;
		for( i=0; i<Indices.Num; i++ )
			Total += Bones[i]->Weights[Indices[i]];
		for( i=0; i<Indices.Num; i++ )
			Bones[i]->Weights[Indices[i]] /= Total;
	}
}

/*-----------------------------------------------------------------------------
	Files.
-----------------------------------------------------------------------------*/

// A file holding one mesh.
C3DSARRAY<C3DMESH>* C3DLoadMesh( C3DSTRING& FileName )
{
	C3DSARRAY<C3DMESH>* Meshes = new C3DSARRAY<C3DMESH>;
	C3DARCHIVE Ar;
	C3DMESH Mesh;
	if( Ar.OpenRead( FileName ) == 0 )
	{
		Ar.TagStart( C3DSTRING(typeid(C3DMESH).name()) );
		int Unused = 0;
		Ar << Unused;
		Ar << Unused;
		Ar << Unused;
		Ar << Mesh;
		Meshes->Add( Mesh );
		Ar.Close();
	}
	return Meshes;
}

// A file holding an array of meshes.
C3DSARRAY<C3DMESH>* C3DLoadMeshes( C3DSTRING& FileName )
{
	C3DSARRAY<C3DMESH>* Meshes = new C3DSARRAY<C3DMESH>;
	C3DARCHIVE Ar;
	if( Ar.OpenRead( FileName ) == 0 )
	{
		Ar << *Meshes;
		Ar.Close();
	}
	return Meshes;
}

// Returns 1, or 2 if the file couldn't be created. The meshes' animations
// are sorted and their vertex keys packed first.
int C3DSaveMeshes( C3DSTRING& FileName, C3DSTRING& Header, C3DSARRAY<C3DMESH>& Meshes )
{
	C3DARCHIVE Ar;
	if( Ar.OpenWrite( FileName, Header ) == 0 )
	{
		for( int i=0; i<Meshes.Num; i++ )
		{
			Meshes[i].SortAnims();
			for( int j=0; j<Meshes[i].MeshAnims.Num; j++ )
				for( int k=0; k<Meshes[i].MeshAnims[j].Keys.Num; k++ )
					Meshes[i].MeshAnims[j].Keys[k].CalcBounds();
		}
		Ar << Meshes;
		Ar.Close();
		return 1;
	}
	return 2;
}

// Loads a mesh and gives its state the animations of the meshes in
// AnimFiles, retargeted to its skeleton. Animations it already has are
// skipped.
C3DMESHSTATE* C3DLoadMeshState( C3DSTRING& FileName, C3DSARRAY<C3DSTRING>& AnimFiles )
{
	C3DSARRAY<C3DMESH>* Meshes = C3DLoadMeshes( FileName );
	if( !Meshes->Num )
		return NULL;
	C3DMESHSTATE* State = new C3DMESHSTATE;
	State->SetMesh( &(*Meshes)[0] );
	for( int i=0; i<AnimFiles.Num; i++ )
	{
		C3DMESH* Anim = C3DFindMesh( &AnimFiles[i] );
		if( Anim )
		{
			int Missing = 0;
			Anim->Root.Retarget( *State->Mesh, State->Mesh->Root, Missing );
			Anim->RebaseTo( *State->Mesh );
			for( int j=0; j<Anim->AnimInfos.Num; j++ )
			{
				if( State->Mesh->FindAnim( Anim->AnimInfos[j].Name ) < 0 )
				{
					State->Mesh->Root.CopyAnims( Anim->Root, j );
					State->Mesh->AnimInfos.Add( Anim->AnimInfos[j] );
					State->Mesh->MeshAnims.Add();
					State->Mesh->SkinAnims.Add();
				}
			}
		}
	}
	return State;
}
