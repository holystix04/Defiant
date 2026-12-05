/*=============================================================================
	C3DMeshState.cpp: a mesh's posed state.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DMesh.h"
#include "C3DMeshState.h"

// An alternative mesh's C3DMESH.
#define C3DALTMESHOF(M,i)	((M)->AltMeshes[i].Mesh)

// The groups that play one skin animation.
class C3DSKINBLEND
{
public:
	C3DSTRING Name;
	int Anim;
	C3DSARRAY<int> Groups;
};

// Keeping and blending poses along a chain of bones (defined at the end).
static void C3DKeepPose( C3DBONESTATE* S );
static void C3DKeepPoses( C3DBONESTATE* From, C3DBONESTATE* To );
static void C3DBlendPose( C3DBONESTATE* S, float Alpha );
static void C3DBlendPoses( C3DBONESTATE* From, C3DBONESTATE* To, float Alpha );

/*-----------------------------------------------------------------------------
	C3DBONESTATE.
-----------------------------------------------------------------------------*/

// Frees the states below this one.
void C3DBONESTATE::Reset()
{
	for( int i=0; i<Children.Num; i++ )
		Children[i].Reset();
	Children.Empty();
}

// Builds a state for every bone below InBone.
void C3DBONESTATE::SetBone( C3DBONE* InBone )
{
	Bone = InBone;
	for( int i=0; i<InBone->Children.Num; i++ )
	{
		C3DBONESTATE Child;
		Children.Add( Child );
		Children[i].SetBone( &InBone->Children[i] );
		Children[i].Parent = this;
	}
}

// The state of the bone called Name (in any case), here or below.
C3DBONESTATE* C3DBONESTATE::FindBone( C3DSTRING& Name )
{
	if( Bone->Name.EqualsNoCase( Name ) )
		return this;
	for( int i=0; i<Children.Num; i++ )
	{
		C3DBONESTATE* Found = Children[i].FindBone( Name );
		if( Found )
			return Found;
	}
	return NULL;
}

// Keeps the current pose of the whole branch to blend from later.
void C3DBONESTATE::KeepPose()
{
	Prev = Local;
	for( int i=0; i<Children.Num; i++ )
		Children[i].KeepPose();
}

// Turns the branch from the kept pose towards the current one by Alpha.
// The kept positions stay.
void C3DBONESTATE::BlendFromKept( float Alpha )
{
	C3DVECT3 PrevPos, PrevScale, NewPos, NewScale;
	C3DQUAT PrevRot, NewRot;
	C3DDecompose( Prev, PrevPos, PrevRot, PrevScale );
	C3DDecompose( Local, NewPos, NewRot, NewScale );
	PrevRot.MakeClosest( NewRot );
	C3DQUAT R;
	R = C3DSlerp( PrevRot, NewRot, Alpha );
	R.ToMatrix( Local );
	Local.SetTranslation( PrevPos );
	for( int i=0; i<Children.Num; i++ )
		Children[i].BlendFromKept( Alpha );
}

// Logs every bone's name and world matrix.
void C3DBONESTATE::Log( C3DTRMATRIX ParentM )
{
	C3DTRMATRIX M = Local * Bone->Base * ParentM;
	GLog->Logf( "%s", *Bone->Name );
	GLog->Logf( "%f %f %f", M.M[0][0], M.M[0][1], M.M[0][2] );
	GLog->Logf( "%f %f %f", M.M[1][0], M.M[1][1], M.M[1][2] );
	GLog->Logf( "%f %f %f", M.M[2][0], M.M[2][1], M.M[2][2] );
	GLog->Logf( "%f %f %f", M.M[3][0], M.M[3][1], M.M[3][2] );
	for( int i=0; i<Children.Num; i++ )
		Children[i].Log( M );
}

/*-----------------------------------------------------------------------------
	C3DMESHSTATE setup.
-----------------------------------------------------------------------------*/

