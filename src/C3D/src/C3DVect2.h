/*=============================================================================
	C3DVect2.h: two-component vector.
=============================================================================*/

#ifndef _INC_C3DVECT2
#define _INC_C3DVECT2

#include "C3DString.h"

// sizeof 8 (the typeid size its memory accounting pushes).
class C3DVECT2
{
public:
	float x, y;

	C3DVECT2() {}
	C3DVECT2( float InX, float InY ) : x(InX), y(InY) {}
	C3DVECT2( const C3DVECT2& V ) : x(V.x), y(V.y) {}

	// Dot product.
	float operator|( const C3DVECT2& V ) const
	{
		return V.x*x + V.y*y;
	}

	C3DVECT2 operator-( const C3DVECT2& V ) const
	{
		return C3DVECT2( x - V.x, y - V.y );
	}

	float AngleTo( C3DVECT2 V ) const;
};

C3DVECT2 C3DNormalize( const C3DVECT2& V );
int C3DIsXMinor( const C3DVECT2& V );
int C3DIsXMajor( const C3DVECT2& V );
int C3DPointInTriangle( const C3DVECT2& P, const C3DVECT2& A, const C3DVECT2& B, const C3DVECT2& C );

inline FArchive& operator<<( FArchive& Ar, C3DVECT2& V )
{
	Ar.TagStart( C3DSTRING(typeid(C3DVECT2).name()) );
	Ar << V.x << V.y;
	Ar.TagEnd();
	return Ar;
}

inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DVECT2& V )
{
	Mem.AddType( C3DSTRING(typeid(C3DVECT2).name()), sizeof(C3DVECT2) );
	Mem << V.x << V.y;
	return Mem;
}

#endif
