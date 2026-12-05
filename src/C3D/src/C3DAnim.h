/*=============================================================================
	C3DAnim.h: animation keys and the animations made of them.
=============================================================================*/

#ifndef _INC_C3DANIM
#define _INC_C3DANIM

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DQuat.h"
#include "C3DBox3.h"

class FArchive;
class C3DMESHSTATE;
class C3DANIMGROUPSTATE;

// Plain bytes count their type and add their size.
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, BYTE& B )
{
	Mem.AddType( C3DSTRING(typeid(BYTE).name()), sizeof(BYTE) );
	Mem.Total += sizeof(BYTE);
	return Mem;
}

/*-----------------------------------------------------------------------------
	Bone animation keys.
-----------------------------------------------------------------------------*/

// sizeof 16. A bone position at a frame.
class C3DPOSKEY
{
public:
	float Time;
	C3DVECT3 Pos;

	C3DPOSKEY() {}
};

inline FArchive& operator<<( FArchive& Ar, C3DPOSKEY& K )
{
	Ar.TagStart( C3DSTRING(typeid(C3DPOSKEY).name()) );
	Ar << K.Time;
	Ar << K.Pos;
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DPOSKEY& K )
{
	Mem.AddType( C3DSTRING(typeid(C3DPOSKEY).name()), sizeof(C3DPOSKEY) );
	Mem << K.Time;
	Mem << K.Pos;
	return Mem;
}

// sizeof 16. A bone scale at a frame. Only old files have them; they are
// read and dropped.
class C3DSCLKEY
{
public:
	float Time;
	C3DVECT3 Scale;

	C3DSCLKEY() {}
};

inline FArchive& operator<<( FArchive& Ar, C3DSCLKEY& K )
{
	Ar.TagStart( C3DSTRING(typeid(C3DSCLKEY).name()) );
	Ar << K.Time;
	Ar << K.Scale;
	Ar.TagEnd();
	return Ar;
}

// sizeof 12. A packed bone rotation at a frame.
class C3DROTKEY
{
public:
	float Time;
	C3DCOMPQUAT Rot;
};

// Format 1 files keep the packed rotation, format 0 files a full
// quaternion. Before library version 17 a second quaternion followed in
// files that are not format 1; it is read and dropped.
inline FArchive& operator<<( FArchive& Ar, C3DROTKEY& K )
{
	Ar.TagStart( C3DSTRING(typeid(C3DROTKEY).name()) );
	if( Ar.GetLibVersion() < 17 )
	{
		Ar << K.Time;
		if( Ar.GetFormat() == 1 )
			Ar << K.Rot;
		else if( Ar.GetFormat() == 0 )
		{
			C3DQUAT Q;
			Ar << Q;
			K.Rot = Q;
		}
		C3DQUAT Old( C3D_IDENTITY );
		if( Ar.GetFormat() != 1 )
			Ar << Old;
	}
	else
	{
		Ar << K.Time;
		if( Ar.GetFormat() == 1 )
			Ar << K.Rot;
		else if( Ar.GetFormat() == 0 )
		{
			C3DQUAT Q;
			Ar << Q;
			K.Rot = Q;
		}
		else Ar << K.Rot;
	}
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DROTKEY& K )
{
	Mem.AddType( C3DSTRING(typeid(C3DROTKEY).name()), sizeof(C3DROTKEY) );
	Mem << K.Time;
	Mem << K.Rot;
	return Mem;
}

/*-----------------------------------------------------------------------------
	Mesh animation keys.
-----------------------------------------------------------------------------*/

// sizeof 60. One frame of a vertex animation. Every vertex is packed into
// a C3DCOMPVECT3 in the mesh's fixed-point units; the mesh's effect
// vertices are kept unpacked. Bounds is the box around the packed ones.
class C3DMESHKEY
{
public:
	float Time;
	C3DSARRAY<C3DCOMPVECT3> Packed;
	C3DSARRAY<C3DVECT3> FxVerts;
	C3DBOX3 Bounds;

	void CalcBounds();
};

FArchive& operator<<( FArchive& Ar, C3DMESHKEY& K );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHKEY& K );

// sizeof 20. One frame of a vertex animation, unpacked.
class C3DUNCOMPMESHKEY
{
public:
	float Time;
	C3DSARRAY<C3DVECT3> Verts;
};

FArchive& operator<<( FArchive& Ar, C3DUNCOMPMESHKEY& K );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DUNCOMPMESHKEY& K );

/*-----------------------------------------------------------------------------
	Animations.
-----------------------------------------------------------------------------*/

// What happens past an animation's last key.
enum
{
	C3DANIM_Loop	= 1,	// Wraps round to the first key.
	C3DANIM_Hold	= 2,	// Stays on the last key.
};

// sizeof 24. An animation's name, its play rate, how it ends, and the
// group it plays in.
class C3DANIMINFO
{
public:
	C3DSTRING Name;
	float Rate;
	int Type;
	C3DSTRING Group;

	C3DANIMINFO()
	{
		Rate = 0.f;
		Type = C3DANIM_Hold;
		Group = "NOGROUP";
	}
	~C3DANIMINFO()
	{
	}
};

FArchive& operator<<( FArchive& Ar, C3DANIMINFO& A );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DANIMINFO& A );

// sizeof 16. A vertex animation: one packed key per frame.
class C3DMESHANIM
{
public:
	C3DSARRAY<C3DMESHKEY> Keys;

	C3DMESHANIM()
	{
		Keys.Init( 5, 0 );
	}

	void Sample( C3DANIMINFO& Info, C3DANIMGROUPSTATE& Group, C3DMESHSTATE& State, C3DBOX3& Box, int& NumVerts, BYTE DoFx );
	void Empty();
};

FArchive& operator<<( FArchive& Ar, C3DMESHANIM& A );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DMESHANIM& A );

// sizeof 36. One animation's keys for one bone. ConstPos and ConstRot mark
// tracks that keep their first key throughout.
class C3DBONEANIM
{
public:
	C3DSARRAY<C3DPOSKEY> PosKeys;
	C3DSARRAY<C3DROTKEY> RotKeys;
	BYTE ConstPos;
	BYTE ConstRot;

	C3DBONEANIM()
	{
		PosKeys.Init( 5, 0 );
		RotKeys.Init( 5, 0 );
		ConstPos = 0;
		ConstRot = 0;
	}

	void GetKey( C3DANIMINFO& Info, float Frame, C3DVECT3& Scale, C3DQUAT& Rot, C3DVECT3& Pos );
	void Prepare( C3DANIMINFO& Info );
	void ScalePositions( float X, float Y, float Z );
	void Empty();
};

FArchive& operator<<( FArchive& Ar, C3DBONEANIM& A );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBONEANIM& A );

// sizeof 36. A vertex animation kept unpacked.
class C3DSKINANIM
{
public:
	int Unknown00;
	C3DSARRAY<int> Frames;
	C3DSARRAY<C3DUNCOMPMESHKEY> Keys;

	C3DSKINANIM()
	{
		Keys.Init( 5, 0 );
	}

	void EmptyKeys();
	void Empty();
};

FArchive& operator<<( FArchive& Ar, C3DSKINANIM& A );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSKINANIM& A );

#endif
