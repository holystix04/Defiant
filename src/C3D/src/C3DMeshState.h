/*=============================================================================
	C3DMeshState.h: a mesh's posed state: the pose of every bone, the
	animation each group plays, IK targets and attachments.
=============================================================================*/

#ifndef _INC_C3DMESHSTATE
#define _INC_C3DMESHSTATE

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"
#include "C3DQuat.h"
#include "C3DBox3.h"

class FArchive;
class C3DMESH;
class C3DBONE;
class C3DIKCHAIN;
class C3DMESHSTATE;

// A quaternion is counted as four floats (the stats have no operator of
// their own for it).
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DQUAT& Q )
{
	Mem.AddType( C3DSTRING(typeid(C3DQUAT).name()), sizeof(C3DQUAT) );
	Mem << Q.x << Q.y << Q.z << Q.w;
	return Mem;
}

/*-----------------------------------------------------------------------------
	C3DBONESTATE.
-----------------------------------------------------------------------------*/

// sizeof 180. A bone's pose in one mesh instance, and through Children the
// poses below it. Local is the animated transform relative to the bone's
// base; Prev keeps an earlier pose to blend from. Group is the animation
// group driving the bone (or -1), OverlayGroup a type 6 group blended
// over it (or -1).
class C3DBONESTATE
{
public:
	C3DTRMATRIX Local;
	C3DTRMATRIX Prev;
	int Group;					// Animation group driving the bone, or -1.
	int OverlayGroup;			// A fading group blended over it, or -1.
	C3DVECT3 Pos;
	C3DQUAT Rot;
	C3DVECT3 Scale;
	C3DBONE* Bone;
	C3DBONESTATE* Parent;
	C3DSARRAY<C3DBONESTATE> Children;
	float Weight;

	C3DBONESTATE()
	{
		Group = -1;
		OverlayGroup = -1;
		Pos = C3DVECT3( 0.f, 0.f, 0.f );
		Rot.Identity();
		Scale = C3DVECT3( 1.f, 1.f, 1.f );
		Bone = NULL;
		Parent = NULL;
		Children.Init( 4, 0 );
		Weight = 1.f;
	}
	~C3DBONESTATE()
	{
	}

	// Building and searching the tree.
	void Reset();
	void SetBone( C3DBONE* InBone );
	C3DBONESTATE* FindBone( C3DSTRING& Name );

	// Blending from the kept pose.
	void KeepPose();
	void BlendFromKept( float Alpha );

	// Transforms.
	void Log( C3DTRMATRIX Parent );
	void GetWorldBelow( C3DTRMATRIX& M, C3DBONESTATE* Top );
	void GetWorldIn( C3DMESH& Mesh, C3DTRMATRIX& M, C3DBONESTATE* Top );
	void GetWorld( C3DTRMATRIX& M );
	void GetWorldIn( C3DMESH& Mesh, C3DTRMATRIX& M );
	void GetBaseWorld( C3DTRMATRIX& M );
	void LockAngles( int& X, int& Y, int& Z );
	void Constrain( int& X, int& Y, int& Z, C3DTRMATRIX& M );
	void Unskin( C3DSARRAY<C3DVECT3>& Verts );
};

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONESTATE& S );

/*-----------------------------------------------------------------------------
	C3DANIMGROUPSTATE.
-----------------------------------------------------------------------------*/

// What an animation group is doing.
enum
{
	C3DGROUP_Stopped	= 0,	// Holds Frame.
	C3DGROUP_Playing	= 1,	// Plays to the end, then stops.
	C3DGROUP_BlendPlay	= 2,	// Blends in, then plays.
	C3DGROUP_Looping	= 3,	// Plays round and round.
	C3DGROUP_BlendLoop	= 4,	// Blends in, then loops.
	C3DGROUP_BlendHold	= 5,	// Blends in, then holds.
	C3DGROUP_FadeOut	= 6,	// Blends out, then goes inactive.
};

