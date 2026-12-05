/*=============================================================================
	C3DBone.cpp: skeletons.
=============================================================================*/

#include "C3DPrivate.h"


#include <typeinfo>
#include "C3DBone.h"
#include "C3DCompQuat.h"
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

#define C3DABS(a)		((a) >= 0.f ? (a) : -(a))
#define C3DDEG2RAD		0.017453292f

/*-----------------------------------------------------------------------------
	C3DBONE.
-----------------------------------------------------------------------------*/

C3DBONE::C3DBONE()
{
	Groups.Init( 8, 1 );
	Groups[0] = 0;
	Verts.Init( 20, 0 );
	Weights.Init( 20, 0 );
	VertIndices.Init( 20, 0 );
	Anims.Init( 10, 0 );
	Children.Init( 4, 0 );
	Parent = NULL;
	FxBoneVerts.Init( 1, 0 );
	FxMeshVerts.Init( 1, 0 );
	MinX = -0.5235988f;
	MaxX = 0.5235988f;
	MinY = -0.5235988f;
	MaxY = 0.5235988f;
	MinZ = -0.5235988f;
	MaxZ = 0.5235988f;
}

C3DBONE::~C3DBONE()
{
}

// Sets every animation's keys up for its anim info: all of them, or only
// Anim.
void C3DBONE::PrepareAnims( C3DMESH& Mesh, int Anim )
{
	if( Anim == -1 )
	{
		for( int i=0; i<Anims.Num; i++ )
			Anims[i].Prepare( Mesh.AnimInfos[i] );
	}
	else Anims[Anim].Prepare( Mesh.AnimInfos[Anim] );
	for( int i=0; i<Children.Num; i++ )
		Children[i].PrepareAnims( Mesh, Anim );
}

// Makes the state's current transform the rest pose: the keys are moved
// into the new base's space.
void C3DBONE::Rebase( C3DMESH& Mesh, C3DBONESTATE& State )
{
	C3DTRMATRIX World = State.Local * Base;
	for( int a=0; a<Anims.Num; a++ )
	{
		int k;
		for( k=0; k<Anims[a].PosKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
			T.SetTranslation( Pos );
			T = T * Base * C3DInverse( World );
			Anims[a].PosKeys[k].Pos = T.GetTranslation();
		}
		for( k=0; k<Anims[a].RotKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DQUAT Q;
			Q = Anims[a].RotKeys[k].Rot;
			Q.ToMatrix( T );
			T = T * Base * C3DInverse( World );
			C3DVECT3 Pos, Scale;
			C3DQUAT Rot;
			C3DDecompose( T, Pos, Rot, Scale );
			Anims[a].RotKeys[k].Rot = Rot;
		}
		Anims[a].Prepare( Mesh.AnimInfos[a] );
	}
	Base = World;
	for( int i=0; i<Children.Num; i++ )
		Children[i].Rebase( Mesh, State.Children[i] );
}

// Poses the bone from the animation group that drives it (Src is the
// matching bone of the mesh the group plays, Alt that mesh), skins its
// vertices and recurses.
void C3DBONE::Animate( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DBONE* Src, int Alt, C3DTRMATRIX& Parent )
{
	int i, g;
	C3DBONE* From = Src;
	int FromAlt = Alt;
	State.Group = -1;
	State.OverlayGroup = -1;
	for( g=MeshState.Mesh->Groups.Num-1; g>=0; g-- )
	{
		if( State.Group != -1 )
			break;
		if( MeshState.Groups[g].Name == "NONACTIVE" )
			continue;
		for( i=0; i<Groups.Num; i++ )
		{
			if( Groups[i] == g )
			{
				if( MeshState.Groups[g].Mode == 6 )
				{
					if( State.OverlayGroup == -1 )
						State.OverlayGroup = g;
				}
				else State.Group = g;
				break;
			}
		}
	}
	if( State.Group == -1 )
	{
		if( State.OverlayGroup == -1 )
		{
			State.Local.Identity();
			State.Group = 0;
			From = this;
		}
	}
	else
	{
		C3DANIMGROUPSTATE& GS = MeshState.Groups[State.Group];
		C3DMESH* Mesh = GS.Alt == 0 ? MeshState.Mesh : MeshState.Mesh->AltMeshes[GS.Alt-1].Mesh;
		if( GS.Alt != Alt )
		{
			From = GS.Alt == 0 ? this : Mesh->Root.FindBone( Name );
			FromAlt = GS.Alt;
			if( !From )
				return;
		}
		else if( !Src )
			From = GS.Alt == 0 ? this : Mesh->Root.FindBone( Name );
		C3DVECT3 Scale( 1.f, 1.f, 1.f );
		C3DVECT3 Pos( 0.f, 0.f, 0.f );
		C3DQUAT Rot;
		Rot.x = Rot.y = Rot.z = 0.f;
		Rot.w = 1.f;
		From->Anims[GS.Anim].GetKey( Mesh->AnimInfos[GS.Anim], GS.Frame, Scale, Rot, Pos );
		float T = MeshState.Mesh->Unknown264 / Mesh->Unknown264;
		Pos.x *= T;
		Pos.y *= T;
		Pos.z *= T;
		if( GS.Mode == 2 || GS.Mode == 4 || GS.Mode == 5 || State.OverlayGroup != -1 )
		{
			State.Rot.MakeClosest( Rot );
			if( GS.Unknown40 != 1 )
			{
				if( State.OverlayGroup != -1 )
				{
					C3DANIMGROUPSTATE& OS = MeshState.Groups[State.OverlayGroup];
					T = (OS.BlendFrame - OS.BlendStart) / (OS.BlendEnd - OS.BlendStart);
				}
				else T = (GS.BlendFrame - GS.BlendStart) / (GS.BlendEnd - GS.BlendStart);
				Pos = (1.0 - T) * State.Pos + Pos * T;
				Rot = C3DSlerp( State.Rot, Rot, T );
			}
		}
		State.Pos = Pos;
		State.Rot = Rot;
		State.Scale = Scale;
		Rot.ToMatrix( State.Local );
		State.Local.SetTranslation( Pos );
	}

	C3DTRMATRIX M = State.Local * Base * Parent;
	for( g=1; g<MeshState.Mesh->Groups.Num; g++ )
	{
		C3DANIMGROUPSTATE& GS = MeshState.Groups[g];
		if( !GS.Target || GS.Target->Bone != this )
			continue;
		if( GS.Mode == 5 || GS.Mode == 2 || GS.Mode == 4 )
		{
			float B = GS.BlendFrame / GS.BlendEnd;
			if( B > GS.Blend )
				GS.Blend = B;
		}
		else if( GS.Mode == 6 )
		{
			float B = 1.0 - GS.BlendFrame / GS.BlendEnd;
			if( B < GS.Blend )
				GS.Blend = B;
		}
		if( GS.Blend != 0.0 )
		{
			C3DTRMATRIX Old = State.Local;
			State.Constrain( GS.TargetX, GS.TargetY, GS.TargetZ, M );
			if( GS.Blend != 1.0 )
			{
				C3DVECT3 OldPos, OldScale, NewPos, NewScale;
				C3DQUAT OldRot, NewRot, Q;
				C3DDecompose( Old, OldPos, OldRot, OldScale );
				C3DDecompose( State.Local, NewPos, NewRot, NewScale );
				OldRot.MakeClosest( NewRot );
				Q = C3DSlerp( OldRot, NewRot, GS.Blend );
				Q.ToMatrix( State.Local );
				State.Local.SetTranslation( OldPos );
			}
			M = State.Local * Base * Parent;
		}
		break;
	}

	for( i=0; i<FxBoneVerts.Num; i++ )
	{
		int j = FxBoneVerts.Data[i];
		MeshState.FxVerts[FxMeshVerts[i]] += Weights[j] * (Verts[j] * M);
	}

	if( From->Children.Num == 0 )
		return;
	for( i=0; i<Children.Num; i++ )
	{
		if( Children.Num == From->Children.Num )
			Children[i].Animate( State.Children[i], MeshState, &From->Children[i], FromAlt, M );
		else
		{
			int j;
			for( j=0; j<From->Children.Num; j++ )
			{
				if( From->Children[j].Name == Children[i].Name )
				{
					Children[i].Animate( State.Children[i], MeshState, &From->Children[j], FromAlt, M );
					break;
				}
			}
			if( j == From->Children.Num )
				Children[i].Skin( State.Children[i], MeshState, M );
		}
	}
}