// Starts over with InMesh: a bone state for every bone, a group state for
// every animation group, and an IK target for every IK chain of the mesh
// and of its alternative meshes.
void C3DMESHSTATE::SetMesh( C3DMESH* InMesh )
{
	Empty();
	Mesh = InMesh;
	Root.SetBone( &InMesh->Root );
	FxVerts.Init( 10, InMesh->FxVerts.Num );
	Groups.Init( 3, InMesh->Groups.Num );
	int i;
	for( i=0; i<InMesh->Groups.Num; i++ )
		Groups[i].GroupName = InMesh->Groups[i].Name;

	int NumChains = InMesh->IKChains.Num;
	for( i=0; i<InMesh->AltMeshes.Num; i++ )
		NumChains += C3DALTMESHOF(InMesh,i)->IKChains.Num;
	IKTargets.Init( 10, NumChains );
	for( i=0; i<InMesh->IKChains.Num; i++ )
	{
		IKTargets[i].Name = InMesh->IKChains[i].Name;
		IKTargets[i].Mesh = InMesh;
		IKTargets[i].Chain = i;
	}
	NumChains = InMesh->IKChains.Num;
	for( i=0; i<InMesh->AltMeshes.Num; i++ )
	{
		for( int j=0; j<C3DALTMESHOF(InMesh,i)->IKChains.Num; j++ )
		{
			IKTargets[NumChains].Chain = j;
			IKTargets[NumChains].Mesh = C3DALTMESHOF(InMesh,i);
			IKTargets[NumChains++].Name = C3DALTMESHOF(InMesh,i)->IKChains[j].Name;
		}
	}
	Unknown0CC = 0;
	Unknown0D0 = 0;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONESTATE& S )
{
	Mem.AddType( C3DSTRING(typeid(C3DBONESTATE).name()), sizeof(C3DBONESTATE) );
	Mem << S.Local;
	Mem << S.Prev;
	Mem << S.Group;
	Mem << S.OverlayGroup;
	Mem << S.Pos;
	Mem << S.Rot;
	Mem << S.Scale;
	Mem << S.Bone;
	Mem << S.Parent;
	Mem << S.Children;
	Mem << S.Weight;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Posing.
-----------------------------------------------------------------------------*/

// Poses the skeleton from the groups' animations, unless no group plays
// anything.
void C3DMESHSTATE::Animate()
{
	Unknown0CC = Unknown0D0;
	Unknown0D0 = 0;
	int Active = 0;
	for( int i=1; i<Mesh->Groups.Num; i++ )
		if( Groups[i].Anim != -1 )
		{
			Active = 1;
			break;
		}
	if( !Active && (Groups[0].Anim == -1 || Groups[0].Type != 2) )
		Active = 1;
	Unknown004 = Active;
	if( Active )
	{
		appMemset( FxVerts.Data, 0, FxVerts.Num*sizeof(C3DVECT3) );
		C3DTRMATRIX M;
		Mesh->Root.Animate( Root, *this, NULL, -1, M );
	}
}

// Moves every active IK chain towards its target.
void C3DMESHSTATE::SolveIK()
{
	clock(GCoreStat.Counters[0]);
	for( int i=0; i<IKTargets.Num; i++ )
	{
		if( IKTargets[i].Active )
		{
			C3DIKTARGET& T = IKTargets[i];
			SolveIKChain( T.Mesh, T.Mesh->IKChains[T.Chain], T );
			IKSolved = 1;
		}
	}
	unclock(GCoreStat.Counters[0]);
}

// Turns the bones of Chain (in ChainMesh, this mesh or one of its
// alternatives) so that its effector reaches Target. Mode 0 turns each bone
// of the chain in turn about its axis (cyclic coordinate descent), within
// the bone's joint limits, until the effector is close enough; mode 1 turns
// the chain's root so that the effector takes the target's orientation.
// Either way the result is blended in from the previous pose by the
// target's weight.
void C3DMESHSTATE::SolveIKChain( C3DMESH* ChainMesh, C3DIKCHAIN& Chain, C3DIKTARGET& Target )
{
	if( Chain.Iters.Num == 0 )
		return;
	if( !Target.RootState )
		Target.RootState = Root.FindBone( Chain.Root );
	C3DBONESTATE* RootS = Target.RootState;
	if( !Target.EffectorState )
		Target.EffectorState = Root.FindBone( Chain.Effector );
	C3DBONESTATE* Effector = Target.EffectorState;

	if( Target.Mode == 0 )
	{
		clock(GCoreStat.Counters[1]);
		C3DKeepPoses( Effector, RootS );
		C3DTRMATRIX M;
		C3DVECT3 Goal;
		Goal = Target.Matrix.GetTranslation();
		if( Target.Reset )
		{
			C3DBONESTATE* S = Effector;
			S->Local.Identity();
			while( S != RootS )
			{
				S = S->Parent;
				S->Local.Identity();
			}
		}
		int Done = 0;
		for( int Iter=0; Iter<Chain.Iterations; Iter++ )
		{
			if( Done )
				break;
			for( int j=0; j<Chain.Iters.Num; j++ )
			{
				if( Done )
					break;
				C3DVECT3 G, Tip;
				C3DBONESTATE* S = Root.FindBone( Chain.Iters[j].Bone );
				if( !S )
					continue;
				C3DBONE* B = ChainMesh->Root.FindBone( Chain.Iters[j].Bone );
				int Axis = Chain.Iters[j].Unknown08;

				// The effector's tip in the bone's space, and the bone's
				// angles with the one it turns about cleared.
				M.Identity();
				Effector->GetWorldBelow( M, S );
				Tip = Chain.Matrix.Row(3);
				Tip = Tip * M;
				float Yaw, Pitch, Roll;
				C3DGetAngles( S->Local, &Yaw, &Pitch, &Roll );
				if( Axis == 0 )
					Yaw = 0.f;
				else if( Axis == 1 )
					Pitch = 0.f;
				else if( Axis == 2 )
					Roll = 0.f;
				S->Local = C3DEulerMatrix( Yaw, Pitch, Roll );

				// The goal in the bone's space.
				M.Identity();
				S->GetWorld( M );
				M = C3DInverse( M );
				G = Goal * M;

				// Both in the plane of the axis, and the angle between them.
				M.Identity();
				if( Axis == 1 || Axis == 0 )
				{
					M = C3DRotationZ( Roll );
					if( Axis == 0 )
						M = M * C3DRotationX( Pitch );
				}
				G = G * M;
				Tip = Tip * M;
				C3DVECT2 From, To;
				if( Axis == 0 )
				{
					From.x = Tip.z;
					From.y = Tip.x;
					To.x = G.z;
					To.y = G.x;
				}
				else if( Axis == 1 )
				{
					From.x = Tip.y;
					From.y = Tip.z;
					To.x = G.y;
					To.y = G.z;
				}
				else
				{
					From.x = Tip.x;
					From.y = Tip.y;
					To.x = G.x;
					To.y = G.y;
				}
				float Angle = From.AngleTo( To );

				// Turned within the joint's limits.
				if( Axis == 0 )
				{
					if( Angle < B->MinX )
						Angle = B->MinX;
					else if( Angle > B->MaxX )
						Angle = B->MaxX;
				}
				else if( Axis == 1 )
				{
					if( Angle < B->MinY )
						Angle = B->MinY;
					else if( Angle > B->MaxY )
						Angle = B->MaxY;
					if( Angle < -1.5707964f )
						Angle = -1.5707964f;
					else if( Angle > 1.5707964f )
						Angle = 1.5707964f;
				}
				else
				{
					if( Angle < B->MinZ )
						Angle = B->MinZ;
					else if( Angle > B->MaxZ )
						Angle = B->MaxZ;
				}
				if( Axis == 0 )
					S->Local = C3DEulerMatrix( Angle, Pitch, Roll );
				else if( Axis == 1 )
					S->Local = C3DEulerMatrix( Yaw, Angle, Roll );
				else if( Axis == 2 )
					S->Local = C3DEulerMatrix( Yaw, Pitch, Angle );

				// Close enough?
				M.Identity();
				S->GetWorld( M );
				M = C3DInverse( M );
				G = Goal * M;
				M.Identity();
				Effector->GetWorldBelow( M, S );
				Tip = Chain.Matrix.GetTranslation();
				Tip = Tip * M;
				if( (G - Tip).Length() < Chain.Unknown60 )
					Done = 1;
			}
		}
		C3DBlendPoses( Effector, RootS, Target.Weight );
		unclock(GCoreStat.Counters[1]);
	}
	else if( Target.Mode == 1 )
	{
		clock(GCoreStat.Counters[2]);
		C3DKeepPose( RootS );
		C3DTRMATRIX T = Target.Matrix;
		T.ClearTranslation();
		C3DTRMATRIX W;
		RootS->GetWorld( W );
		W.ClearTranslation();
		T = T * C3DInverse( W );
		C3DTRMATRIX M;
		Effector->GetWorldBelow( M, RootS );
		M = Chain.Matrix * M;
		M.ClearTranslation();
		C3DTRMATRIX R = C3DInverse( M ) * T;
		RootS->Local = R * RootS->Local;
		C3DBlendPose( RootS, Target.Weight );
		unclock(GCoreStat.Counters[2]);
	}
}

// Poses the vertices: skinned from the bones when any group animates them,
// otherwise sampled from the first group's vertex animation. Then the
// groups' blends are applied.
void C3DMESHSTATE::Skin()
{
	if( Verts.Num != Mesh->Unknown008 )
		Verts.Init( 1, Mesh->Unknown008 );
	if( Unknown004 )
	{
		C3DTRMATRIX M;
		appMemset( Verts.Data, 0, Verts.Num*sizeof(C3DVECT3) );
		int Last = Verts.Num - 1;
		Unknown0D0 = Last + 1;
		Mesh->Root.SkinRange( Root, *this, M, 0, Last );
		Bounds0.Reset();
		C3DVECT3* V = Verts.Data;
		int i;
		for( i=0; i<Verts.Num; i++ )
			Bounds0 += *V++;
		for( i=0; i<Mesh->FxVerts.Num; i++ )
			FxVerts[i] = Verts[Mesh->FxVerts[i]];
	}
	else
	{
		int Anim = Groups[0].Anim;
		if( Anim == -1 )
			return;
		Mesh->MeshAnims[Anim].Sample( Mesh->AnimInfos[Anim], Groups[0], *this, Bounds0, Verts.Num, 1 );
	}
	Blend();
}

// One group's share of a skin animation at Frame, added to Out: each key
// vertex in the attachment point's space (M), weighted by Weight against
// the vertex it moves (Base, which C3DSKINBASE_BEGIN declares, or BASE in
// between keys) and scaled by SCALE (C3DSCALED, C3DSCALEDREST or
// C3DUNSCALED). Before the first key the first one is used, past the last
// one the last; in between the two neighbouring keys are blended.
//
// The local variables and the order of the branches are the original's as
// far as the code shows them. They also set how much the compiler expands
// inline, which decides which intermediate results are rounded to 32 bits.
#define C3DSCALED(V)	(V) * Alpha
#define C3DSCALEDREST(V)	(V) * (1.0 - Alpha)
#define C3DUNSCALED(V)	(V)
#define C3DSKINKEY(KEY) \
	C3DVECT3 K; \
	K = KEY;
#define C3DSKINLOOP(BASE,KEY,Weight,SCALE) \
	for( int v=0; v<Out.Num; v++ ) \
	{ \
		BASE \
		C3DSKINKEY( KEY ) \
		K = K * M; \
		Out[v] += SCALE( (1.0 - Weight) * Base + Weight * K ); \
		C3DSKINBASE_END \
	}
#define C3DSKINSAMPLE(BASE,Frame,Weight,SCALE) \
	if( Frame < Skin.Keys[0].Time ) \
		C3DSKINLOOP( C3DSKINBASE_BEGIN, Skin.Keys[0].Verts[v], Weight, SCALE ) \
	else if( Frame >= Skin.Keys[Skin.Keys.Num-1].Time ) \
		C3DSKINLOOP( C3DSKINBASE_BEGIN, Skin.Keys[Skin.Keys.Num-1].Verts[v], Weight, SCALE ) \
	else \
	{ \
		int k; \
		for( k=0; Skin.Keys[k].Time <= Frame; k++ ); \
		int Prev = k - 1; \
		float Length = Skin.Keys[k].Time - Skin.Keys[Prev].Time; \
		float Delta = Frame - Skin.Keys[Prev].Time; \
		float T = Delta / Length; \
		C3DSKINLOOP( BASE, Skin.Keys[Prev].Verts[v] * (1.f - T) + T * Skin.Keys[k].Verts[v], Weight, SCALE ) \
	}

// The common part of the Blend functions: the skin animations that groups
// of type 4 play, each with the groups playing it (Anims), and for each
// one the sum of the groups' shares (Out), ready to be written back before
// C3DSKINBLEND_END. A group blending in (mode 5) blends from its previous
// frame and weight.
#define C3DSKINBLEND_BEGIN \
	C3DSARRAY<C3DSKINBLEND> Anims; \
	int i; \
	for( i=0; i<Groups.Num; i++ ) \
	{ \
		if( Groups[i].Anim != -1 && Groups[i].Type == 4 && (Groups[i].Frame != 0.0 || Groups[i].Mode != C3DGROUP_Stopped) ) \
		{ \
			int j; \
			for( j=0; j<Anims.Num; j++ ) \
				if( Anims[j].Anim == Groups[i].Anim ) \
					break; \
			if( j == Anims.Num ) \
			{ \
				Anims.Add(); \
				Anims[Anims.Num-1].Name = Groups[i].Name; \
				Anims[Anims.Num-1].Anim = Groups[i].Anim; \
				Anims[Anims.Num-1].Groups.Add( i ); \
			} \
			else Anims[j].Groups.Add( i ); \
		} \
	}
#define C3DSKINBLEND_MIX \
	for( i=0; i<Anims.Num; i++ ) \
	{ \
		C3DSKINANIM& Skin = Mesh->SkinAnims[Anims[i].Anim]; \
		if( Skin.Keys.Num == 0 ) \
			continue; \
		C3DSARRAY<C3DVECT3> Out; \
		Out.Init( 10, Skin.Frames.Num ); \
		int v; \
		for( v=0; v<Out.Num; v++ ) \
			Out[v] = C3DVECT3( 0.f, 0.f, 0.f ); \
		C3DTRMATRIX M; \
		Mesh->AttachPts[Skin.Unknown00].GetMatrix( *Mesh, *this, M ); \
		for( int g=0; g<Anims[i].Groups.Num; g++ ) \
		{ \
			C3DANIMGROUPSTATE& G = Groups[Anims[i].Groups[g]]; \
			if( G.Mode == C3DGROUP_BlendHold ) \
			{ \
				float Alpha = G.BlendFrame / G.BlendEnd; \
				C3DSKINSAMPLE( C3DSKINBASE_BEGIN, G.Frame, G.Unknown28, C3DSCALED ) \
				C3DSKINSAMPLE( C3DSKINBASE_COPY, G.Unknown30, G.Unknown2C, C3DSCALEDREST ) \
			} \
			else \
			{ \
				C3DSKINSAMPLE( C3DSKINBASE_COPY, G.Frame, G.Unknown28, C3DUNSCALED ) \
			} \
		}
#define C3DSKINBLEND_END }

// A vector scaled, with the vector first. The posed vertex's share in Blend
// loads its operands as a function taking the vector before the scale
// leaves them; C3DVECT3's own operators take the scale last as a member's
// argument or first. (As an operator in C3DVect3.h it would be the
// library's style, but there it shifts the declaration count that seven
// functions of Engine and WinDrv depend on.)
inline C3DVECT3 C3DScaled( const C3DVECT3& V, float F )
{
	return C3DVECT3( V.x*F, V.y*F, V.z*F );
}


// Mixes the skin animations of the groups that play them (type 4) into the
// posed vertices. A skin animation moves some vertices in the space of an
// attachment point; each group playing it pulls those vertices towards its
// frame by the group's weight.
#define C3DSKINBASE_BEGIN \
	int Index = Skin.Frames[v]; \
	C3DVECT3& Base = Verts[Index];
#define C3DSKINBASE_COPY \
	C3DVECT3 Base; \
	int Index = Skin.Frames[v]; \
	Base = Verts[Index];
#define C3DSKINBASE_END
void C3DMESHSTATE::Blend()
{
	C3DSKINBLEND_BEGIN
	C3DSKINBLEND_MIX
		for( v=0; v<Out.Num; v++ )
		{
			C3DSKINBASE_COPY
			C3DVECT3 R = Out[v] - C3DScaled( Base, Anims[i].Groups.Num - 1 );
			Verts[Skin.Frames[v]] = R;
		}
	C3DSKINBLEND_END
}
#undef C3DSKINBASE_BEGIN
#undef C3DSKINBASE_COPY

// Scaling a vector's components in place.
inline void C3DScale( C3DVECT3& V, float X, float Y, float Z )
{
	V.x *= X;
	V.y *= Y;
	V.z *= Z;
}
inline void C3DScaleBy( C3DVECT3& V, const C3DVECT3& S )
{
	V.x *= S.x;
	V.y *= S.y;
	V.z *= S.z;
}

// As Blend, for vertices kept in packed units (eighths, eighths and
// quarters of 1/Scale). Written out in full rather than through the
// C3DSKIN macros.
void C3DMESHSTATE::BlendPacked()
{
	C3DSARRAY<C3DSKINBLEND> Anims;
	int i;
	for( i=0; i<Groups.Num; i++ )
	{
		if( Groups[i].Anim != -1 && Groups[i].Type == 4 && (Groups[i].Frame != 0.0 || Groups[i].Mode != C3DGROUP_Stopped) )
		{
			int j;
			for( j=0; j<Anims.Num; j++ )
				if( Anims[j].Anim == Groups[i].Anim )
					break;
			if( j == Anims.Num )
			{
				Anims.Add();
				Anims[Anims.Num-1].Name = Groups[i].Name;
				Anims[Anims.Num-1].Anim = Groups[i].Anim;
				Anims[Anims.Num-1].Groups.Add( i );
			}
			else Anims[j].Groups.Add( i );
		}
	}
	for( i=0; i<Anims.Num; i++ )
	{
		C3DSKINANIM& Skin = Mesh->SkinAnims[Anims[i].Anim];
		if( Skin.Keys.Num == 0 )
			continue;
		C3DSARRAY<C3DVECT3> Out;
		Out.Init( 10, Skin.Frames.Num );
		int v;
		for( v=0; v<Out.Num; v++ )
			Out[v] = C3DVECT3( 0.f, 0.f, 0.f );
		C3DTRMATRIX M;
		Mesh->AttachPts[Skin.Unknown00].GetMatrix( *Mesh, *this, M );
		for( int g=0; g<Anims[i].Groups.Num; g++ )
		{
			C3DANIMGROUPSTATE& G = Groups[Anims[i].Groups[g]];
			if( G.Mode == C3DGROUP_BlendHold )
			{
				float Alpha = G.BlendFrame / G.BlendEnd;
				if( G.Frame < Skin.Keys[0].Time )
					for( v=0; v<Out.Num; v++ )
					{
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = Skin.Keys[0].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K) * Alpha;
					}
				else if( G.Frame >= Skin.Keys[Skin.Keys.Num-1].Time )
					for( v=0; v<Out.Num; v++ )
					{
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = Skin.Keys[Skin.Keys.Num-1].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K) * Alpha;
					}
				else
				{
					int k;
					for( k=0; Skin.Keys[k].Time <= G.Frame; k++ );
					int Prev = k - 1;
					float Length = Skin.Keys[k].Time - Skin.Keys[Prev].Time;
					float Delta = G.Frame - Skin.Keys[Prev].Time;
					float T = Delta / Length;
					for( v=0; v<Out.Num; v++ )
					{
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = Skin.Keys[Prev].Verts[v] * (1.f - T) + T * Skin.Keys[k].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K) * Alpha;
					}
				}
				if( G.Unknown30 < Skin.Keys[0].Time )
					for( v=0; v<Out.Num; v++ )
					{
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = Skin.Keys[0].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown2C) * Base + G.Unknown2C * K) * (1.0 - Alpha);
					}
				else if( G.Unknown30 >= Skin.Keys[Skin.Keys.Num-1].Time )
					for( int v=0; v<Out.Num; v++ )
					{
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = Skin.Keys[Skin.Keys.Num-1].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown2C) * Base + G.Unknown2C * K) * (1.0 - Alpha);
					}
				else
				{
					int k;
					for( k=0; Skin.Keys[k].Time <= G.Unknown30; k++ );
					int Prev = k - 1;
					float Length = Skin.Keys[k].Time - Skin.Keys[Prev].Time;
					float Delta = G.Unknown30 - Skin.Keys[Prev].Time;
					float T = Delta / Length;
					for( int v=0; v<Out.Num; v++ )
					{
						C3DSKINANIM& S2 = Skin;
						C3DVECT3 Base = Verts[S2.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = S2.Keys[Prev].Verts[v] * (1.f - T) + T * S2.Keys[k].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown2C) * Base + G.Unknown2C * K) * (1.0 - Alpha);
					}
				}
			}
			else
			{
				if( G.Frame < Skin.Keys[0].Time )
					for( int v=0; v<Out.Num; v++ )
					{
						C3DSKINANIM& S2 = Skin;
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = S2.Keys[0].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K);
					}
				else if( G.Frame >= Skin.Keys[Skin.Keys.Num-1].Time )
					for( int v=0; v<Out.Num; v++ )
					{
						C3DSKINANIM& S2 = Skin;
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = S2.Keys[S2.Keys.Num-1].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K);
					}
				else
				{
					int k;
					for( k=0; Skin.Keys[k].Time <= G.Frame; k++ );
					int Prev = k - 1;
					float Length = Skin.Keys[k].Time - Skin.Keys[Prev].Time;
					float Delta = G.Frame - Skin.Keys[Prev].Time;
					float T = Delta / Length;
					for( int v=0; v<Out.Num; v++ )
					{
						C3DSKINANIM& S2 = Skin;
						C3DVECT3 Base = Verts[Skin.Frames[v]];
						C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
						C3DVECT3 K = S2.Keys[Prev].Verts[v] * (1.f - T) + T * S2.Keys[k].Verts[v];
						K = K * M;
						Out[v] += ((1.0 - G.Unknown28) * Base + G.Unknown28 * K);
					}
				}
			}
		}
		for( v=0; v<Out.Num; v++ )
		{
			C3DVECT3 Base = Verts[Skin.Frames[v]];
			C3DScaleBy( Base, C3DVECT3( Mesh->Scale * 0.125, Mesh->Scale * 0.125, Mesh->Scale * 0.25 ) );
			C3DVECT3 R = Out[v] - (Anims[i].Groups.Num - 1) * Base;
			C3DScale( R, 8.0 / Mesh->Scale, 8.0 / Mesh->Scale, 4.0 / Mesh->Scale );
			Verts[Skin.Frames[v]] = R;
		}
	}
}