// sizeof 120. The animation a group plays and the frame it is at. Modes 2,
// 4 and 5 blend from the pose the mesh had into it: the blend runs from
// BlendStart to BlendEnd and is at BlendFrame. A queued animation (Next*)
// takes over at the next update.
class C3DANIMGROUPSTATE
{
public:
	C3DSTRING GroupName;
	C3DSTRING Name;				// The group's animation, "NONACTIVE" for none.
	int Anim;
	int Alt;					// 0, or 1 + the index of an alternative mesh.
	float Frame;
	int Type;
	int Mode;
	float Rate;
	float Unknown28;
	float Unknown2C;
	float Unknown30;
	float BlendFrame;
	float BlendStart;
	float BlendEnd;
	int Unknown40;
	C3DSTRING NextName;
	int NextAnim;
	float NextFrame;
	float NextUnknown28;
	float NextBlendEnd;
	C3DSTRING Unknown5C;
	C3DBONESTATE* Target;		// A bone the group turns, if any.
	int TargetX;				// Axes to align (C3DAlignAxes); the memory stats count ints.
	int TargetY;
	int TargetZ;
	float Blend;

	C3DANIMGROUPSTATE()
	{
		GroupName = "";
		Name = "NONACTIVE";
		Anim = -1;
		Alt = 0;
		Frame = 0.f;
		Type = 2;
		Mode = C3DGROUP_Stopped;
		Rate = 1.f;
		Unknown28 = 1.f;
		BlendFrame = 0.f;
		BlendStart = 0.f;
		BlendEnd = 1.f;
		Unknown40 = 0;
		Unknown2C = 0.f;
		Unknown30 = 0.f;
		NextName = "";
		NextAnim = -1;
		NextFrame = 0.f;
		NextUnknown28 = 0.f;
		NextBlendEnd = 0.f;
		Target = NULL;
		TargetX = 0;
		TargetY = 0;
		TargetZ = 0;
		Blend = 0.f;
	}
	~C3DANIMGROUPSTATE()
	{
	}
	// Written out in the original: Blend is copied before the axes.
	C3DANIMGROUPSTATE& operator=( const C3DANIMGROUPSTATE& G )
	{
		GroupName = G.GroupName;
		Name = G.Name;
		Anim = G.Anim;
		Alt = G.Alt;
		Frame = G.Frame;
		Type = G.Type;
		Mode = G.Mode;
		Rate = G.Rate;
		Unknown28 = G.Unknown28;
		Unknown2C = G.Unknown2C;
		Unknown30 = G.Unknown30;
		BlendFrame = G.BlendFrame;
		BlendStart = G.BlendStart;
		BlendEnd = G.BlendEnd;
		Unknown40 = G.Unknown40;
		NextName = G.NextName;
		NextAnim = G.NextAnim;
		NextFrame = G.NextFrame;
		NextUnknown28 = G.NextUnknown28;
		NextBlendEnd = G.NextBlendEnd;
		Unknown5C = G.Unknown5C;
		Target = G.Target;
		Blend = G.Blend;
		TargetX = G.TargetX;
		TargetY = G.TargetY;
		TargetZ = G.TargetZ;
		return *this;
	}
};

