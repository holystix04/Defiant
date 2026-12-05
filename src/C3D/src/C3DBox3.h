/*=============================================================================
	C3DBox3.h: axis-aligned box.
=============================================================================*/

#ifndef _INC_C3DBOX3
#define _INC_C3DBOX3

#include "C3DString.h"
#include "C3DVect3.h"
#include "C3DTrMatrix.h"

// sizeof 24. Empty while any Min component is above the Max one.
class C3DBOX3
{
public:
	C3DVECT3 Min;
	C3DVECT3 Max;

	C3DBOX3();
	void Reset();
	void SetInfinite();
	C3DVECT3 GetCorner( int Index ) const;
	C3DBOX3 Transform( const C3DTRMATRIX& M ) const;
	C3DBOX3& operator+=( const C3DVECT3& P );
	C3DBOX3& operator+=( const C3DBOX3& B );
	float Volume() const;
	void SetCube( const C3DVECT3& Centre, float Size );
	void Expand( float Amount );
	int IsEmpty() const;
	void ScaleAboutCentre( float S );
	void Scale( float X, float Y, float Z );
	void Translate( const C3DVECT3& V );
	int Intersects( const C3DBOX3& B ) const;
	int Contains( const C3DVECT3& P ) const;
	void AddPoints( const C3DVECT3* Points, int Num, const C3DTRMATRIX* M );
	int Overlaps( const C3DBOX3& B ) const;
	void Lerp( const C3DBOX3& A, const C3DBOX3& B, float Alpha );

	C3DVECT3 GetCentre() const
	{
		return (Min + Max) / 2.f;
	}
};

FArchive& operator<<( FArchive& Ar, C3DBOX3& B );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBOX3& B );

#endif