// A bone no animation drives: the rest pose, skinned and recursed.
void C3DBONE::Skin( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent )
{
	State.Local.Identity();
	State.Group = 0;
	C3DTRMATRIX M = Base * Parent;
	int i;
	for( i=0; i<FxBoneVerts.Num; i++ )
	{
		int j = FxBoneVerts[i];
		MeshState.FxVerts[FxMeshVerts[i]] += Weights[j] * (Verts[j] * M);
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].Skin( State.Children[i], MeshState, M );
}

// Adds the keys of animation Anim in this branch to Count.
void C3DBONE::CountKeys( int Anim, int& Count )
{
	if( Anim >= Anims.Num )
	{
		Count = 0;
		return;
	}
	Count += Anims[Anim].PosKeys.Num + Anims[Anim].RotKeys.Num;
	for( int i=0; i<Children.Num; i++ )
		Children[i].CountKeys( Anim, Count );
}

// Skins the vertices whose mesh indices lie in Min..Max (VertIndices is
// sorted) into the state's range buffer.
void C3DBONE::SkinRange( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, int Min, int Max )
{
	C3DTRMATRIX M = State.Local * Base * Parent;
	int i, Last;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] > Max )
			break;
	Last = i - 1;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] >= Min )
			break;
	if( Last >= i )
	{
		C3DVECT3* V = &Verts[i];
		float* W = &Weights[i];
		for( ; i<=Last; i++ )
			MeshState.Verts[VertIndices[i]] += *W++ * (*V++ * M);
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].SkinRange( State.Children[i], MeshState, M, Min, Max );
}

// The same into Out (indexed from Min), growing Box by the bone positions.
void C3DBONE::SkinRange( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, C3DSARRAY<C3DVECT3>& Out, C3DBOX3& Box, int Min, int Max )
{
	C3DTRMATRIX M = State.Local * Base * Parent;
	int i, Last;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] > Max )
			break;
	Last = i - 1;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] >= Min )
			break;
	if( Last >= i )
	{
		C3DVECT3* V = &Verts[i];
		float* W = &Weights[i];
		for( ; i<=Last; i++ )
			Out[VertIndices[i] - Min] += *W++ * (*V++ * M);
	}
	if( VertIndices.Num > 0 || Children.Num == 0 )
		Box += M.GetTranslation();
	for( i=0; i<Children.Num; i++ )
		Children[i].SkinRange( State.Children[i], MeshState, M, Out, Box, Min, Max );
}

// Skins the mesh's effect vertices.
void C3DBONE::SkinFx( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent )
{
	C3DTRMATRIX M = State.Local * Base * Parent;
	int i;
	for( i=0; i<VertIndices.Num; i++ )
		for( int j=0; j<MeshState.Mesh->FxVerts.Num; j++ )
			if( VertIndices[i] == MeshState.Mesh->FxVerts[j] )
				MeshState.FxVerts[j] += Weights[i] * (Verts[i] * M);
	for( i=0; i<Children.Num; i++ )
		Children[i].SkinFx( State.Children[i], MeshState, M );
}

// Skins into a vertex buffer of any stride (Min..Max as SkinRange), growing
// Box by the bone positions and the extra vertices.
void C3DBONE::SkinBuffer( C3DBONESTATE& State, C3DMESHSTATE& MeshState, C3DTRMATRIX& Parent, BYTE* Buffer, int Stride, C3DBOX3& Box, C3DTRMATRIX& BoxParent, int Min, int Max )
{
	C3DTRMATRIX W = State.Local * Base;
	C3DTRMATRIX M = W * Parent;
	C3DTRMATRIX B = W * BoxParent;
	int i, Last;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] > Max )
			break;
	Last = i - 1;
	for( i=0; i<VertIndices.Num; i++ )
		if( VertIndices[i] >= Min )
			break;
	if( Last >= i )
	{
		C3DVECT3* V = &Verts[i];
		float* Weight = &Weights[i];
		int* Index = &VertIndices[i];
		for( ; i<=Last; i++ )
			*(C3DVECT3*)(Buffer + *Index++ * Stride) += *Weight++ * (*V++ * M);
	}
	if( VertIndices.Num > 0 || Children.Num == 0 )
		Box += B.GetTranslation();
	for( i=0; i<FxBoneVerts.Num; i++ )
	{
		int j = FxBoneVerts[i];
		Box += Verts[j] * B;
	}
	for( i=0; i<Children.Num; i++ )
	{
		C3DBONESTATE& Child = State.Children[i];
		Children[i].SkinBuffer( Child, MeshState, M, Buffer, Stride, Box, B, Min, Max );
	}
}