// Before library version 12 only the animation, frame and type were kept.
inline FArchive& operator<<( FArchive& Ar, C3DANIMGROUPSTATE& G )
{
	Ar.TagStart( C3DSTRING(typeid(C3DANIMGROUPSTATE).name()) );
	if( Ar.GetLibVersion() < 12 )
	{
		Ar << G.Name;
		Ar << G.Frame;
		Ar << G.Type;
	}
	else
	{
		Ar << G.GroupName;
		Ar << G.Name;
		Ar << G.Alt;
		Ar << G.Frame;
		Ar << G.Type;
		Ar << G.Mode;
		Ar << G.Rate;
		Ar << G.Unknown28;
		Ar << G.Unknown2C;
		Ar << G.Unknown30;
		Ar << G.BlendFrame;
		Ar << G.BlendStart;
		Ar << G.BlendEnd;
		Ar << G.Unknown40;
		Ar << G.NextName;
		Ar << G.NextFrame;
		Ar << G.NextUnknown28;
		Ar << G.NextBlendEnd;
		Ar << G.Unknown5C;
		Ar << G.TargetX;
		Ar << G.TargetY;
		Ar << G.TargetZ;
	}
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DANIMGROUPSTATE& G )
{
	Mem.AddType( C3DSTRING(typeid(C3DANIMGROUPSTATE).name()), sizeof(C3DANIMGROUPSTATE) );
	Mem << G.GroupName;
	Mem << G.Name;
	Mem << G.Anim;
	Mem << G.Alt;
	Mem << G.Frame;
	Mem << G.Type;
	Mem << G.Mode;
	Mem << G.Rate;
	Mem << G.Unknown28;
	Mem << G.Unknown2C;
	Mem << G.Unknown30;
	Mem << G.BlendFrame;
	Mem << G.BlendStart;
	Mem << G.BlendEnd;
	Mem << G.Unknown40;
	Mem << G.NextName;
	Mem << G.NextAnim;
	Mem << G.NextFrame;
	Mem << G.NextUnknown28;
	Mem << G.NextBlendEnd;
	Mem << G.Unknown5C;
	Mem << G.Target;
	Mem << G.TargetX;
	Mem << G.TargetY;
	Mem << G.TargetZ;
	return Mem;
}

/*-----------------------------------------------------------------------------
	IK targets and attachments.
-----------------------------------------------------------------------------*/

// sizeof 92. Where one of a mesh's IK chains should reach.
class C3DIKTARGET
{
public:
	C3DSTRING Name;
	C3DMESH* Mesh;				// The mesh that owns the chain.
	int Chain;					// Its index in Mesh's IKChains.
	int Active;
	int Reset;					// Start the chain from its rest pose.
	int Mode;					// 0: reach Matrix's position; 1: turn the root to Matrix.
	C3DTRMATRIX Matrix;			// The target.
	float Weight;				// How far to move from the previous pose.
	C3DBONESTATE* RootState;	// Found on first use.
	C3DBONESTATE* EffectorState;

	C3DIKTARGET()
	{
		Mesh = NULL;
		Chain = 0;
		Active = 0;
		Mode = 0;
		RootState = NULL;
		EffectorState = NULL;
		Weight = 1.f;
		Reset = 1;
	}
};

inline FArchive& operator<<( FArchive& Ar, C3DIKTARGET& T )
{
	Ar.TagStart( C3DSTRING(typeid(C3DIKTARGET).name()) );
	Ar << T.Name;
	Ar << T.Active;
	Ar << T.Reset;
	Ar << T.Mode;
	Ar << T.Matrix;
	Ar << T.Weight;
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DIKTARGET& T )
{
	Mem.AddType( C3DSTRING(typeid(C3DIKTARGET).name()), sizeof(C3DIKTARGET) );
	Mem << T.Name;
	Mem << T.Mesh;
	Mem << T.Chain;
	Mem << T.Active;
	Mem << T.Reset;
	Mem << T.Mode;
	Mem << T.Matrix;
	Mem << T.Weight;
	Mem << T.RootState;
	Mem << T.EffectorState;
	return Mem;
}

// sizeof 80. An attachment point of this mesh held to one of another mesh.
class C3DATTACHSTATE
{
public:
	C3DSTRING Name;
	C3DMESHSTATE* Other;		// The mesh state attached to.
	C3DSTRING OtherPoint;		// The other mesh's attachment point.
	C3DSTRING Point;			// This mesh's.
	C3DTRMATRIX Matrix;			// Where Other sits relative to this mesh.

	C3DATTACHSTATE()
	{
		Other = NULL;
	}
};

