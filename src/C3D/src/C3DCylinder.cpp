/*=============================================================================
	C3DCylinder.cpp: bounding cylinders and spheres.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DCylinder.h"

/*-----------------------------------------------------------------------------
	C3DZCYLINDER.
-----------------------------------------------------------------------------*/

// Grows the cylinder to take in P.
void C3DZCYLINDER::Include( const C3DVECT3& P )
{
	if( P.z < MinZ )
		MinZ = P.z;
	if( P.z > MaxZ )
		MaxZ = P.z;
	float DistSq = P.x*P.x + P.y*P.y;
	if( DistSq > RadiusSq )
		RadiusSq = DistSq;
}

// Where the segment from A to B enters or leaves the cylinder's side
// (0 at A, 1 at B). Hits beyond the end caps don't count.
int C3DZCYLINDER::Intersect( const C3DVECT3& A, const C3DVECT3& B, float* T ) const
{
	float AA = A.x*A.x + A.y*A.y;
	float AB = A.x*B.x + A.y*B.y;
	float QA = B.x*B.x + B.y*B.y + AA - 2.f*AB;
	float QB = 2.f*(AB - AA);
	float Disc = QB*QB - 4.f*QA*(AA - RadiusSq);
	if( Disc > 0.f )
	{
		float Root = appSqrt(Disc) / (2.f*QA);
		float Mid = -QB / (2.f*QA);
		float T0 = Mid + Root;
		float T1 = Mid - Root;
		if( T0 >= 0.f && T0 <= 1.f )
		{
			float Z = (1.f-T0)*A.z + T0*B.z;
			if( Z > MinZ && Z < MaxZ )
			{
				*T = T0;
				return 1;
			}
		}
		if( T1 >= 0.f && T1 <= 1.f )
		{
			float Z = (1.f-T1)*A.z + T1*B.z;
			if( Z > MinZ && Z < MaxZ )
			{
				*T = T1;
				return 1;
			}
		}
	}
	return 0;
}

FArchive& operator<<( FArchive& Ar, C3DZCYLINDER& C )
{
	Ar.TagStart( C3DSTRING(typeid(C3DZCYLINDER).name()) );
	if( Ar.GetLibVersion() < 9 )
		Ar << C.MinZ << C.MaxZ << C.RadiusSq;
	else
		Ar << C.MinZ << C.MaxZ << C.RadiusSq << C.Extra;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DZCYLINDER& C )
{
	Mem.AddType( C3DSTRING(typeid(C3DZCYLINDER).name()), sizeof(C3DZCYLINDER) );
	Mem << C.MinZ;
	Mem << C.MaxZ;
	Mem << C.RadiusSq;
	Mem << C.Extra;
	return Mem;
}

/*-----------------------------------------------------------------------------
	C3DCYLINDER.
-----------------------------------------------------------------------------*/

void C3DCYLINDER::Include( const C3DVECT3& P )
{
	C3DVECT3 Local = P * Matrix;
	Cylinder.Include( Local );
}

int C3DCYLINDER::Intersect( const C3DVECT3& A, const C3DVECT3& B, float* T ) const
{
	C3DVECT3 LocalA = A * Matrix;
	C3DVECT3 LocalB = B * Matrix;
	return Cylinder.Intersect( LocalA, LocalB, T );
}

FArchive& operator<<( FArchive& Ar, C3DCYLINDER& C )
{
	Ar.TagStart( C3DSTRING(typeid(C3DCYLINDER).name()) );
	Ar << C.Matrix << C.Cylinder;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DCYLINDER& C )
{
	Mem.AddType( C3DSTRING(typeid(C3DCYLINDER).name()), sizeof(C3DCYLINDER) );
	Mem << C.Matrix;
	Mem << C.Cylinder;
	return Mem;
}

/*-----------------------------------------------------------------------------
	C3DSPHERE.
-----------------------------------------------------------------------------*/

// The name isn't stored; it is set up after loading.
FArchive& operator<<( FArchive& Ar, C3DSPHERE& S )
{
	Ar.TagStart( C3DSTRING(typeid(C3DSPHERE).name()) );
	Ar << S.BoneName << S.Centre << S.Radius << S.BoneIndex;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DSPHERE& S )
{
	Mem.AddType( C3DSTRING(typeid(C3DSPHERE).name()), sizeof(C3DSPHERE) );
	Mem << S.Centre;
	Mem << S.Name;
	Mem << S.BoneName;
	Mem << S.BoneIndex;
	Mem << S.Radius;
	return Mem;
}
