/*=============================================================================
	C3DCylinder.h: bounding cylinders and spheres.
=============================================================================*/

#ifndef _INC_C3DCYLINDER
#define _INC_C3DCYLINDER

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"

// sizeof 16. A cylinder around the Z axis, from MinZ to MaxZ. Extra is
// only in data of library version 9 and later.
class C3DZCYLINDER
{
public:
	float MinZ;
	float MaxZ;
	float RadiusSq;
	float Extra;

	C3DZCYLINDER()
	{
		Reset();
	}
	// Empty: no height, no radius.
	void Reset()
	{
		MinZ = 1e38f;
		MaxZ = -1e38f;
		RadiusSq = 0.f;
		Extra = 0.f;
	}
	void Include( const C3DVECT3& P );
	int Intersect( const C3DVECT3& A, const C3DVECT3& B, float* T ) const;
};

FArchive& operator<<( FArchive& Ar, C3DZCYLINDER& C );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DZCYLINDER& C );

// sizeof 68. A Z cylinder in the space Matrix maps points into.
class C3DCYLINDER
{
public:
	C3DTRMATRIX Matrix;
	C3DZCYLINDER Cylinder;

	C3DCYLINDER()
	{
		Reset();
	}
	// No transform, empty cylinder.
	void Reset()
	{
		Matrix.Identity();
		Cylinder.Reset();
	}
	void Include( const C3DVECT3& P );
	int Intersect( const C3DVECT3& A, const C3DVECT3& B, float* T ) const;
};

FArchive& operator<<( FArchive& Ar, C3DCYLINDER& C );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DCYLINDER& C );

// sizeof 36. A sphere attached to a named bone.
class C3DSPHERE
{
public:
	C3DVECT3 Centre;
	C3DSTRING Name;
	C3DSTRING BoneName;
	int BoneIndex;
	float Radius;

	C3DSPHERE()
	{
		Centre.x = 0.f;
		Centre.y = 0.f;
		Centre.z = 0.f;
		Radius = 10.f;
		BoneIndex = 1;
	}
};

FArchive& operator<<( FArchive& Ar, C3DSPHERE& S );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSPHERE& S );

#endif
