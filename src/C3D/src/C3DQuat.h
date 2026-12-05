/*=============================================================================
	C3DQuat.h: quaternions.
=============================================================================*/

#ifndef _INC_C3DQUAT
#define _INC_C3DQUAT

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"

// An axis and a rotation about it, in radians.
class C3DAXISANGLE
{
public:
	C3DVECT3 Axis;
	float Angle;

	C3DAXISANGLE& operator=( const class C3DQUAT& Q );
	int Turns() const;
	void AddTurns( int N );
};

// sizeof 16. A rotation as a unit quaternion; (0,0,0,1) is no rotation.
class C3DQUAT
{
public:
	float x, y, z, w;

	C3DQUAT() {}
	C3DQUAT( float InX, float InY, float InZ, float InW )
	{
		x = InX;
		y = InY;
		z = InZ;
		w = InW;
	}
	// No rotation.
	C3DQUAT( EC3DIdentity )
	{
		x = y = z = 0.f;
		w = 1.f;
	}
	C3DQUAT( const C3DQUAT& Q ) : x(Q.x), y(Q.y), z(Q.z), w(Q.w) {}

	float& operator[]( int i )
	{
		return (&x)[i];
	}
	const float& operator[]( int i ) const
	{
		return (&x)[i];
	}
	void Identity()
	{
		x = y = z = 0.f;
		w = 1.f;
	}

	C3DQUAT operator-() const
	{
		C3DQUAT R;
		R.x = -x;
		R.y = -y;
		R.z = -z;
		R.w = -w;
		return R;
	}

	void ToMatrix( C3DTRMATRIX& M ) const;
	C3DQUAT& operator=( const C3DAXISANGLE& A );
	C3DQUAT& operator=( const C3DTRMATRIX& M );
	C3DQUAT& MakeClosest( const C3DQUAT& Q );
	int IsIdentity() const;
	int Equals( const C3DQUAT& Q ) const;
	C3DQUAT& operator*=( const C3DQUAT& Q );
	C3DQUAT& operator/=( const C3DQUAT& Q );
	C3DQUAT& operator*=( float S );
	C3DQUAT& Concat( const C3DQUAT& Q );
	C3DQUAT& operator/=( float S );
	void Normalize();
	C3DQUAT operator*( const C3DQUAT& Q ) const;
	C3DQUAT operator/( const C3DQUAT& Q ) const;
	C3DQUAT Mul( const C3DQUAT& Q ) const;
	C3DQUAT Div( const C3DQUAT& Q ) const;
	C3DQUAT& operator=( const class C3DCOMPQUAT& C );
};

C3DQUAT operator*( const C3DQUAT& Q, float S );
C3DQUAT operator*( float S, const C3DQUAT& Q );
C3DQUAT operator/( const C3DQUAT& Q, float S );
C3DQUAT C3DInverse( const C3DQUAT& Q );
C3DQUAT C3DConjugate( const C3DQUAT& Q );
C3DQUAT C3DLog( const C3DQUAT& Q );
C3DQUAT C3DExp( const C3DQUAT& Q );
void C3DPostRotate( C3DTRMATRIX& M, const C3DQUAT& Q );
void C3DPreRotate( const C3DQUAT& Q, C3DTRMATRIX& M );
C3DQUAT C3DRotate( const C3DTRMATRIX& M, const C3DQUAT& Q );
C3DQUAT C3DSlerp( const C3DQUAT& A, const C3DQUAT& B, float Alpha );
C3DQUAT C3DLogRatio( const C3DQUAT& A, const C3DQUAT& B );
C3DQUAT C3DSquadTangent( const C3DQUAT& Prev, const C3DQUAT& Q, const C3DQUAT& Next );
C3DQUAT C3DSquad( const C3DQUAT& Q0, const C3DQUAT& A, const C3DQUAT& B, const C3DQUAT& Q1, float Alpha );
C3DQUAT C3DQuatFromEuler( float X, float Y, float Z );
C3DQUAT C3DQuatMulVector( const C3DQUAT& Q, const C3DVECT3& V );
C3DQUAT C3DQuatFromAxisAngle( float Angle, const C3DVECT3& Axis );
void C3DQuatToAxisAngle( const C3DQUAT& Q, float& Angle, C3DVECT3& Axis );
float C3DAngleBetween( const C3DQUAT& A, const C3DQUAT& B, C3DVECT3& Axis );
C3DQUAT C3DSquadAxis( float Angle, const C3DVECT3& Axis, const C3DQUAT& Q0, const C3DQUAT& A, const C3DQUAT& B, const C3DQUAT& Q1, float Alpha );
void C3DDecompose( const C3DTRMATRIX& M, C3DVECT3& Pos, C3DQUAT& Rot, C3DVECT3& Scale );
void C3DQuatToEuler( const C3DQUAT& Q, C3DVECT3& Euler );
void C3DEulerToQuat( const C3DVECT3& Euler, C3DQUAT& Q );

extern C3DQUAT C3DQuatIdentity;

// sizeof 6 (packed to 2: the memory stats and the files use 6 bytes). A
// unit quaternion packed into 11+11+10 bits for x, y and z and 16 bits for
// w, each mapped from [-1,1].
#pragma pack(push,2)
class C3DCOMPQUAT
{
public:
	unsigned X : 11;
	unsigned Y : 11;
	unsigned Z : 10;
	unsigned short W;

	C3DCOMPQUAT& operator=( const C3DCOMPQUAT& C )
	{
		X = C.X;
		Y = C.Y;
		Z = C.Z;
		W = C.W;
		return *this;
	}
	C3DCOMPQUAT& operator=( const C3DQUAT& Q );
};
#pragma pack(pop)

// Archived as a tagged block of four floats.
inline FArchive& operator<<( FArchive& Ar, C3DQUAT& Q )
{
	Ar.TagStart( C3DSTRING(typeid(C3DQUAT).name()) );
	Ar << Q.x;
	Ar << Q.y;
	Ar << Q.z;
	Ar << Q.w;
	Ar.TagEnd();
	return Ar;
}

// Archived as a tagged block of its six bytes.
inline FArchive& operator<<( FArchive& Ar, C3DCOMPQUAT& C )
{
	Ar.TagStart( C3DSTRING(typeid(C3DCOMPQUAT).name()) );
	Ar.Serialize( &C, sizeof(C3DCOMPQUAT) );
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DCOMPQUAT& C )
{
	Mem.AddType( C3DSTRING(typeid(C3DCOMPQUAT).name()), sizeof(C3DCOMPQUAT) );
	Mem.Total += sizeof(C3DCOMPQUAT);
	return Mem;
}

#endif
