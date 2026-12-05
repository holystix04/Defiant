/*=============================================================================
	C3DVect2.cpp: two-component vector math.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DVect2.h"

#define C3DABS(a) ((a) < 0.f ? -(a) : (a))

// Signed angle from this vector to V, in radians: negative when V lies
// clockwise of this one.
float C3DVECT2::AngleTo( C3DVECT2 V ) const
{
	C3DVECT2 A = C3DNormalize( *this );
	C3DVECT2 B = C3DNormalize( V );
	double Cos = B | A;
	if( Cos < -1.0 )
		Cos = -1.0;
	else if( Cos > 1.0 )
		Cos = 1.0;
	float Angle = appAcos( Cos );
	C3DVECT2 N( A.x, -A.y );
	if( N.y*B.x + N.x*B.y < 0.0 )
		Angle *= -1.f;
	return Angle;
}

// Unit vector along V, or the X axis when V has no length.
C3DVECT2 C3DNormalize( const C3DVECT2& V )
{
	float Len = appSqrt( V.x*V.x + V.y*V.y );
	if( Len != 0.f )
		return C3DVECT2( V.x/Len, V.y/Len );
	else
		return C3DVECT2( 1.f, 0.f );
}

int C3DIsXMinor( const C3DVECT2& V )
{
	if( C3DABS(V.x) >= C3DABS(V.y) )
		return 0;
	return 1;
}

int C3DIsXMajor( const C3DVECT2& V )
{
	if( C3DABS(V.x) <= C3DABS(V.y) )
		return 0;
	return 1;
}

// Whether P is on the inner side of all three edges of triangle ABC.
int C3DPointInTriangle( const C3DVECT2& P, const C3DVECT2& A, const C3DVECT2& B, const C3DVECT2& C )
{
	C3DVECT2 NA = B - A;
	NA.y = -NA.y;
	C3DVECT2 DA( P.x - A.x, P.y - A.y );
	if( NA.y*DA.x + DA.y*NA.x > 0.0 )
		return 0;
	C3DVECT2 NB = C - B;
	NB.y = -NB.y;
	C3DVECT2 DB( P.x - B.x, P.y - B.y );
	if( NB.y*DB.x + DB.y*NB.x > 0.0 )
		return 0;
	C3DVECT2 NC = A - C;
	NC.y = -NC.y;
	C3DVECT2 DC( P.x - C.x, P.y - C.y );
	if( NC.y*DC.x + DC.y*NC.x > 0.0 )
		return 0;
	return 1;
}