inline FArchive& operator<<( FArchive& Ar, C3DATTACHSTATE& A )
{
	Ar.TagStart( C3DSTRING(typeid(C3DATTACHSTATE).name()) );
	Ar << A.Name;
	Ar << A.OtherPoint;
	Ar << A.Point;
	Ar << A.Matrix;
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DATTACHSTATE& A )
{
	Mem.AddType( C3DSTRING(typeid(C3DATTACHSTATE).name()), sizeof(C3DATTACHSTATE) );
	Mem << A.Name;
	Mem << A.Other;
	Mem << A.OtherPoint;
	Mem << A.Point;
	Mem << A.Matrix;
	return Mem;
}

/*-----------------------------------------------------------------------------
	C3DMESHSTATE.
-----------------------------------------------------------------------------*/

// Called when a group's animation has played to its end: the mesh state,
// its name and the group's name.
typedef void (*C3DANIMENDFUNC)( C3DMESHSTATE* State, C3DSTRING* Name, C3DSTRING* Group );

// sizeof 368.
class C3DMESHSTATE
{
public:
	C3DMESH* Mesh;
	int Unknown004;
	C3DBONESTATE Root;
	C3DSARRAY<C3DVECT3> Verts;		// The posed vertices.
	int Unknown0CC;
	int Unknown0D0;
	C3DSARRAY<C3DVECT3> FxVerts;	// The posed effect vertices.
	C3DBOX3 Bounds0;
	C3DBOX3 Bounds1;
	C3DBOX3 Bounds2;
	C3DSARRAY<C3DANIMGROUPSTATE> Groups;
	C3DSARRAY<C3DIKTARGET> IKTargets;
	C3DSARRAY<C3DATTACHSTATE> Attachments;
	int Unknown15C;
	C3DSTRING Name;
	C3DANIMENDFUNC AnimEnd;
	int IKSolved;

	C3DMESHSTATE()
	{
		Mesh = NULL;
		Unknown004 = 1;
		Unknown0CC = 0;
		Unknown0D0 = 0;
		FxVerts.Init( 10, 0 );
		Groups.Init( 10, 0 );
		IKTargets.Init( 10, 0 );
		Attachments.Init( 10, 0 );
		Unknown15C = 0;
		AnimEnd = NULL;
	}

	// Frees everything and forgets the mesh.
	void Empty()
	{
		Mesh = NULL;
		Unknown004 = 1;
		Root.Reset();
		Verts.Empty();
		Unknown0CC = 0;
		Unknown0D0 = 0;
		FxVerts.Empty();
		Bounds0.Reset();
		Bounds1.Reset();
		Bounds2.Reset();
		Groups.Empty();
		IKTargets.Empty();
		Attachments.Empty();
		Unknown15C = 0;
		Name = "";
		AnimEnd = NULL;
	}

	// Setting up.
	void SetMesh( C3DMESH* InMesh );
	void AddGroups( C3DMESH& Other );
	void Rebase();

	// Posing.
	void Animate();
	void Skin();
	void Blend();
	void BlendPacked();
	void BlendBuffer( C3DTRMATRIX& ToBuffer, C3DTRMATRIX& ToLocal, BYTE* Buffer, int NumVerts, int Stride );
	void Blend( C3DSARRAY<C3DVECT3>& Dest );
	void SolveIK();
	void SolveIKChain( C3DMESH* ChainMesh, C3DIKCHAIN& Chain, C3DIKTARGET& Target );
	void UpdateAttachments();

	// Playing animations.
	void Update( float Delta );
	void UpdateGroup( int Group, float Delta );
	void AddFrames( float Delta );
	void AddFrames( int Group, float Delta );
	void SetAnim( C3DSTRING& Group, C3DSTRING& Anim );
	void PlayAnim( C3DSTRING& Group, C3DSTRING& Anim, int Type, float Rate, float Frame, float Blend );
	void LoopAnim( C3DSTRING& Group, C3DSTRING& Anim, int Type, float Rate, float Frame, float Blend );
	void HoldAnim( C3DSTRING& Group, C3DSTRING& Anim, int Type, float Frame, float Blend );
	void FadeOut( C3DSTRING& Group, float Blend );
};

FArchive& operator<<( FArchive& Ar, C3DMESHSTATE& S );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHSTATE& S );

#endif
