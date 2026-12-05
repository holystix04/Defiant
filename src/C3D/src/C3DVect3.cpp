/*=============================================================================
	C3DVect3.cpp: three-component vector math.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DVect3.h"

#define C3DABS(a) ((a) < 0.f ? -(a) : (a))

C3DVECT3 C3DVECT3::operator^( const C3DVECT3& V ) const
{
	return C3DVECT3( y*V.z - V.y*z, z*V.x - x*V.z, V.y*x - y*V.x );
}

void C3DVECT3::ClampToOne()
{
	if( x > 1.f )
		x = 1.f;
	if( y > 1.f )
		y = 1.f;
	if( z > 1.f )
		z = 1.f;
}

void C3DVECT3::ClampToZero()
{
	if( x < 0.f )
		x = 0.f;
	if( y < 0.f )
		y = 0.f;
	if( z < 0.f )
		z = 0.f;
}

void C3DVECT3::ClampToUnit()
{
	if( x > 1.f )
		x = 1.f;
	else if( x < 0.f )
		x = 0.f;
	if( y > 1.f )
		y = 1.f;
	else if( y < 0.f )
		y = 0.f;
	if( z > 1.f )
		z = 1.f;
	else if( z < 0.f )
		z = 0.f;
}

DWORD C3DVECT3::Compress() const
{
	C3DCOMPVECT3 C;
	C.x = (int)(x*8.f);
	C.y = (int)(y*8.f);
	C.z = (int)(z*4.f);
	return *(DWORD*)&C;
}

void C3DVECT3::Decompress( C3DCOMPVECT3 C )
{
	x = C.x*0.125f;
	y = C.y*0.125f;
	z = C.z*0.25f;
}

// The casts decide which of the two is loaded first.
int C3DMajorAxis( const C3DVECT3& V )
{
	double AX = C3DABS(V.x);
	float AY = C3DABS(V.y);
	if( (float)AX >= (double)AY )
	{
		if( (float)AX >= C3DABS(V.z) )
			return 0;
	}
	else
	{
		if( AY >= C3DABS(V.z) )
			return 1;
	}
	return 2;
}

int C3DMinorAxis( const C3DVECT3& V )
{
	double AX = C3DABS(V.x);
	float AY = C3DABS(V.y);
	if( (float)AX <= (double)AY )
	{
		if( (float)AX <= C3DABS(V.z) )
			return 0;
	}
	else
	{
		if( AY <= C3DABS(V.z) )
			return 1;
	}
	return 2;
}

// Unit vector along V, or the X axis when V has no length.
C3DVECT3 C3DNormalize( const C3DVECT3& V )
{
	float Len = C3DLength( V );
	if( Len != 0.f )
		return C3DVECT3( V.x/Len, V.y/Len, V.z/Len );
	else
		return C3DVECT3( 1.f, 0.f, 0.f );
}

C3DVECT3 C3DCross( const C3DVECT3& A, const C3DVECT3& B )
{
	return C3DVECT3( A.y*B.z - A.z*B.y, A.z*B.x - A.x*B.z, A.x*B.y - A.y*B.x );
}
