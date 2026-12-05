/*=============================================================================
	UnMath.cpp: vector maths that is not inline, and the global tables.
=============================================================================*/

#include "CorePrivate.h"

/*-----------------------------------------------------------------------------
	FGlobalMath.
-----------------------------------------------------------------------------*/

FGlobalMath::FGlobalMath()
:	WorldMin			(-32700.0,-32700.0,-32700.0),
	WorldMax			(32700.0,32700.0,32700.0),
	UnitCoords			(FVector(0,0,0),FVector(1,0,0),FVector(0,1,0),FVector(0,0,1)),
	UnitScale			(FVector(1,1,1),0.0,SHEER_ZX),
	ViewCoords			(FVector(0,0,0),FVector(0,1,0),FVector(0,0,-1),FVector(1,0,0))
{
	// Sines of every angle the tables resolve, and square roots of 0..1.
	INT i;
	for( i=0; i<NUM_ANGLES; i++ )
		TrigFLOAT[i] = appSin((FLOAT)i * 2.0 * PI / (FLOAT)NUM_ANGLES);
	for( i=0; i<NUM_SQRTS; i++ )
		SqrtFLOAT[i] = appSqrt((FLOAT)i / 16384.0);
}

/*-----------------------------------------------------------------------------
	FVector.
-----------------------------------------------------------------------------*/

// The yaw and pitch a vector points along (it says nothing of roll).
FRotator FVector::Rotation()
{
	FRotator R;
	R.Yaw   = (INT)(appAtan2(Y,X) * (FLOAT)MAXWORD / (2.0*PI));
	R.Pitch = (INT)(appAtan2(Z,appSqrt(X*X+Y*Y)) * (FLOAT)MAXWORD / (2.0*PI));
	R.Roll  = 0;
	return R;
}

// Two axes at right angles to this normal, for laying out a plane.
void FVector::FindBestAxisVectors( FVector& Axis1, FVector& Axis2 )
{
	guard(FindBestAxisVectors);
	FLOAT NX = Abs(X);
	FLOAT NY = Abs(Y);
	FLOAT NZ = Abs(Z);
	if( NZ>NX && NZ>NY )	Axis1 = FVector(1,0,0);
	else					Axis1 = FVector(0,0,1);
	Axis1 = (Axis1 - *this * (Axis1 | *this)).SafeNormal();
	Axis2 = Axis1 ^ *this;
	unguard;
}

/*-----------------------------------------------------------------------------
	FCoords.
-----------------------------------------------------------------------------*/

// The inverse transform; its origin is the old one taken back through the axes.
FCoords FCoords::Inverse() const
{
	FLOAT RDet = 1.0 / FTriple( XAxis, YAxis, ZAxis );
	return FCoords
	(	-Origin.TransformVectorBy( *this )
	,	RDet * FVector
		(	(YAxis.Y * ZAxis.Z - YAxis.Z * ZAxis.Y)
		,	(ZAxis.Y * XAxis.Z - ZAxis.Z * XAxis.Y)
		,	(XAxis.Y * YAxis.Z - XAxis.Z * YAxis.Y) )
	,	RDet * FVector
		(	(YAxis.Z * ZAxis.X - ZAxis.Z * YAxis.X)
		,	(ZAxis.Z * XAxis.X - XAxis.Z * ZAxis.X)
		,	(XAxis.Z * YAxis.X - XAxis.X * YAxis.Z))
	,	RDet * FVector
		(	(YAxis.X * ZAxis.Y - YAxis.Y * ZAxis.X)
		,	(ZAxis.X * XAxis.Y - ZAxis.Y * XAxis.X)
		,	(XAxis.X * YAxis.Y - XAxis.Y * YAxis.X) )
	);
}

// The rotation an orthogonal coordinate system stands for.
FRotator FCoords::OrthoRotation() const
{
	FRotator R
	(
		(INT)(appAtan2( XAxis.Z, appSqrt(Square(XAxis.X)+Square(XAxis.Y)) ) * 32768.0 / PI),
		(INT)(appAtan2( XAxis.Y, XAxis.X                                  ) * 32768.0 / PI),
		0
	);
	FCoords S = GMath.UnitCoords / R;
	R.Roll = (INT)(appAtan2( ZAxis | S.YAxis, YAxis | S.YAxis ) * 32768.0 / PI);
	return R;
}

/*-----------------------------------------------------------------------------
	FSphere and FBox.
-----------------------------------------------------------------------------*/

// The sphere around a box's centre reaching the farthest point.
FSphere::FSphere( const FVector* Pts, INT Count )
: FPlane(0,0,0,0)
{
	guard(FSphere::FSphere);
	if( Count )
	{
		FBox Box( Pts, Count );
		*this = FSphere( (Box.Min+Box.Max)/2, 0 );
		for( INT i=0; i<Count; i++ )
		{
			FLOAT Dist = FDistSquared(Pts[i],*this);
			if( Dist > W )
				W = Dist;
		}
		W = appSqrt(W) * 1.001;
	}
	unguard;
}

FBox::FBox( const FVector* Points, INT Count )
: Min(0,0,0), Max(0,0,0), IsValid(0)
{
	guard(FBox::FBox);
	for( INT i=0; i<Count; i++ )
		*this += Points[i];
	unguard;
}

/*-----------------------------------------------------------------------------
	FVector::SafeNormal.
-----------------------------------------------------------------------------*/

// The unit vector along this one, or zero for a vector too short to tell.
FVector FVector::SafeNormal() const
{
	FLOAT SquareSum = X*X + Y*Y + Z*Z;
	if( SquareSum < SMALL_NUMBER )
		return FVector( 0.f, 0.f, 0.f );
	FLOAT Size = appSqrt(SquareSum);
	FLOAT Scale = 1.0/Size;
	return FVector( X*Scale, Y*Scale, Z*Scale );
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