// The bone's transform for animation Anim at Frame.
C3DTRMATRIX C3DBONE::GetAnimMatrix( C3DANIMINFO& Info, int Anim, float Frame )
{
	C3DVECT3 Scale( 1.f, 1.f, 1.f );
	C3DVECT3 Pos( 0.f, 0.f, 0.f );
	C3DQUAT Rot;
	Rot.x = Rot.y = Rot.z = 0.f;
	Rot.w = 1.f;
	Anims[Anim].GetKey( Info, Frame, Scale, Rot, Pos );
	C3DTRMATRIX M;
	Rot.ToMatrix( M );
	M.SetTranslation( Pos );
	return M;
}

// Appends the animations of the bone with this name in Src (all, or only
// Anim); bones Src lacks get empty ones.
void C3DBONE::CopyAnims( C3DBONE& Src, int Anim )
{
	int i;
	C3DBONE* From = Src.FindBone( Name );
	if( From )
	{
		if( Anim == -1 )
			Anims += From->Anims;
		else Anims.Add( From->Anims[Anim] );
	}
	else
	{
		for( i=Src.Anims.Num; i>0; i-- )
			Anims.Add();
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].CopyAnims( Src, Anim );
}

// Overwrites animation To with animation From of the bone with this name
// in Src.
void C3DBONE::CopyAnim( C3DBONE& Src, int From, int To )
{
	C3DBONE* Bone = Src.FindBone( Name );
	if( Bone )
		Anims[To] = Bone->Anims[From];
	for( int i=0; i<Children.Num; i++ )
		Children[i].CopyAnim( Src, From, To );
}

// Takes the rest transform of the bone with this name in Root, moving the
// keys into the new space.
void C3DBONE::RebaseTo( C3DMESH& Mesh, C3DBONE& Root )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( Other )
	{
		C3DTRMATRIX World = Other->Base;
		for( int a=0; a<Anims.Num; a++ )
		{
			int k;
			for( k=0; k<Anims[a].PosKeys.Num; k++ )
			{
				C3DTRMATRIX T;
				C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
				T.SetTranslation( Pos );
				T = T * Base * C3DInverse( World );
				Anims[a].PosKeys[k].Pos = T.GetTranslation();
			}
			for( k=0; k<Anims[a].RotKeys.Num; k++ )
			{
				C3DTRMATRIX T;
				C3DQUAT Q;
				Q = Anims[a].RotKeys[k].Rot;
				Q.ToMatrix( T );
				T = T * Base * C3DInverse( World );
				C3DVECT3 Pos, Scale;
				C3DQUAT Rot;
				C3DDecompose( T, Pos, Rot, Scale );
				Anims[a].RotKeys[k].Rot = Rot;
			}
			Anims[a].Prepare( Mesh.AnimInfos[a] );
		}
		Base = World;
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].RebaseTo( Mesh, Root );
}

// Takes only the rest rotation of the bone with this name in Root.
void C3DBONE::AlignTo( C3DMESH& Mesh, C3DBONE& Root )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( Other )
	{
		C3DTRMATRIX World = Base;
		World.ClearRotation();
		World.RemoveScale();
		C3DTRMATRIX Rot = Other->Base;
		Rot.RemoveScale();
		Rot.ClearTranslation();
		World = Rot * World;
		for( int a=0; a<Anims.Num; a++ )
		{
			int k;
			for( k=0; k<Anims[a].PosKeys.Num; k++ )
			{
				C3DTRMATRIX T;
				C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
				T.SetTranslation( Pos );
				T = T * Base * C3DInverse( World );
				Anims[a].PosKeys[k].Pos = T.GetTranslation();
			}
			for( k=0; k<Anims[a].RotKeys.Num; k++ )
			{
				C3DTRMATRIX T;
				C3DQUAT Q;
				Q = Anims[a].RotKeys[k].Rot;
				Q.ToMatrix( T );
				T = T * Base * C3DInverse( World );
				C3DVECT3 Pos, Scale;
				C3DQUAT Rot;
				C3DDecompose( T, Pos, Rot, Scale );
				Anims[a].RotKeys[k].Rot = Rot;
			}
			Anims[a].Prepare( Mesh.AnimInfos[a] );
		}
		Base = World;
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].AlignTo( Mesh, Root );
}

// AlignTo, leaving the thumbs as they are.
void C3DBONE::AlignToExceptThumbs( C3DMESH& Mesh, C3DBONE& Root )
{
	if( Name != "Thumb1-L" && Name != "Thumb2-L" && Name != "Thumb1-R" && Name != "Thumb2-R" )
	{
		C3DBONE* Other = Root.FindBone( Name );
		if( Other )
		{
			C3DTRMATRIX World = Base;
			World.ClearRotation();
			World.RemoveScale();
			C3DTRMATRIX Rot = Other->Base;
			Rot.RemoveScale();
			Rot.ClearTranslation();
			World = Rot * World;
			for( int a=0; a<Anims.Num; a++ )
			{
				int k;
				for( k=0; k<Anims[a].PosKeys.Num; k++ )
				{
					C3DTRMATRIX T;
					C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
					T.SetTranslation( Pos );
					T = T * Base * C3DInverse( World );
					Anims[a].PosKeys[k].Pos = T.GetTranslation();
				}
				for( k=0; k<Anims[a].RotKeys.Num; k++ )
				{
					C3DTRMATRIX T;
					C3DQUAT Q;
					Q = Anims[a].RotKeys[k].Rot;
					Q.ToMatrix( T );
					T = T * Base * C3DInverse( World );
					C3DVECT3 Pos, Scale;
					C3DQUAT Rot;
					C3DDecompose( T, Pos, Rot, Scale );
					Anims[a].RotKeys[k].Rot = Rot;
				}
				Anims[a].Prepare( Mesh.AnimInfos[a] );
			}
			Base = World;
		}
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].AlignToExceptThumbs( Mesh, Root );
}

// Moves the rest pose to that of the bone with this name in Root (whose
// pose differs from ours by Pose), reorienting the keys; sets Missing when
// Root lacks the bone.
void C3DBONE::Retarget( C3DMESH& Mesh, C3DBONE& Root, int& Missing )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( !Other )
		Missing = 1;
	else
	{
		C3DTRMATRIX M = C3DInverse( Pose ) * Other->Pose * Base;
		Orient( Mesh, 0, NULL, &M );
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].Retarget( Mesh, Root, Missing );
}

