/*=============================================================================
	C3DBone.h: skeletons. A bone holds the vertices it moves, its
	animation tracks and its children.
=============================================================================*/

#ifndef _INC_C3DBONE
#define _INC_C3DBONE

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"
#include "C3DQuat.h"
#include "C3DCylinder.h"
#include "C3DBox3.h"
#include "C3DAnim.h"

class FArchive;
class C3DMESH;
class C3DMESHSTATE;
class C3DBONESTATE;

/*-----------------------------------------------------------------------------
	C3DBONE.
-----------------------------------------------------------------------------*/

// Receives a message and the context its caller passed along.
typedef void (*C3DREPORTFUNC)( char* Msg, void* Context );

// sizeof 336. Copied with the implicit operator= (C3DMESH relies on it).
class C3DBONE
{
public:
	C3DSTRING Name;
	C3DSARRAY<int> Groups;			// Animation groups the bone takes part in.
	C3DSARRAY<C3DVECT3> Verts;		// The vertices it moves, in its own space.
	C3DSARRAY<float> Weights;		// Their weights.
	C3DSARRAY<int> VertIndices;		// Their indices in the mesh.
	C3DTRMATRIX Pose;				// Current transform.
	C3DTRMATRIX Base;				// Transform at rest, relative to the parent.
	C3DSARRAY<C3DBONEANIM> Anims;	// One per animation.
	C3DSARRAY<C3DBONE> Children;
	C3DBONE* Parent;
	C3DCYLINDER Bounds;
	float MinX, MaxX;				// Joint limits per axis, radians.
	float MinY, MaxY;
	float MinZ, MaxZ;
	C3DSARRAY<int> FxBoneVerts;		// Vertices of the bone that are mesh effect vertices,
	C3DSARRAY<int> FxMeshVerts;		// and their indices in the mesh's list.

	C3DBONE();
	~C3DBONE();

	// Animation.
	void PrepareAnims( C3DMESH& Mesh, int Anim );
	void Rebase( C3DMESH& Mesh, C3DBONESTATE& State );
	void Animate( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DBONE* Src, int Alt, C3DTRMATRIX& Parent );
	void Skin( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent );
	void SkinRange( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, int Min, int Max );
	void SkinRange( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, C3DSARRAY<C3DVECT3>& Out, C3DBOX3& Box, int Min, int Max );
	void SkinFx( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent );
	void SkinBuffer( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, BYTE* Buffer, int Stride, C3DBOX3& Box, C3DTRMATRIX& BoxParent, int Min, int Max );
	void CountKeys( int Anim, int& Count );
	C3DTRMATRIX GetAnimMatrix( C3DANIMINFO& Info, int Anim, float Frame );
	void CopyAnims( C3DBONE& Src, int Anim );
	void CopyAnim( C3DBONE& Src, int From, int To );
	void RebaseTo( C3DMESH& Mesh, C3DBONE& Root );
	void AlignTo( C3DMESH& Mesh, C3DBONE& Root );
	void AlignToExceptThumbs( C3DMESH& Mesh, C3DBONE& Root );
	void Retarget( C3DMESH& Mesh, C3DBONE& Root, int& Missing );
	void TakePose( C3DMESH& Mesh, C3DBONE& Root );
	void TakePoseExceptThumbs( C3DMESH& Mesh, C3DBONE& Root );
	void Reparent( C3DMESH& Mesh, C3DBONE& Src, C3DBONE& Dst );
	void EmptyAnims( int Anim );
	void RemoveAnim( int Anim );
	void Orient( C3DMESH& Mesh, C3DVECT3* Dir, float* Roll, C3DTRMATRIX* M );
	void Roll( float Degrees );
	void Turn( C3DTRMATRIX& M );
	void OrientAll( C3DMESH& Mesh, C3DVECT3* Dir, float* Roll, C3DTRMATRIX* M );
	void OrientToChildren( C3DMESH& Mesh );
	void GetWorld( C3DTRMATRIX& M );
	void FitBounds();
	void FitBoundsToBranch();
	void IncludeIn( C3DBONE& Owner, C3DTRMATRIX& Parent );
	void ScaleSkeleton( C3DMESH& Mesh, float X, float Y, float Z, C3DTRMATRIX& Parent );
	int CountBones();
	void RemapVerts( int* Map );
	void Reset( int NumAnims );
	void CopySkin( C3DBONE& Root );
	void SwapAnims( int A, int B );
	void EmptyVerts();
	void AddGroup( C3DBONE& Root, int Group, int NewGroup );
	void PruneGroups( C3DMESH& Mesh );
	void MergeVerts();
	int FindVert( int Vert, C3DSARRAY<int>& Entries, C3DSARRAY<C3DBONE*>& Bones );
	void FlagStaticKeys( C3DMESH& Mesh );
	void FindFxVerts( C3DMESH& Mesh );
	void SetParent( C3DBONE* NewParent );
	void Refresh( int Unused );
	void GetAnimWorld( C3DTRMATRIX& M, C3DANIMINFO& Info, int Anim, float Frame );
	void Flatten( C3DMESH& Mesh );

	C3DBONE* FindBone( C3DSTRING& BoneName );
	void CompareHierarchy( C3DBONE& Dest, C3DREPORTFUNC Report, void* Context );
};

FArchive& operator<<( FArchive& Ar, C3DBONE& B );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONE& B );

#endif
