/*=============================================================================
	C3DBox3.cpp: axis-aligned box.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DBox3.h"

#define C3DBOX3_BIG 1e30f

// Starts empty: Min at the top of the range, Max at the bottom.
C3DBOX3::C3DBOX3()
{
	Min.x = Min.y = Min.z = C3DBOX3_BIG;
	Max.x = Max.y = Max.z = -C3DBOX3_BIG;
}

void C3DBOX3::Reset()
{
	Min.x = Min.y = Min.z = C3DBOX3_BIG;
	Max.x = Max.y = Max.z = -C3DBOX3_BIG;
}

void C3DBOX3::SetInfinite()
{
	Min.x = Min.y = Min.z = -C3DBOX3_BIG;
	Max.x = Max.y = Max.z = C3DBOX3_BIG;
}

// Corner Index (0-7): bit 0 picks Max.x, bit 1 Max.y, bit 2 Max.z.
C3DVECT3 C3DBOX3::GetCorner( int Index ) const
{
	return C3DVECT3
	(
		(Index & 1) ? Max.x : Min.x,
		(Index & 2) ? Max.y : Min.y,
		(Index & 4) ? Max.z : Min.z
	);
}

// The box around all eight corners after transforming them by M.
C3DBOX3 C3DBOX3::Transform( const C3DTRMATRIX& M ) const
{
	C3DBOX3 Result;
	for( int i=0; i<8; i++ )
		Result += GetCorner(i) * M;
	return Result;
}

C3DBOX3& C3DBOX3::operator+=( const C3DVECT3& P )
{
	if( Min.x > P.x ) Min.x = P.x;
	if( Min.y > P.y ) Min.y = P.y;
	if( Min.z > P.z ) Min.z = P.z;
	if( Max.x < P.x ) Max.x = P.x;
	if( Max.y < P.y ) Max.y = P.y;
	if( Max.z < P.z ) Max.z = P.z;
	return *this;
}

C3DBOX3& C3DBOX3::operator+=( const C3DBOX3& B )
{
	if( Min.x > B.Min.x ) Min.x = B.Min.x;
	if( Min.y > B.Min.y ) Min.y = B.Min.y;
	if( Min.z > B.Min.z ) Min.z = B.Min.z;
	if( Max.x < B.Max.x ) Max.x = B.Max.x;
	if( Max.y < B.Max.y ) Max.y = B.Max.y;
	if( Max.z < B.Max.z ) Max.z = B.Max.z;
	return *this;
}

float C3DBOX3::Volume() const
{
	C3DVECT3 Size = Max - Min;
	return Size.x * Size.y * Size.z;
}

// A cube of edge Size around Centre.
void C3DBOX3::SetCube( const C3DVECT3& Centre, float Size )
{
	float Half = Size * 0.5f;
	Min = C3DVECT3( Centre.x-Half, Centre.y-Half, Centre.z-Half );
	Max = C3DVECT3( Centre.x+Half, Centre.y+Half, Centre.z+Half );
}

// Grows every side by Amount; an empty box first becomes the origin.
void C3DBOX3::Expand( float Amount )
{
	if( IsEmpty() )
		Min = Max = C3DVECT3( 0.f, 0.f, 0.f );
	Min.x -= Amount;
	Min.y -= Amount;
	Min.z -= Amount;
	Max.x += Amount;
	Max.y += Amount;
	Max.z += Amount;
}

int C3DBOX3::IsEmpty() const
{
	if( Min.x > Max.x )
		return 1;
	if( Min.y > Max.y )
		return 1;
	if( Min.z > Max.z )
		return 1;
	return 0;
}

// Scales the box by S about its centre.
void C3DBOX3::ScaleAboutCentre( float S )
{
	C3DVECT3 Centre = GetCentre();
	Min = (Min - Centre) * S + Centre;
	Max = (Max - Centre) * S + Centre;
}

void C3DBOX3::Scale( float X, float Y, float Z )
{
	Min.x *= X;
	Min.y *= Y;
	Min.z *= Z;
	Max.x *= X;
	Max.y *= Y;
	Max.z *= Z;
}

void C3DBOX3::Translate( const C3DVECT3& V )
{
	Min.x += V.x;
	Min.y += V.y;
	Min.z += V.z;
	Max.x += V.x;
	Max.y += V.y;
	Max.z += V.z;
}

// Whether the boxes touch or overlap.
int C3DBOX3::Intersects( const C3DBOX3& B ) const
{
	if( Min.x > B.Max.x ) return 0;
	if( Min.y > B.Max.y ) return 0;
	if( Min.z > B.Max.z ) return 0;
	if( Max.x < B.Min.x ) return 0;
	if( Max.y < B.Min.y ) return 0;
	if( Max.z < B.Min.z ) return 0;
	return 1;
}

// Whether P is inside the box or on its surface.
int C3DBOX3::Contains( const C3DVECT3& P ) const
{
	if( Min.x > P.x ) return 0;
	if( Min.y > P.y ) return 0;
	if( Min.z > P.z ) return 0;
	if( Max.x < P.x ) return 0;
	if( Max.y < P.y ) return 0;
	if( Max.z < P.z ) return 0;
	return 1;
}

// Grows the box around Num points, transformed by M when one is given.
void C3DBOX3::AddPoints( const C3DVECT3* Points, int Num, const C3DTRMATRIX* M )
{
	int i;
	if( M )
	{
		for( i=0; i<Num; i++ )
			*this += Points[i] * *M;
	}
	else
	{
		for( i=0; i<Num; i++ )
			*this += Points[i];
	}
}

// Whether the boxes share some volume (touching faces don't count).
int C3DBOX3::Overlaps( const C3DBOX3& B ) const
{
	if( B.Min.x >= Max.x ) return 0;
	if( B.Min.y >= Max.y ) return 0;
	if( B.Min.z >= Max.z ) return 0;
	if( Min.x >= B.Max.x ) return 0;
	if( Min.y >= B.Max.y ) return 0;
	if( Min.z >= B.Max.z ) return 0;
	return 1;
}

// Blends from A (Alpha 0) to B (Alpha 1).
void C3DBOX3::Lerp( const C3DBOX3& A, const C3DBOX3& B, float Alpha )
{
	Min = A.Min * (1.0 - Alpha) + Alpha * B.Min;
	Max = A.Max * (1.0 - Alpha) + Alpha * B.Max;
}

FArchive& operator<<( FArchive& Ar, C3DBOX3& B )
{
	Ar.TagStart( C3DSTRING(typeid(C3DBOX3).name()) );
	Ar << B.Min << B.Max;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DBOX3& B )
{
	Mem.AddType( C3DSTRING(typeid(C3DBOX3).name()), sizeof(C3DBOX3) );
	Mem << B.Min << B.Max;
	return Mem;
}