// Takes the pose of the bone with this name in Root.
void C3DBONE::TakePose( C3DMESH& Mesh, C3DBONE& Root )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( Other )
	{
		C3DTRMATRIX M = C3DInverse( Pose ) * Other->Pose * Base;
		Orient( Mesh, 0, NULL, &M );
		Pose = Other->Pose;
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].TakePose( Mesh, Root );
}

// TakePose, leaving the thumbs as they are.
void C3DBONE::TakePoseExceptThumbs( C3DMESH& Mesh, C3DBONE& Root )
{
	if( Name != "Thumb1-L" && Name != "Thumb2-L" && Name != "Thumb1-R" && Name != "Thumb2-R" )
	{
		C3DBONE* Other = Root.FindBone( Name );
		if( Other )
		{
			C3DTRMATRIX M = C3DInverse( Pose ) * Other->Pose * Base;
			Orient( Mesh, 0, NULL, &M );
			Pose = Other->Pose;
		}
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].TakePoseExceptThumbs( Mesh, Root );
}

// Where the bone with this name in Src hangs from another parent, makes
// our rest transform relative to the bone of that name in Dst.
void C3DBONE::Reparent( C3DMESH& Mesh, C3DBONE& Src, C3DBONE& Dst )
{
	C3DBONE* Other = Src.FindBone( Name );
	if( Parent && Parent->Name != Other->Parent->Name )
	{
		C3DTRMATRIX Theirs, Mine;
		C3DBONE* Bone = Dst.FindBone( Other->Parent->Name );
		Bone->GetWorld( Theirs );
		GetWorld( Mine );
		Base = Mine * C3DInverse( Theirs );
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].Reparent( Mesh, Src, Dst );
}

// Empties the keys of every animation, or of Anim.
void C3DBONE::EmptyAnims( int Anim )
{
	int i;
	if( Anim == -1 )
	{
		for( i=0; i<Anims.Num; i++ )
			Anims[i].Empty();
		for( i=0; i<Children.Num; i++ )
			Children[i].EmptyAnims( -1 );
		return;
	}
	if( Anim < Anims.Num )
	{
		Anims[Anim].Empty();
		for( i=0; i<Children.Num; i++ )
			Children[i].EmptyAnims( Anim );
	}
}

// Removes every animation, or Anim.
void C3DBONE::RemoveAnim( int Anim )
{
	int i;
	if( Anim == -1 )
	{
		Anims.Empty();
		for( i=0; i<Children.Num; i++ )
			Children[i].RemoveAnim( -1 );
		return;
	}
	if( Anim < Anims.Num )
	{
		Anims.Remove( Anim );
		for( i=0; i<Children.Num; i++ )
			Children[i].RemoveAnim( Anim );
	}
}

// Turns the bone's own space: by M (a new rest transform), or so that its
// Z axis points along Dir, at its children, or at the middle of its
// vertices, then rolled by Roll. The vertices, keys and children's rest
// transforms are moved so that nothing changes on screen.
void C3DBONE::Orient( C3DMESH& Mesh, C3DVECT3* Dir, float* Roll, C3DTRMATRIX* M )
{
	C3DVECT3 V( 0.f, 0.f, 0.f );
	C3DTRMATRIX R;
	int i;
	if( M )
		R = *M * C3DInverse( Base );
	else
	{
		if( !Dir )
		{
			if( Children.Num > 0 )
			{
				for( i=0; i<Children.Num; i++ )
					V += C3DNormalize( Children[0].Base.Row(3) );
			}
			else if( Verts.Num > 0 )
			{
				C3DBOX3 Box;
				Box.AddPoints( Verts.Data, Verts.Num, NULL );
				V = Box.GetCentre();
			}
		}
		else
		{
			V = *Dir;
			C3DTRMATRIX W;
			GetWorld( W );
			W = C3DInverse( W );
			V = C3DRotate( V, W );
		}
		if( C3DABS(V.x) <= 0.05 && C3DABS(V.y) <= 0.05 && C3DABS(V.z) <= 0.05 )
		{
			V.x = 1.f;
			V.y = 0.f;
			V.z = 0.f;
		}
		V = C3DNormalize( V );
		C3DVECT3 Z( 0.f, 0.f, 1.f );
		R = C3DRotationBetween( Z, V );
		if( Roll )
		{
			C3DTRMATRIX RZ = C3DRotationZ( *Roll );
			R = RZ * R;
		}
	}
	for( i=0; i<Verts.Num; i++ )
		Verts[i] = Verts[i] * C3DInverse( R );
	for( int a=0; a<Anims.Num; a++ )
	{
		int k;
		for( k=0; k<Anims[a].PosKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
			T.SetTranslation( Pos );
			T = R * T * C3DInverse( R );
			Anims[a].PosKeys[k].Pos = T.GetTranslation();
		}
		for( k=0; k<Anims[a].RotKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DQUAT Q;
			Q = Anims[a].RotKeys[k].Rot;
			Q.ToMatrix( T );
			T = R * T * C3DInverse( R );
			C3DVECT3 Pos, Scale;
			C3DQUAT Rot;
			C3DDecompose( T, Pos, Rot, Scale );
			Anims[a].RotKeys[k].Rot = Rot;
		}
		Anims[a].Prepare( Mesh.AnimInfos[a] );
	}
	Base = R * Base;
	for( i=0; i<Children.Num; i++ )
		Children[i].Base = Children[i].Base * C3DInverse( R );
}

// Turns the bone's own space about its Z axis, in degrees. The vertices,
// keys, pose and children's rest transforms are moved along. Nothing in
// Miles calls it or Turn.
void C3DBONE::Roll( float Degrees )
{
	C3DTRMATRIX R = C3DRotationZ( Degrees * C3DDEG2RAD );
	int i;
	for( i=0; i<Verts.Num; i++ )
		Verts[i] = Verts[i] * C3DInverse( R );
	for( int a=0; a<Anims.Num; a++ )
	{
		int k;
		for( k=0; k<Anims[a].PosKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
			T.SetTranslation( Pos );
			T = R * T * C3DInverse( R );
			Anims[a].PosKeys[k].Pos = T.GetTranslation();
		}
		for( k=0; k<Anims[a].RotKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DQUAT Q;
			Q = Anims[a].RotKeys[k].Rot;
			Q.ToMatrix( T );
			T = R * T * C3DInverse( R );
			C3DVECT3 Pos, Scale;
			C3DQUAT Rot;
			C3DDecompose( T, Pos, Rot, Scale );
			Anims[a].RotKeys[k].Rot = Rot;
		}
	}
	Base = R * Base;
	Pose = R * Pose;
	for( i=0; i<Children.Num; i++ )
		Children[i].Base = Children[i].Base * C3DInverse( R );
}

