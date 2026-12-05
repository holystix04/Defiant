/*=============================================================================
	C3DVect3.h: three-component vector, and its packed 32-bit form.
=============================================================================*/

#ifndef _INC_C3DVECT3
#define _INC_C3DVECT3

#include "C3DString.h"

class C3DCOMPVECT3;

// sizeof 12 (the typeid size its memory accounting pushes).
class C3DVECT3
{
public:
	float x, y, z;

	C3DVECT3() {}
	C3DVECT3( float InX, float InY, float InZ ) : x(InX), y(InY), z(InZ) {}
	C3DVECT3( const C3DVECT3& V ) : x(V.x), y(V.y), z(V.z) {}

	float Length() const
	{
		return appSqrt( x*x + y*y + z*z );
	}
	float& operator[]( int i )
	{
		return (&x)[i];
	}
	const float& operator[]( int i ) const
	{
		return (&x)[i];
	}

	C3DVECT3& operator=( const C3DVECT3& V )
	{
		x = V.x;
		y = V.y;
		z = V.z;
		return *this;
	}
	C3DVECT3& operator+=( const C3DVECT3& V )
	{
		x += V.x;
		y += V.y;
		z += V.z;
		return *this;
	}
	C3DVECT3& operator/=( float F )
	{
		x /= F;
		y /= F;
		z /= F;
		return *this;
	}
	C3DVECT3 operator+( const C3DVECT3& V ) const
	{
		return C3DVECT3( x + V.x, y + V.y, z + V.z );
	}
	C3DVECT3 operator*( float F ) const
	{
		return C3DVECT3( x*F, y*F, z*F );
	}
	C3DVECT3 operator-( const C3DVECT3& V ) const
	{
		return C3DVECT3( x - V.x, y - V.y, z - V.z );
	}
	// Cross product.
	C3DVECT3 operator^( const C3DVECT3& V ) const;

	// Each component clamped to at most one, to at least zero, or both.
	void ClampToOne();
	void ClampToZero();
	void ClampToUnit();

	// The 11:11:10 fixed-point form (eighths, eighths, quarters), as the
	// raw dword of a C3DCOMPVECT3.
	DWORD Compress() const;
	void Decompress( C3DCOMPVECT3 C );
};

// sizeof 4. A C3DVECT3 packed into one dword: x and y in signed 11-bit
// fields of eighths, z in the top 10 bits as quarters.
class C3DCOMPVECT3
{
public:
	int x : 11;
	int y : 11;
	int z : 10;
};

inline float C3DLength( const C3DVECT3& V )
{
	return appSqrt( V.x*V.x + V.y*V.y + V.z*V.z );
}
inline float C3DDot( const C3DVECT3& A, const C3DVECT3& B )
{
	return A.x*B.x + A.y*B.y + A.z*B.z;
}
inline C3DVECT3 operator*( float F, const C3DVECT3& V )
{
	return C3DVECT3( F*V.x, F*V.y, F*V.z );
}

inline C3DVECT3 operator/( const C3DVECT3& V, float F )
{
	C3DVECT3 R( V.x/F, V.y/F, V.z/F );
	return R;
}

// Archived as a tagged block of three floats.
inline FArchive& operator<<( FArchive& Ar, C3DVECT3& V )
{
	Ar.TagStart( C3DSTRING(typeid(C3DVECT3).name()) );
	Ar << V.x << V.y << V.z;
	Ar.TagEnd();
	return Ar;
}
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DVECT3& V )
{
	Mem.AddType( C3DSTRING(typeid(C3DVECT3).name()), sizeof(C3DVECT3) );
	Mem << V.x;
	Mem << V.y;
	Mem << V.z;
	return Mem;
}

// The packed form counts as one dword.
inline C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DCOMPVECT3& C )
{
	Mem.AddType( C3DSTRING(typeid(C3DCOMPVECT3).name()), sizeof(C3DCOMPVECT3) );
	Mem.Total += sizeof(C3DCOMPVECT3);
	return Mem;
}

// Index (0, 1 or 2) of the component with the largest or smallest magnitude.
int C3DMajorAxis( const C3DVECT3& V );
int C3DMinorAxis( const C3DVECT3& V );

C3DVECT3 C3DNormalize( const C3DVECT3& V );
C3DVECT3 C3DCross( const C3DVECT3& A, const C3DVECT3& B );

#endif