#undef C3DSKINBASE_END

// As Blend, for vertices in a buffer of NumVerts vertices Stride bytes
// apart, which ToLocal brings into the mesh's space and ToBuffer back.
// Each vertex the groups move is brought into the mesh's space every time
// it is sampled. The samples between keys reach the vertex directly, the
// others through a pointer; the two spellings compile to the same code but
// leave the compiler a different number of locals, which shows in the
// operand order of the address sums further on.
#undef C3DSKINBASE_COPY
#define C3DSKINBASE_COPY \
	int Index = Skin.Frames[v]; \
	if( Index < NumVerts ) \
	{ \
		C3DVECT3& Base = *(C3DVECT3*)(Buffer + Index*Stride); \
		Base = Base * ToLocal;
#define C3DSKINBASE_BEGIN \
	int Index = Skin.Frames[v]; \
	if( Index < NumVerts ) \
	{ \
		BYTE* Vert = Buffer + Index*Stride; \
		C3DVECT3* Ptr = (C3DVECT3*)Vert; \
		C3DVECT3& Base = *Ptr; \
		Base = Base * ToLocal;
#define C3DSKINBASE_END	}
void C3DMESHSTATE::BlendBuffer( C3DTRMATRIX& ToBuffer, C3DTRMATRIX& ToLocal, BYTE* Buffer, int NumVerts, int Stride )
{
	C3DSKINBLEND_BEGIN
	if( Anims.Num <= 0 )
		return;
	C3DSKINBLEND_MIX
		for( v=0; v<Out.Num; v++ )
		{
			C3DSKINBASE_BEGIN
				float N = Anims[i].Groups.Num - 1;
				Base = (Out[v] - N * Base) * ToBuffer;
			C3DSKINBASE_END
		}
	C3DSKINBLEND_END
}
#undef C3DSKINBASE_BEGIN
#undef C3DSKINBASE_COPY
#undef C3DSKINBASE_END
#define C3DSKINBASE_COPY	C3DSKINBASE_BEGIN

// As Blend, for the vertices in Dest.
#define C3DSKINBASE_BEGIN \
	int Index = Skin.Frames[v]; \
	C3DVECT3& Base = Dest[Index];
#define C3DSKINBASE_END
void C3DMESHSTATE::Blend( C3DSARRAY<C3DVECT3>& Dest )
{
	C3DSKINBLEND_BEGIN
	C3DSKINBLEND_MIX
		for( v=0; v<Out.Num; v++ )
		{
			C3DSKINBLEND& A = Anims[i];
			Dest[Skin.Frames[v]] = Out[v] - (A.Groups.Num - 1) * Dest[Skin.Frames[v]];
		}
	C3DSKINBLEND_END
}
#undef C3DSKINBASE_BEGIN
#undef C3DSKINBASE_COPY
#undef C3DSKINBASE_END

/*-----------------------------------------------------------------------------
	Attachments.
-----------------------------------------------------------------------------*/

// Works out where each attached mesh sits relative to this one: its
// attachment point brought onto ours. Stops at the first attachment whose
// points are missing.
void C3DMESHSTATE::UpdateAttachments()
{
	for( int i=0; i<Attachments.Num; i++ )
	{
		int j;
		for( j=0; j<Mesh->AttachPts.Num; j++ )
			if( Mesh->AttachPts[j].Name.EqualsNoCase( Attachments[i].Point ) )
				break;
		if( j == Mesh->AttachPts.Num )
			return;
		C3DTRMATRIX M;
		Mesh->AttachPts[j].GetMatrix( *Mesh, *this, M );

		C3DMESHSTATE* Other = Attachments[i].Other;
		for( j=0; j<Other->Mesh->AttachPts.Num; j++ )
			if( Other->Mesh->AttachPts[j].Name.EqualsNoCase( Attachments[i].OtherPoint ) )
				break;
		if( j == Other->Mesh->AttachPts.Num )
			return;
		C3DTRMATRIX OtherM;
		Other->Mesh->AttachPts[j].GetMatrix( *Other->Mesh, *Other, OtherM );
		Attachments[i].Matrix = C3DInverse( OtherM ) * M;
	}
}

/*-----------------------------------------------------------------------------
	Playing animations.
-----------------------------------------------------------------------------*/

// Moves every group on by Delta frames.
void C3DMESHSTATE::Update( float Delta )
{
	for( int i=0; i<Groups.Num; i++ )
		UpdateGroup( i, Delta );
}

// Moves a group on by Delta frames: starts a queued animation, plays,
// loops or blends, and calls AnimEnd when an animation has played out.
void C3DMESHSTATE::UpdateGroup( int Group, float Delta )
{
	C3DANIMGROUPSTATE& G = Groups[Group];
	if( G.NextAnim != -1 )
	{
		G.Unknown30 = G.Frame;
		G.Unknown2C = G.Unknown28;
		G.Name = G.NextName;
		G.Anim = G.NextAnim;
		G.Frame = G.NextFrame;
		G.Type = 4;
		G.Unknown28 = G.NextUnknown28;
		G.Mode = C3DGROUP_BlendHold;
		G.BlendEnd = G.NextBlendEnd;
		G.BlendFrame = 0.f;
		G.NextName = "";
		G.NextAnim = -1;
		G.NextFrame = 0.f;
		G.NextUnknown28 = 0.f;
		G.NextBlendEnd = 0.f;
	}
	int Mode = G.Mode;
	if( Mode == C3DGROUP_Playing || Mode == C3DGROUP_Looping )
	{
		G.Unknown40 = 0;
		C3DMESH* M = G.Alt == 0 ? Mesh : C3DALTMESHOF(Mesh,G.Alt-1);
		float Length = M->AnimInfos[G.Anim].Rate;
		float Frame = Delta * G.Rate + G.Frame;
		G.Frame = Frame;
		if( Frame >= Length )
		{
			if( Mode == C3DGROUP_Playing )
			{
				G.Frame = Length;
				G.Mode = C3DGROUP_Stopped;
				if( AnimEnd )
					AnimEnd( this, &Name, &Mesh->Groups[Group].Name );
			}
			else if( Length == 0.0 )
				G.Frame = 0.f;
			else
				G.Frame = appFmod( Frame, Length );
		}
	}
	else if( Mode == C3DGROUP_BlendPlay || Mode == C3DGROUP_BlendLoop || Mode == C3DGROUP_BlendHold || Mode == C3DGROUP_FadeOut )
	{
		float Frame = Delta + G.BlendFrame;
		G.BlendStart = G.BlendFrame;
		G.BlendFrame = Frame;
		if( Frame >= G.BlendEnd )
		{
			G.BlendFrame = 0.f;
			G.BlendStart = 0.f;
			G.Unknown40 = 0;
			if( Mode == C3DGROUP_BlendPlay )
				G.Mode = C3DGROUP_Playing;
			else if( Mode == C3DGROUP_BlendLoop )
				G.Mode = C3DGROUP_Looping;
			else if( Mode == C3DGROUP_BlendHold )
				G.Mode = C3DGROUP_Stopped;
			else
			{
				G.Name = "NONACTIVE";
				G.Frame = 0.f;
				G.Mode = C3DGROUP_Stopped;
				G.BlendFrame = 0.f;
				G.BlendStart = 0.f;
				G.Unknown40 = 0;
				G.Target = NULL;
				G.TargetY = 0;
				G.TargetX = 0;
				G.TargetZ = 0;
				G.Blend = 0.f;
				G.Anim = -1;
				G.Type = 2;
				G.Rate = 1.f;
				G.BlendEnd = 1.f;
			}
		}
	}
	else G.Unknown40 = 0;
}

// Moves every playing group on by Delta frames, wrapping round.
void C3DMESHSTATE::AddFrames( float Delta )
{
	for( int i=0; i<Groups.Num; i++ )
	{
		if( Groups[i].Anim != -1 )
		{
			C3DMESH* M = Groups[i].Alt == 0 ? Mesh : C3DALTMESHOF(Mesh,Groups[i].Alt-1);
			float Length = M->AnimInfos[Groups[i].Anim].Rate;
			Groups[i].Frame = Delta + Groups[i].Frame;
			if( Length == 0.0 )
				Groups[i].Frame = 0.f;
			else
				Groups[i].Frame = appFmod( Groups[i].Frame, Length );
		}
	}
}

// Moves one group on by Delta frames, wrapping round.
void C3DMESHSTATE::AddFrames( int Group, float Delta )
{
	if( Group < Groups.Num )
	{
		C3DMESH* M = Groups[Group].Alt == 0 ? Mesh : C3DALTMESHOF(Mesh,Groups[Group].Alt-1);
		float Length = M->AnimInfos[Groups[Group].Anim].Rate;
		Groups[Group].Frame = Delta + Groups[Group].Frame;
		if( Length == 0.0 )
			Groups[Group].Frame = 0.f;
		else
			Groups[Group].Frame = appFmod( Groups[Group].Frame, Length );
	}
}

// Gives the group called GroupName the animation called Anim.
void C3DMESHSTATE::SetAnim( C3DSTRING& GroupName, C3DSTRING& Anim )
{
	for( int i=0; i<Mesh->Groups.Num; i++ )
	{
		if( Mesh->Groups[i].Name == GroupName )
		{
			Groups[i].Name = Anim;
			Groups[i].Anim = Mesh->FindAnim( Anim );
			return;
		}
	}
}

// Rests the mesh's skeleton on the current pose.
void C3DMESHSTATE::Rebase()
{
	Mesh->Root.Rebase( *Mesh, Root );
}

// Adds Other's animation groups that the mesh lacks, inactive.
void C3DMESHSTATE::AddGroups( C3DMESH& Other )
{
	for( int i=0; i<Other.Groups.Num; i++ )
	{
		int Found = 0;
		for( int j=0; j<Mesh->Groups.Num; j++ )
			if( Other.Groups[i].Name == Mesh->Groups[j].Name )
			{
				Found = 1;
				break;
			}
		if( Found )
			continue;
		C3DANIMGROUPSTATE G;
		G.Name = "NONACTIVE";
		G.Anim = -1;
		G.Frame = 0.f;
		G.Type = 1;
		Mesh->Groups.Add( Other.Groups[i] );
		Groups.Add( G );
	}
}

// Starts Anim in the group called GroupName, blending in over Blend
// frames, then playing it once. Starting a one-shot over a held group's
// animation marks the group (Unknown40).
void C3DMESHSTATE::PlayAnim( C3DSTRING& GroupName, C3DSTRING& Anim, int Type, float Rate, float Frame, float Blend )
{
	for( int i=0; i<Mesh->Groups.Num; i++ )
	{
		if( Mesh->Groups[i].Name == GroupName )
		{
			if( Groups[i].Type == 2 && Type == 1 && Groups[i].Name != "NONACTIVE" )
				Groups[i].Unknown40 = 1;
			else
				Groups[i].Unknown40 = 0;
			Groups[i].Name = Anim;
			Groups[i].Anim = Mesh->FindAnim( Anim );
			Groups[i].Frame = Frame;
			Groups[i].Type = Type;
			Groups[i].Mode = C3DGROUP_BlendPlay;
			Groups[i].Rate = Rate;
			Groups[i].BlendFrame = 0.f;
			Groups[i].BlendEnd = Blend;
			Groups[i].BlendStart = 0.f;
			return;
		}
	}
}

// As PlayAnim, but the animation loops.
void C3DMESHSTATE::LoopAnim( C3DSTRING& GroupName, C3DSTRING& Anim, int Type, float Rate, float Frame, float Blend )
{
	for( int i=0; i<Mesh->Groups.Num; i++ )
	{
		if( Mesh->Groups[i].Name == GroupName )
		{
			if( Groups[i].Type == 2 && Type == 1 && Groups[i].Name != "NONACTIVE" )
				Groups[i].Unknown40 = 1;
			else
				Groups[i].Unknown40 = 0;
			Groups[i].Name = Anim;
			Groups[i].Anim = Mesh->FindAnim( Anim );
			Groups[i].Frame = Frame;
			Groups[i].Type = Type;
			Groups[i].Mode = C3DGROUP_BlendLoop;
			Groups[i].Rate = Rate;
			Groups[i].BlendFrame = 0.f;
			Groups[i].BlendEnd = Blend;
			Groups[i].BlendStart = 0.f;
			return;
		}
	}
}

// Blends the group called GroupName into Anim's pose at Frame and holds it.
void C3DMESHSTATE::HoldAnim( C3DSTRING& GroupName, C3DSTRING& Anim, int Type, float Frame, float Blend )
{
	for( int i=0; i<Mesh->Groups.Num; i++ )
	{
		if( Mesh->Groups[i].Name == GroupName )
		{
			if( Groups[i].Type == 2 && Type == 1 && Groups[i].Name != "NONACTIVE" )
				Groups[i].Unknown40 = 1;
			else
				Groups[i].Unknown40 = 0;
			Groups[i].Name = Anim;
			Groups[i].Anim = Mesh->FindAnim( Anim );
			Groups[i].Frame = Frame;
			Groups[i].Type = Type;
			Groups[i].Mode = C3DGROUP_BlendHold;
			Groups[i].Rate = 1.f;
			Groups[i].BlendFrame = 0.f;
			Groups[i].BlendEnd = Blend;
			Groups[i].BlendStart = 0.f;
			return;
		}
	}
}

// Blends the group called GroupName out over Blend frames.
void C3DMESHSTATE::FadeOut( C3DSTRING& GroupName, float Blend )
{
	for( int i=0; i<Mesh->Groups.Num; i++ )
	{
		if( Mesh->Groups[i].Name == GroupName )
		{
			Groups[i].Mode = C3DGROUP_FadeOut;
			Groups[i].BlendFrame = 0.f;
			Groups[i].BlendEnd = Blend;
			Groups[i].BlendStart = 0.f;
			return;
		}
	}
}

/*-----------------------------------------------------------------------------
	Serialization and memory accounting.
-----------------------------------------------------------------------------*/

// Only the groups, IK targets, attachments and (from library version 12)
// the name are kept.
FArchive& operator<<( FArchive& Ar, C3DMESHSTATE& S )
{
	Ar.TagStart( C3DSTRING(typeid(C3DMESHSTATE).name()) );
	if( Ar.GetLibVersion() < 12 )
	{
		Ar << S.Groups;
		Ar << S.IKTargets;
		Ar << S.Attachments;
	}
	else
	{
		Ar << S.Groups;
		Ar << S.IKTargets;
		Ar << S.Attachments;
		Ar << S.Name;
	}
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHSTATE& S )
{
	Mem.AddType( C3DSTRING(typeid(C3DMESHSTATE).name()), sizeof(C3DMESHSTATE) );
	Mem << S.Mesh;
	Mem << S.Unknown004;
	Mem << S.Root;
	Mem << S.Verts;
	Mem << S.Unknown0CC;
	Mem << S.Unknown0D0;
	Mem << S.FxVerts;
	Mem << S.Bounds0;
	Mem << S.Bounds1;
	Mem << S.Bounds2;
	Mem << S.Groups;
	Mem << S.IKTargets;
	Mem << S.Attachments;
	Mem << S.Unknown15C;
	Mem << S.Name;
	Mem << (void*)S.AnimEnd;
	Mem << S.IKSolved;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Bone state transforms.
-----------------------------------------------------------------------------*/

// Multiplies M by the transforms of this bone and its parents, up to
// but not including Top and the root.
void C3DBONESTATE::GetWorldBelow( C3DTRMATRIX& M, C3DBONESTATE* Top )
{
	for( C3DBONESTATE* S=this; S!=Top && S->Parent; S=S->Parent )
		M = M * S->Local * S->Bone->Base;
}

// As GetWorldBelow, with the base transforms of Mesh's bones of the same
// names (where it has them).
void C3DBONESTATE::GetWorldIn( C3DMESH& Mesh, C3DTRMATRIX& M, C3DBONESTATE* Top )
{
	if( this != Top && Parent )
	{
		C3DTRMATRIX Base;
		C3DBONE* B = Mesh.Root.FindBone( Bone->Name );
		Base = B ? B->Base : Bone->Base;
		M = M * Local * Base;
		Parent->GetWorldIn( Mesh, M, Top );
	}
}

// Multiplies M by the transforms of this bone and all its parents.
void C3DBONESTATE::GetWorld( C3DTRMATRIX& M )
{
	M = M * Local * Bone->Base;
	if( Parent )
		Parent->GetWorld( M );
}

// As GetWorld, with the base transforms of Mesh's bones of the same names.
void C3DBONESTATE::GetWorldIn( C3DMESH& Mesh, C3DTRMATRIX& M )
{
	C3DTRMATRIX Base;
	C3DBONE* B = Mesh.Root.FindBone( Bone->Name );
	Base = B ? B->Base : Bone->Base;
	M = M * Local * Base;
	if( Parent )
		Parent->GetWorldIn( Mesh, M );
}

// Multiplies M by the base transforms of this bone and all its parents.
void C3DBONESTATE::GetBaseWorld( C3DTRMATRIX& M )
{
	M = M * Bone->Base;
	for( C3DBONESTATE* P=Parent; P; P=P->Parent )
		M = M * P->Bone->Base;
}

// Zeroes the angles (X yaw, Y pitch, Z roll) of the bone's posed rotation,
// measured against its rest rotation in world space, that are flagged.
void C3DBONESTATE::LockAngles( int& X, int& Y, int& Z )
{
	C3DTRMATRIX W;
	Bone->GetWorld( W );
	W.ClearTranslation();
	C3DTRMATRIX A;
	GetWorld( A );
	A.ClearTranslation();
	C3DTRMATRIX R = C3DInverse( W ) * A;
	float Yaw, Pitch, Roll;
	C3DGetAngles( R, &Yaw, &Pitch, &Roll );
	if( X )
		Yaw = 0.f;
	if( Y )
		Pitch = 0.f;
	if( Z )
		Roll = 0.f;
	R = C3DEulerMatrix( Yaw, Pitch, Roll );
	C3DTRMATRIX T = W * R * C3DInverse( A );
	Local = T * Local;
}

// Turns the bone so that the rotation from its rest pose to M keeps only
// the axes C3DAlignAxes keeps for X, Y and Z.
void C3DBONESTATE::Constrain( int& X, int& Y, int& Z, C3DTRMATRIX& M )
{
	C3DTRMATRIX W;
	Bone->GetWorld( W );
	W.ClearTranslation();
	M.ClearTranslation();
	C3DTRMATRIX R = C3DInverse( W ) * M;
	C3DAlignAxes( R, X, Y, Z );
	C3DTRMATRIX T = W * R * C3DInverse( M );
	Local = T * Local;
}

// Puts the bone's vertices (and those below) back into bone space from
// their posed positions in Verts.
void C3DBONESTATE::Unskin( C3DSARRAY<C3DVECT3>& Verts )
{
	C3DTRMATRIX W;
	GetWorld( W );
	W = C3DInverse( W );
	int i;
	for( i=0; i<Bone->Verts.Num; i++ )
		Bone->Verts[i] = Verts[Bone->VertIndices[i]] * W;
	for( i=0; i<Children.Num; i++ )
		Children[i].Unskin( Verts );
}

/*-----------------------------------------------------------------------------
	Keeping and blending poses along a chain.
-----------------------------------------------------------------------------*/

static void C3DKeepPose( C3DBONESTATE* S )
{
	S->Prev = S->Local;
}

// Keeps the poses from From up to (and including) To.
static void C3DKeepPoses( C3DBONESTATE* From, C3DBONESTATE* To )
{
	C3DBONESTATE* S = From;
	while( S )
	{
		C3DKeepPose( S );
		S = S->Parent;
		if( S == To->Parent )
			break;
	}
}

static void C3DBlendPose( C3DBONESTATE* S, float Alpha )
{
	C3DVECT3 PrevPos, PrevScale, NewPos, NewScale;
	C3DQUAT PrevRot, NewRot;
	C3DDecompose( S->Prev, PrevPos, PrevRot, PrevScale );
	C3DDecompose( S->Local, NewPos, NewRot, NewScale );
	PrevRot.MakeClosest( NewRot );
	C3DQUAT R;
	R = C3DSlerp( PrevRot, NewRot, Alpha );
	R.ToMatrix( S->Local );
	S->Local.SetTranslation( PrevPos );
}

// Blends the poses from From up to (and including) To from the kept ones.
static void C3DBlendPoses( C3DBONESTATE* From, C3DBONESTATE* To, float Alpha )
{
	C3DBONESTATE* S = From;
	while( S )
	{
		C3DBlendPose( S, Alpha );
		S = S->Parent;
		if( S == To->Parent )
			break;
	}
}