// The same by any transform.
void C3DBONE::Turn( C3DTRMATRIX& M )
{
	C3DTRMATRIX R = M;
	int i;
	for( i=0; i<Verts.Num; i++ )
		Verts[i] = Verts[i] * C3DInverse( R );
	for( int a=0; a<Anims.Num; a++ )
	{
		int k;
		for( k=0; k<Anims[a].PosKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DVECT3 Pos = Anims[a].PosKeys[k].Pos;
			T.SetTranslation( Pos );
			T = R * T * C3DInverse( R );
			Anims[a].PosKeys[k].Pos = T.GetTranslation();
		}
		for( k=0; k<Anims[a].RotKeys.Num; k++ )
		{
			C3DTRMATRIX T;
			C3DQUAT Q;
			Q = Anims[a].RotKeys[k].Rot;
			Q.ToMatrix( T );
			T = R * T * C3DInverse( R );
			C3DVECT3 Pos, Scale;
			C3DQUAT Rot;
			C3DDecompose( T, Pos, Rot, Scale );
			Anims[a].RotKeys[k].Rot = Rot;
		}
	}
	Base = R * Base;
	Pose = R * Pose;
	for( i=0; i<Children.Num; i++ )
		Children[i].Base = Children[i].Base * C3DInverse( R );
}

// Orient on every bone of the branch.
void C3DBONE::OrientAll( C3DMESH& Mesh, C3DVECT3* Dir, float* Roll, C3DTRMATRIX* M )
{
	Orient( Mesh, Dir, Roll, M );
	for( int i=0; i<Children.Num; i++ )
		Children[i].OrientAll( Mesh, Dir, Roll, M );
}

// Points every bone of the branch at its children, except the cylinder
// helper.
void C3DBONE::OrientToChildren( C3DMESH& Mesh )
{
	if( Name != "Cylinder01" )
		Orient( Mesh, NULL, NULL, NULL );
	for( int i=0; i<Children.Num; i++ )
		Children[i].OrientToChildren( Mesh );
}

// M times the rest transforms from here up to the root.
void C3DBONE::GetWorld( C3DTRMATRIX& M )
{
	M = M * Base;
	for( C3DBONE* B=Parent; B; B=B->Parent )
		M = M * B->Base;
}

// Fits each bone's bounding cylinder round its origin, its children's
// origins and its vertices.
void C3DBONE::FitBounds()
{
	int i;
	Bounds.Reset();
	C3DVECT3 Origin( 0.f, 0.f, 0.f );
	Bounds.Include( Origin );
	for( i=0; i<Children.Num; i++ )
		Bounds.Include( Children[i].Base.Row(3) );
	for( i=0; i<Verts.Num; i++ )
		Bounds.Include( Verts[i] );
	if( Bounds.Cylinder.RadiusSq == 0.0 )
		Bounds.Cylinder.RadiusSq = 1.f;
	for( i=0; i<Children.Num; i++ )
		Children[i].FitBounds();
}

// Grows the bounding cylinder round the origins of all the bones below.
void C3DBONE::FitBoundsToBranch()
{
	C3DTRMATRIX M;
	for( int i=0; i<Children.Num; i++ )
		Children[i].IncludeIn( *this, M );
}

void C3DBONE::IncludeIn( C3DBONE& Owner, C3DTRMATRIX& Parent )
{
	C3DTRMATRIX M = Base * Parent;
	Owner.Bounds.Include( M.GetTranslation() );
	for( int i=0; i<Children.Num; i++ )
		Children[i].IncludeIn( Owner, M );
}

// Scales the skeleton's bone offsets and position keys, measured in the
// space of the first animation's first frame.
void C3DBONE::ScaleSkeleton( C3DMESH& Mesh, float X, float Y, float Z, C3DTRMATRIX& Parent )
{
	int i;
	C3DTRMATRIX M = Base * Parent;
	if( Anims.Num )
	{
		C3DTRMATRIX First;
		First = GetAnimMatrix( Mesh.AnimInfos[0], 0, 0.f );
		Parent = First * Parent;
	}
	M.ClearTranslation();
	C3DTRMATRIX Inv = C3DInverse( M );
	for( i=0; i<Anims.Num; i++ )
		Anims[i].ScalePositions( X, Y, Z );
	for( i=0; i<Children.Num; i++ )
	{
		C3DVECT3 V = Children[i].Base.GetTranslation();
		V = V * M;
		V.x *= X;
		V.y *= Y;
		V.z *= Z;
		V = V * Inv;
		Children[i].Base.SetTranslation( V );
		Children[i].ScaleSkeleton( Mesh, X, Y, Z, M );
	}
}

// The number of bones below this one.
int C3DBONE::CountBones()
{
	int Count = Children.Num;
	for( int i=0; i<Children.Num; i++ )
		Count += Children[i].CountBones();
	return Count;
}

// Renumbers the vertex indices through Map and sorts them again.
void C3DBONE::RemapVerts( int* Map )
{
	int i;
	for( i=0; i<VertIndices.Num; i++ )
		VertIndices[i] = Map[VertIndices[i]];
	if( Verts.Num == VertIndices.Num && Weights.Num == VertIndices.Num )
	{
		for( i=0; i<VertIndices.Num-1; i++ )
		{
			for( int j=i+1; j<VertIndices.Num; j++ )
			{
				if( VertIndices[j] < VertIndices[i] )
				{
					int Index = VertIndices[i];
					VertIndices[i] = VertIndices[j];
					VertIndices[j] = Index;
					C3DVECT3 Vert = Verts[i];
					Verts[i] = Verts[j];
					Verts[j] = Vert;
					float Weight = Weights[i];
					Weights[i] = Weights[j];
					Weights[j] = Weight;
				}
			}
		}
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].RemapVerts( Map );
}

// Drops the vertices and animations, leaving NumAnims empty ones.
void C3DBONE::Reset( int NumAnims )
{
	Groups.Empty();
	Groups.Add();
	Groups[0] = 0;
	Verts.Empty();
	Weights.Empty();
	VertIndices.Empty();
	Anims.Empty();
	Anims.Init( 10, NumAnims );
	for( int i=0; i<Children.Num; i++ )
		Children[i].Reset( NumAnims );
}

// Copies the vertices and animations of the bone with this name in Root.
void C3DBONE::CopySkin( C3DBONE& Root )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( Other )
	{
		Groups = Other->Groups;
		Verts = Other->Verts;
		Weights = Other->Weights;
		VertIndices = Other->VertIndices;
		Anims = Other->Anims;
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].CopySkin( Root );
}

// Exchanges animations A and B.
void C3DBONE::SwapAnims( int A, int B )
{
	C3DBONEANIM Swap;
	Swap = Anims[A];
	Anims[A] = Anims[B];
	Anims[B] = Swap;
	for( int i=0; i<Children.Num; i++ )
		Children[i].SwapAnims( A, B );
}

// Drops the vertices.
void C3DBONE::EmptyVerts()
{
	Verts.Empty();
	Weights.Empty();
	VertIndices.Empty();
	for( int i=0; i<Children.Num; i++ )
		Children[i].EmptyVerts();
}

// Puts each bone in group NewGroup if the bone with its name in Root is in
// group Group (other than the first).
void C3DBONE::AddGroup( C3DBONE& Root, int Group, int NewGroup )
{
	C3DBONE* Other = Root.FindBone( Name );
	if( Other )
	{
		int i;
		for( i=1; i<Other->Groups.Num; i++ )
			if( Other->Groups[i] == Group )
				break;
		if( i != Other->Groups.Num )
			Groups.Add( NewGroup );
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].AddGroup( Root, Group, NewGroup );
}

// Drops repeated groups and groups the mesh doesn't have.
void C3DBONE::PruneGroups( C3DMESH& Mesh )
{
	int i;
	for( int g=0; g<Mesh.Groups.Num; g++ )
	{
		bool Found = false;
		for( i=0; i<Groups.Num && !Found; i++ )
			if( Groups[i] == g )
				Found = true;
		if( Found )
		{
			for( ; i<Groups.Num; i++ )
			{
				if( Groups[i] == g )
				{
					Groups.Remove( i );
					i--;
				}
			}
		}
	}
	for( i=0; i<Groups.Num; i++ )
	{
		if( Groups[i] >= Mesh.Groups.Num )
		{
			Groups.Remove( i );
			i--;
		}
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].PruneGroups( Mesh );
}

// Merges entries for the same mesh vertex (weighted) and drops entries of
// negligible weight.
void C3DBONE::MergeVerts()
{
	int i, j;
	for( i=0; i<VertIndices.Num; i++ )
	{
		for( j=i+1; j<VertIndices.Num; j++ )
		{
			if( VertIndices[i] == VertIndices[j] )
			{
				Verts[i] = (Weights[i] / (Weights[i] + Weights[j])) * Verts[i] + (Weights[j] / (Weights[i] + Weights[j])) * Verts[j];
				Weights[i] += Weights[j];
				Verts.Remove( j );
				Weights.Remove( j );
				VertIndices.Remove( j );
				j--;
			}
		}
	}
	for( i=0; i<VertIndices.Num; i++ )
	{
		if( Weights[i] < 0.05 )
		{
			Verts.Remove( i );
			Weights.Remove( i );
			VertIndices.Remove( i );
			i--;
		}
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].MergeVerts();
}

// Lists the bones that move mesh vertex Vert and the entries they hold
// for it; returns the most any one bone holds.
int C3DBONE::FindVert( int Vert, C3DSARRAY<int>& Entries, C3DSARRAY<C3DBONE*>& Bones )
{
	int Count = 0;
	int i;
	for( i=0; i<VertIndices.Num; i++ )
	{
		if( VertIndices[i] == Vert )
		{
			Count++;
			int k = Entries.Add();
			Bones.Add();
			Entries[k] = i;
			Bones[k] = this;
		}
	}
	for( i=0; i<Children.Num; i++ )
	{
		int n = Children[i].FindVert( Vert, Entries, Bones );
		if( n > Count )
			Count = n;
	}
	return Count;
}

// Whether two position keys hold the same position.
inline int C3DSamePos( const C3DPOSKEY& A, const C3DPOSKEY& B )
{
	return A.Pos.x == B.Pos.x && A.Pos.y == B.Pos.y && A.Pos.z == B.Pos.z;
}

// Marks the key tracks that never change (one key, two equal keys, or an
// animation of type 1).
void C3DBONE::FlagStaticKeys( C3DMESH& Mesh )
{
	for( int a=0; a<Mesh.AnimInfos.Num && a<Anims.Num; a++ )
	{
		if( Anims[a].PosKeys.Num == 1 || (Anims[a].PosKeys.Num == 2 && (C3DSamePos( Anims[a].PosKeys[1], Anims[a].PosKeys[0] ) || Mesh.AnimInfos[a].Type == 1)) )
			Anims[a].ConstPos = 1;
		if( Anims[a].RotKeys.Num == 1 || (Anims[a].RotKeys.Num == 2 && ((Anims[a].RotKeys[1].Rot.X == Anims[a].RotKeys[0].Rot.X && Anims[a].RotKeys[1].Rot.Y == Anims[a].RotKeys[0].Rot.Y && Anims[a].RotKeys[1].Rot.Z == Anims[a].RotKeys[0].Rot.Z && Anims[a].RotKeys[1].Rot.W == Anims[a].RotKeys[0].Rot.W) || Mesh.AnimInfos[a].Type == 1)) )
			Anims[a].ConstRot = 1;
	}
	for( int i=0; i<Children.Num; i++ )
		Children[i].FlagStaticKeys( Mesh );
}

// Lists the bone's vertices that are also effect vertices of the mesh.
void C3DBONE::FindFxVerts( C3DMESH& Mesh )
{
	int i;
	for( i=0; i<VertIndices.Num; i++ )
	{
		for( int j=0; j<Mesh.FxVerts.Num; j++ )
		{
			if( VertIndices[i] == Mesh.FxVerts[j] )
			{
				FxBoneVerts.Add( i );
				FxMeshVerts.Add( j );
			}
		}
	}
	for( i=0; i<Children.Num; i++ )
		Children[i].FindFxVerts( Mesh );
}

// Sets the parent links of the branch.
void C3DBONE::SetParent( C3DBONE* NewParent )
{
	Parent = NewParent;
	for( int i=0; i<Children.Num; i++ )
		Children[i].SetParent( this );
}

void C3DBONE::Refresh( int Unused )
{
}

// M times the animated transforms from here up to the root.
void C3DBONE::GetAnimWorld( C3DTRMATRIX& M, C3DANIMINFO& Info, int Anim, float Frame )
{
	M = M * GetAnimMatrix( Info, Anim, Frame ) * Base;
	if( Parent )
		Parent->GetAnimWorld( M, Info, Anim, Frame );
}

// Keys compared as a whole. (File-local, like C3DSamePos: in the classes'
// headers they would shift the declaration counts other files depend on.)
inline int operator==( const C3DVECT3& A, const C3DVECT3& B )
{
	return A.x == B.x && A.y == B.y && A.z == B.z;
}
inline int operator==( const C3DCOMPQUAT& A, const C3DCOMPQUAT& B )
{
	return A.X == B.X && A.Y == B.Y && A.Z == B.Z && A.W == B.W;
}

// Bakes the animations into world space: every animation is sampled each
// hundredth of a frame through the whole hierarchy, the keys that the
// remaining ones interpolate to within a tenth of a degree or unit are
// dropped, and the bone becomes a direct child of the mesh's root.
void C3DBONE::Flatten( C3DMESH& Mesh )
{
	checkSlow(Anims.Num<=Mesh.AnimInfos.Num);
	C3DTRMATRIX World;
	GetWorld( World );
	for( int a=0; a<Anims.Num; a++ )
	{
		C3DSARRAY<C3DTRMATRIX> Mats;
		C3DSARRAY<float> Frames;
		int i, j, k;
		float F;
		for( F=0.f; F<Mesh.AnimInfos[a].Rate; F+=0.01 )
			Frames.Add( F );
		Frames.Add( Mesh.AnimInfos[a].Rate );
		checkSlow(Frames.Num>0);

		C3DTRMATRIX M;
		for( j=0; j<Frames.Num; j++ )
		{
			M.Identity();
			GetAnimWorld( M, Mesh.AnimInfos[a], a, Frames[j] );
			Mats.Add( M );
		}
		checkSlow(Mats.Num==Frames.Num);
		C3DTRMATRIX Inv = C3DInverse( World );
		for( i=0; i<Mats.Num; i++ )
			Mats[i] = Mats[i] * Inv;

		C3DBONEANIM Anim;
		for( j=0; j<Mats.Num; j++ )
		{
			C3DAFFINEPARTS Parts;
			C3DDecompAffine( Mats[j], &Parts );
			C3DPOSKEY PosKey;
			PosKey.Time = Frames[j];
			PosKey.Pos = Parts.T;
			Anim.PosKeys.Add( PosKey );
			C3DROTKEY RotKey;
			RotKey.Time = Frames[j];
			RotKey.Rot = Parts.Q;
			Anim.RotKeys.Add( RotKey );
		}
		checkSlow(Anim.PosKeys.Num==Mats.Num);
		checkSlow(Anim.RotKeys.Num==Mats.Num);

		// Rotation keys.
		C3DSARRAY<char> Drop;
		Drop.Init( 1, Anim.RotKeys.Num );
		for( i=0; i<Anim.RotKeys.Num; i++ )
			Drop[i] = 0;
		for( i=0; i<Anim.RotKeys.Num; i++ )
		{
			bool Ok = true;
			for( j=i+1; j<Anim.RotKeys.Num && Ok; j++ )
			{
				for( k=i+1; k<j && Ok; k++ )
				{
					float Span = Anim.RotKeys[j].Time - Anim.RotKeys[i].Time;
					float T = (Anim.RotKeys[k].Time - Anim.RotKeys[i].Time) / Span;
					C3DQUAT A, B;
					A = Anim.RotKeys[i].Rot;
					B = Anim.RotKeys[j].Rot;
					C3DQUAT Q = C3DSlerp( A, B, T );
					C3DQUAT K;
					K = Anim.RotKeys[k].Rot;
					C3DQUAT D = K * C3DConjugate( Q );
					float Angle;
					C3DVECT3 Axis;
					C3DQuatToAxisAngle( D, Angle, Axis );
					if( Angle > 0.1 * C3DDEG2RAD )
						Ok = false;
				}
			}
			if( !Ok )
			{
				j -= 2;
				for( k=i+1; k<j; k++ )
					Drop[k] = 1;
				i = j - 1;
			}
			else
			{
				for( k=i+1; k<=j-2; k++ )
					Drop[k] = 1;
				i = j - 1;
			}
		}
		for( i=Drop.Num-1; i>=0; i-- )
			if( Drop[i] )
				Anim.RotKeys.Remove( i );
		if( Anim.RotKeys.Num == 2 )
		{
			C3DQUAT A, B;
			A = Anim.RotKeys[0].Rot;
			B = Anim.RotKeys[1].Rot;
			C3DQUAT D = A * C3DConjugate( B );
			float Angle;
			C3DVECT3 Axis;
			C3DQuatToAxisAngle( D, Angle, Axis );
			if( Angle < 0.1 * C3DDEG2RAD )
			{
				Anim.RotKeys.Remove( 1 );
				C3DQUAT Q;
				Q = Anim.RotKeys[0].Rot;
				float Angle;
				C3DVECT3 Axis;
				C3DQuatToAxisAngle( Q, Angle, Axis );
				C3DTRMATRIX RM;
				C3DQUAT R;
				R = Anim.RotKeys[0].Rot;
				R.ToMatrix( RM );
				if( Angle < 0.1 * C3DDEG2RAD )
					Anim.RotKeys.Empty();
			}
		}

		// Position keys.
		Drop.Init( 1, Anim.PosKeys.Num );
		for( i=0; i<Anim.PosKeys.Num; i++ )
			Drop[i] = 0;
		for( i=0; i<Anim.PosKeys.Num; i++ )
		{
			bool Ok = true;
			for( j=i+1; j<Anim.PosKeys.Num && Ok; j++ )
			{
				for( k=i+1; k<j && Ok; k++ )
				{
					float Span = Anim.PosKeys[j].Time - Anim.PosKeys[i].Time;
					float T = (Anim.PosKeys[k].Time - Anim.PosKeys[i].Time) / Span;
					C3DVECT3 P = Anim.PosKeys[i].Pos * (1.f - T) + Anim.PosKeys[j].Pos * T;
					if( C3DLength( P - Anim.PosKeys[k].Pos ) > 0.1 )
						Ok = false;
				}
			}
			if( !Ok )
			{
				j -= 2;
				for( k=i+1; k<j; k++ )
					Drop[k] = 1;
				i = j - 1;
			}
			else
			{
				for( k=i+1; k<=j-2; k++ )
					Drop[k] = 1;
				i = j - 1;
			}
		}
		for( i=Drop.Num-1; i>=0; i-- )
			if( Drop[i] )
				Anim.PosKeys.Remove( i );
		if( Anim.PosKeys.Num == 2 )
		{
			if( C3DLength( Anim.PosKeys[1].Pos - Anim.PosKeys[0].Pos ) < 0.1 )
			{
				Anim.PosKeys.Remove( 1 );
				if( C3DLength( Anim.PosKeys[0].Pos ) < 0.1 )
					Anim.PosKeys.Empty();
			}
		}

		if( Anim.PosKeys.Num == 1 || (Anim.PosKeys.Num == 2 && (Anim.PosKeys[1].Pos == Anim.PosKeys[0].Pos || Mesh.AnimInfos[a].Type == 1)) )
			Anim.ConstPos = 1;
		if( Anim.RotKeys.Num == 1 || (Anim.RotKeys.Num == 2 && (Anim.RotKeys[1].Rot == Anim.RotKeys[0].Rot || Mesh.AnimInfos[a].Type == 1)) )
			Anim.ConstRot = 1;
		Anims[a] = Anim;
	}
	Base = World;
	Parent = &Mesh.Root;
	Mesh.Root.Base.Identity();
}

// The bone called Name (in any case), here or below.
C3DBONE* C3DBONE::FindBone( C3DSTRING& BoneName )
{
	if( BoneName.EqualsNoCase( Name ) )
		return this;
	for( int i=0; i<Children.Num; i++ )
	{
		C3DBONE* Found = Children[i].FindBone( BoneName );
		if( Found )
			return Found;
	}
	return NULL;
}

// Reports, through Report, where Dest's hierarchy differs from this one:
// other child counts, or children in another order.
void C3DBONE::CompareHierarchy( C3DBONE& Dest, C3DREPORTFUNC Report, void* Context )
{
	C3DSTRING Msg;
	if( Children.Num == 0 && Dest.Children.Num == 0 )
		return;
	if( Children.Num == Dest.Children.Num )
	{
		for( int i=0; i<Children.Num; i++ )
		{
			if( Children[i].Name != Dest.Children[i].Name )
			{
				// A single leaf child may be named differently.
				if( Children.Num == 1 && Dest.Children.Num == 1 && Children[0].Children.Num == 0 && Dest.Children[0].Children.Num == 0 )
					continue;
				Msg.Printf( "Destination mesh bone '%s' has child bone '%s' in index %d instead of '%s' as in source mesh.", *Dest.Name, *Dest.Children[i].Name, i, *Children[i].Name );
				Report( *Msg, Context );
			}
		}
	}
	else
	{
		Msg.Printf( "Destination mesh bone '%s' has %d children and source mesh bone '%s' has %d children.", *Dest.Name, Dest.Children.Num, *Name, Children.Num );
		Report( *Msg, Context );
	}
	for( int i=0; i<Children.Num; i++ )
	{
		C3DBONE* Match = Dest.FindBone( Children[i].Name );
		if( Match )
			Children[i].CompareHierarchy( *Match, Report, Context );
	}
}

/*-----------------------------------------------------------------------------
	Serialization and memory accounting.
-----------------------------------------------------------------------------*/

// Format 1 data has no groups, pose, bounds or limits.
FArchive& operator<<( FArchive& Ar, C3DBONE& B )
{
	int i;
	Ar.TagStart( C3DSTRING(typeid(C3DBONE).name()) );
	if( Ar.GetFormat() == 1 && Ar.IsLoading() )
	{
		Ar << B.Name;
		Ar << B.Verts;
		Ar << B.Weights;
		Ar << B.VertIndices;
		Ar << B.Base;
		Ar << B.Anims;
		Ar << B.Children;
		for( i=0; i<B.Children.Num; i++ )
			B.Children[i].Parent = &B;
	}
	if( Ar.GetFormat() != 1 )
	{
		if( Ar.GetLibVersion() < 16 )
		{
			Ar << B.Name;
			Ar << B.Groups;
			Ar << B.Verts;
			Ar << B.Weights;
			Ar << B.VertIndices;
			Ar << B.Pose;
			Ar << B.Base;
			Ar << B.Anims;
			Ar << B.Children;
			if( Ar.IsLoading() )
				for( i=0; i<B.Children.Num; i++ )
					B.Children[i].Parent = &B;
			Ar << B.Bounds;
			Ar << B.MinX << B.MaxX;
			Ar << B.MinY << B.MaxY;
			Ar << B.MinZ << B.MaxZ;
		}
		else
		{
			Ar << B.Name;
			Ar << B.Groups;
			Ar << B.Verts;
			Ar << B.Weights;
			Ar << B.VertIndices;
			Ar << B.Pose;
			Ar << B.Base;
			Ar << B.Anims;
			Ar << B.Children;
			if( Ar.IsLoading() )
				for( i=0; i<B.Children.Num; i++ )
					B.Children[i].Parent = &B;
			Ar << B.Bounds;
			Ar << B.MinX << B.MaxX;
			Ar << B.MinY << B.MaxY;
			Ar << B.MinZ << B.MaxZ;
			Ar << B.FxBoneVerts;
			Ar << B.FxMeshVerts;
		}
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONE& B )
{
	Mem.AddType( C3DSTRING(typeid(C3DBONE).name()), sizeof(C3DBONE) );
	Mem << B.Name;
	Mem << B.Groups;
	Mem << B.Verts;
	Mem << B.Weights;
	Mem << B.VertIndices;
	Mem << B.Pose;
	Mem << B.Base;
	Mem << B.Anims;
	Mem << B.Children;
	Mem << B.Parent;
	Mem << B.Bounds;
	Mem << B.MinX << B.MaxX;
	Mem << B.MinY << B.MaxY;
	Mem << B.MinZ << B.MaxZ;
	Mem << B.FxBoneVerts;
	Mem << B.FxMeshVerts;
	return Mem;
}
