/*=============================================================================
	C3DTrMatrix.cpp: 4x3 transformation matrices.
=============================================================================*/

#include "C3DPrivate.h"
#include <typeinfo>
#include "C3DTrMatrix.h"
#include "C3DCompQuat.h"

// Core exports it, but its headers don't declare it.
CORE_API DOUBLE appAsin( DOUBLE Value );

#define C3DABS(a)		((a) < 0.f ? -(a) : (a))
#define C3DDEG2RAD		0.017453292f

C3DTRMATRIX C3DIdentityMatrix( C3D_IDENTITY );

// The identity's rows, copied by SetIdentity.
static float IdentityRows[4][3] =
{
	{ 1.f, 0.f, 0.f },
	{ 0.f, 1.f, 0.f },
	{ 0.f, 0.f, 1.f },
	{ 0.f, 0.f, 0.f },
};

void C3DTRMATRIX::ClearTranslation()
{
	M[3][0] = M[3][1] = M[3][2] = 0.f;
	Flags |= TRM_NOTRANSLATION;
}

C3DTRMATRIX& C3DTRMATRIX::operator*=( const C3DTRMATRIX& B )
{
	if( B.IsIdentity() )
		return *this;
	if( IsIdentity() )
		*this = B;
	else
		*this = *this * B;
	return *this;
}

C3DTRMATRIX& C3DTRMATRIX::operator+=( const C3DTRMATRIX& B )
{
	*this = *this + B;
	Flags &= ~TRM_IDENTITY;
	return *this;
}

C3DTRMATRIX& C3DTRMATRIX::operator-=( const C3DTRMATRIX& B )
{
	*this = *this - B;
	Flags &= ~TRM_IDENTITY;
	return *this;
}

void C3DTRMATRIX::SetRow( int i, C3DVECT3 V )
{
	M[i][0] = V.x;
	M[i][1] = V.y;
	M[i][2] = V.z;
	if( i == 3 )
		Flags &= ~TRM_NOTRANSLATION;
	else
		Flags &= ~(TRM_NOROTATION | TRM_NOSCALE);
}

int C3DTRMATRIX::operator==( const C3DTRMATRIX& B ) const
{
	if( Flags != B.Flags )
		return 0;
	for( int i=0; i<4; i++ )
		for( int j=0; j<3; j++ )
			if( M[i][j] != B.M[i][j] )
				return 0;
	return 1;
}

C3DTRMATRIX C3DTRMATRIX::operator*( const C3DTRMATRIX& B ) const
{
	C3DTRMATRIX R;
	if( B.IsIdentity() )
		return *this;
	if( IsIdentity() )
		return B;
	if( (B.Flags & (TRM_NOROTATION|TRM_NOSCALE)) == (TRM_NOROTATION|TRM_NOSCALE) )
	{
		// This followed by a pure translation.
		appMemcpy( R.M, M, sizeof(float)*9 );
		R.M[3][0] = B.M[3][0] + M[3][0];
		R.M[3][1] = B.M[3][1] + M[3][1];
		R.M[3][2] = B.M[3][2] + M[3][2];
		R.Flags = (R.Flags & ~TRM_IDENTITY) | Flags;
		if( !(B.Flags & TRM_NOTRANSLATION) )
			R.Flags &= ~TRM_NOTRANSLATION;
	}
	else if( (Flags & (TRM_NOROTATION|TRM_NOSCALE)) == (TRM_NOROTATION|TRM_NOSCALE) )
	{
		// A pure translation followed by B.
		appMemcpy( R.M, B.M, sizeof(float)*9 );
		if( Flags & TRM_NOTRANSLATION )
		{
			R.M[3][0] = B.M[3][0];
			R.M[3][1] = B.M[3][1];
			R.M[3][2] = B.M[3][2];
		}
		else
		{
			R.M[3][0] = M[3][0]*B.M[0][0] + M[3][1]*B.M[1][0] + M[3][2]*B.M[2][0] + B.M[3][0];
			R.M[3][1] = M[3][0]*B.M[0][1] + M[3][1]*B.M[1][1] + M[3][2]*B.M[2][1] + B.M[3][1];
			R.M[3][2] = M[3][0]*B.M[0][2] + M[3][1]*B.M[1][2] + M[3][2]*B.M[2][2] + B.M[3][2];
		}
		R.Flags = (R.Flags & ~TRM_IDENTITY) | B.Flags;
		if( !(Flags & TRM_NOTRANSLATION) )
			R.Flags &= ~TRM_NOTRANSLATION;
	}
	else
	{
		R.M[0][0] = M[0][0]*B.M[0][0] + M[0][1]*B.M[1][0] + M[0][2]*B.M[2][0];
		R.M[1][0] = M[1][0]*B.M[0][0] + M[1][1]*B.M[1][0] + M[1][2]*B.M[2][0];
		R.M[2][0] = M[2][0]*B.M[0][0] + M[2][1]*B.M[1][0] + M[2][2]*B.M[2][0];
		R.M[3][0] = M[3][0]*B.M[0][0] + M[3][1]*B.M[1][0] + M[3][2]*B.M[2][0] + B.M[3][0];
		R.M[0][1] = M[0][0]*B.M[0][1] + M[0][1]*B.M[1][1] + M[0][2]*B.M[2][1];
		R.M[1][1] = M[1][0]*B.M[0][1] + M[1][1]*B.M[1][1] + M[1][2]*B.M[2][1];
		R.M[2][1] = M[2][0]*B.M[0][1] + M[2][1]*B.M[1][1] + M[2][2]*B.M[2][1];
		R.M[3][1] = M[3][0]*B.M[0][1] + M[3][1]*B.M[1][1] + M[3][2]*B.M[2][1] + B.M[3][1];
		R.M[0][2] = M[0][0]*B.M[0][2] + M[0][1]*B.M[1][2] + M[0][2]*B.M[2][2];
		R.M[1][2] = M[1][0]*B.M[0][2] + M[1][1]*B.M[1][2] + M[1][2]*B.M[2][2];
		R.M[2][2] = M[2][0]*B.M[0][2] + M[2][1]*B.M[1][2] + M[2][2]*B.M[2][2];
		R.M[3][2] = M[3][0]*B.M[0][2] + M[3][1]*B.M[1][2] + M[3][2]*B.M[2][2] + B.M[3][2];
		R.Flags = 0;
		if( (Flags & TRM_NOSCALE) && (B.Flags & TRM_NOSCALE) )
			R.Flags = TRM_NOSCALE;
	}
	return R;
}

// The sum, element by element. The flags are left as the identity's.
C3DTRMATRIX C3DTRMATRIX::operator+( const C3DTRMATRIX& B ) const
{
	C3DTRMATRIX R;
	for( int i=0; i<4; i++ )
		for( int j=0; j<3; j++ )
			R.M[i][j] = M[i][j] + B.M[i][j];
	return R;
}

C3DTRMATRIX C3DTRMATRIX::operator-( const C3DTRMATRIX& B ) const
{
	C3DTRMATRIX R;
	for( int i=0; i<4; i++ )
		for( int j=0; j<3; j++ )
			R.M[i][j] = M[i][j] - B.M[i][j];
	return R;
}

void C3DTRMATRIX::Identity()
{
	appMemcpy( this, IdentityRows, sizeof(IdentityRows) );
	Flags |= TRM_IDENTITY;
}

void C3DTRMATRIX::ClearRotation()
{
	if( Flags & TRM_NOROTATION )
		return;
	for( int i=0; i<3; i++ )
		for( int j=0; j<3; j++ )
			M[i][j] = j == i ? 1.f : 0.f;
	Flags |= TRM_NOROTATION;
}

// Scales V to unit length, leaving a zero vector alone.
static void NormalizeRow( C3DVECT3& V )
{
	float Len = C3DLength( V );
	if( Len != 0.f )
		V /= Len;
}

void C3DTRMATRIX::RemoveScale()
{
	if( Flags & TRM_NOSCALE )
		return;
	NormalizeRow( Row(0) );
	NormalizeRow( Row(1) );
	NormalizeRow( Row(2) );
	Flags |= TRM_NOSCALE;
}

// Makes the first three rows an orthonormal basis: each row is rebuilt from
// the cross product of the other two, averaged with what it was, until the
// rows are perpendicular (at most six rounds).
void C3DTRMATRIX::Orthonormalize()
{
	if( Flags & TRM_NOSCALE )
		return;
	C3DTRMATRIX Old = *this;
	for( int i=0; i<6; i++ )
	{
		Row(0) = C3DNormalize( C3DCross( Old.Row(1), Old.Row(2) ) );
		Row(1) = C3DNormalize( C3DCross( Old.Row(2), Old.Row(0) ) );
		Row(2) = C3DNormalize( C3DCross( Old.Row(0), Old.Row(1) ) );
		float A = C3DABS( C3DDot( Row(0), Row(1) ) );
		float B = C3DABS( C3DDot( Row(1), Row(2) ) );
		float C = C3DABS( C3DDot( Row(2), Row(0) ) );
		if( A + B + C < 0.00001 )
			break;
		C3DVECT3 V0 = (Old.Row(0) + Row(0)) * 0.5f;
		Old.Row(0) = V0;
		C3DVECT3 V1 = (Old.Row(1) + Row(1)) * 0.5f;
		Old.Row(1) = V1;
		C3DVECT3 V2 = (Old.Row(2) + Row(2)) * 0.5f;
		Old.Row(2) = V2;
	}
	Flags |= TRM_NOSCALE;
}

void C3DTRMATRIX::Translate( const C3DVECT3& V )
{
	M[3][0] += V.x;
	M[3][1] += V.y;
	M[3][2] += V.z;
	Flags &= ~TRM_NOTRANSLATION;
}

// Moves the origin by V given in this matrix's own axes.
void C3DTRMATRIX::TranslateLocal( const C3DVECT3& V )
{
	Row(3) = V * *this;
	Flags &= ~TRM_NOTRANSLATION;
}

// Turns every row (the translation too) by Angle about X.
void C3DTRMATRIX::RotateX( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int i=0; i<4; i++ )
		{
			float Y = C*M[i][1] - S*M[i][2];
			M[i][2] = C*M[i][2] + S*M[i][1];
			M[i][1] = Y;
		}
	}
}

// Turns the basis rows by Angle about the matrix's own X axis.
void C3DTRMATRIX::PreRotateX( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int j=0; j<3; j++ )
		{
			float A = C*M[1][j] + S*M[2][j];
			M[2][j] = C*M[2][j] - S*M[1][j];
			M[1][j] = A;
		}
	}
}

void C3DTRMATRIX::RotateY( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int i=0; i<4; i++ )
		{
			float X = C*M[i][0] + S*M[i][2];
			float Z = C*M[i][2] - S*M[i][0];
			M[i][0] = X;
			M[i][2] = Z;
		}
	}
}

void C3DTRMATRIX::PreRotateY( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int j=0; j<3; j++ )
		{
			float B = C*M[2][j] + S*M[0][j];
			M[0][j] = C*M[0][j] - S*M[2][j];
			M[2][j] = B;
		}
	}
}

void C3DTRMATRIX::RotateZ( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int i=0; i<4; i++ )
		{
			float X = C*M[i][0] - S*M[i][1];
			M[i][1] = C*M[i][1] + S*M[i][0];
			M[i][0] = X;
		}
	}
}

void C3DTRMATRIX::PreRotateZ( float Angle )
{
	if( Angle != 0.f )
	{
		Flags &= ~TRM_NOROTATION;
		float S = appSin( Angle );
		float C = appCos( Angle );
		for( int j=0; j<3; j++ )
		{
			float A = C*M[0][j] + S*M[1][j];
			M[1][j] = C*M[1][j] - S*M[0][j];
			M[0][j] = A;
		}
	}
}

// Scales each column by S's component; the translation row too when asked.
void C3DTRMATRIX::Scale( const C3DVECT3& S, int bTranslation )
{
	if( S.x == 1.f && S.y == 1.f && S.z == 1.f )
		return;
	int Rows = (bTranslation != 0) + 3;
	Flags &= ~TRM_NOSCALE;
	for( int j=0; j<3; j++ )
	{
		float F = (&S.x)[j];
		for( int i=0; i<Rows; i++ )
			M[i][j] *= F;
	}
}

// Scales each row by S's component (the translation row by the one past z
// when asked, as the original reads it).
void C3DTRMATRIX::PreScale( const C3DVECT3& S, int bTranslation )
{
	if( S.x == 1.f && S.y == 1.f && S.z == 1.f )
		return;
	int Rows = (bTranslation != 0) + 3;
	Flags &= ~TRM_NOSCALE;
	for( int i=0; i<Rows; i++ )
	{
		float F = (&S.x)[i];
		for( int j=0; j<3; j++ )
			M[i][j] *= F;
	}
}

// Whether the basis is left-handed.
int C3DTRMATRIX::IsMirrored() const
{
	if( Flags & TRM_NOSCALE )
		return 0;
	C3DVECT3 Y = Row(1);
	C3DVECT3 X = Row(0);
	C3DVECT3 N = C3DCross( X, Y );
	C3DVECT3 Z = Row(2);
	if( N.x*Z.x + Z.y*N.y + Z.z*N.z < 0.0 )
		return 1;
	return 0;
}

// Works the flags out again from the elements.
void C3DTRMATRIX::UpdateFlags()
{
	unsigned int F = TRM_IDENTITY;
	for( int i=0; i<3; i++ )
	{
		C3DVECT3 R = Row(i);
		if( (float)appSqrt( R.y*R.y + R.z*R.z + R.x*R.x ) != 1.f )
			F &= ~TRM_NOSCALE;
		if( M[3][i] != 0.f )
			F &= ~TRM_NOTRANSLATION;
		for( int j=0; j<3; j++ )
			if( i != j && M[i][j] != 0.f )
				F &= ~TRM_NOROTATION;
	}
	Flags = (Flags & ~TRM_IDENTITY) | F;
}

C3DTRMATRIX C3DTranslationMatrix( const C3DVECT3& V )
{
	C3DTRMATRIX R;
	R.Identity();
	if( V.x != 0.f || V.y != 0.f || V.z != 0.f )
	{
		R.SetTranslation( V );
		R.Flags &= ~TRM_NOTRANSLATION;
	}
	return R;
}

C3DTRMATRIX C3DRotationX( float Angle )
{
	C3DTRMATRIX R;
	R.Identity();
	if( Angle != 0.f )
	{
		float S = appSin( Angle );
		float C = appCos( Angle );
		R.M[1][1] = C;
		R.M[1][2] = S;
		R.M[2][1] = -S;
		R.M[2][2] = C;
		R.Flags &= ~TRM_NOROTATION;
	}
	return R;
}

C3DTRMATRIX C3DRotationY( float Angle )
{
	C3DTRMATRIX R;
	R.Identity();
	if( Angle != 0.f )
	{
		float S = appSin( Angle );
		float C = appCos( Angle );
		R.M[2][2] = C;
		R.M[2][0] = S;
		R.M[0][2] = -S;
		R.M[0][0] = C;
		R.Flags &= ~TRM_NOROTATION;
	}
	return R;
}

C3DTRMATRIX C3DRotationZ( float Angle )
{
	C3DTRMATRIX R;
	R.Identity();
	if( Angle != 0.f )
	{
		float S = appSin( Angle );
		float C = appCos( Angle );
		R.M[0][0] = C;
		R.M[0][1] = S;
		R.M[1][0] = -S;
		R.M[1][1] = C;
		R.Flags &= ~TRM_NOROTATION;
	}
	return R;
}

// A basis looking along the direction given by Yaw and Pitch (degrees).
// The single sines and cosines go through double locals: each narrowing of a
// local counts as one more step in the compiler's scheduling window.
C3DTRMATRIX C3DYawPitchMatrix( float Yaw, float Pitch )
{
	C3DTRMATRIX R;
	R.Identity();
	if( Yaw == 0.f && Pitch == 0.f )
		return R;
	while( Yaw < 0.0 )
		Yaw += 360.0;
	while( Yaw > 360.f )
		Yaw -= 360.0;
	while( Pitch < -180.0 )
		Pitch += 180.0;
	while( Pitch > 180.f )
		Pitch -= 180.0;
	double Y = Yaw * C3DDEG2RAD;
	double P = Pitch * C3DDEG2RAD;
	C3DVECT3 Dir;
	Dir.x = (float)(appSin( Y ) * appCos( P ));
	double SinP = appSin( P );
	Dir.y = (float)SinP;
	Dir.z = (float)(appCos( Y ) * appCos( P ));
	C3DVECT3 Side;
	double SinSide = appSin( Y + 1.5707963705062866 );
	Side.x = (float)SinSide;
	Side.y = 0.f;
	double CosSide = appCos( Y + 1.5707963705062866 );
	Side.z = (float)CosSide;
	C3DVECT3 Up = C3DCross( Dir, Side );
	R.M[0][0] = Side.x;
	R.M[0][1] = Up.x;
	R.M[0][2] = Dir.x;
	R.M[1][0] = Side.y;
	R.M[1][1] = Up.y;
	R.M[1][2] = Dir.y;
	R.M[2][0] = Side.z;
	R.M[2][1] = Up.z;
	R.M[2][2] = Dir.z;
	R.Flags &= ~TRM_NOROTATION;
	return R;
}

// A view matrix at From looking at To, with Up as near to up as it can be.
// The flags stay the identity's.
C3DTRMATRIX C3DLookAtMatrix( const C3DVECT3& From, const C3DVECT3& To, const C3DVECT3& Up )
{
	C3DTRMATRIX R;
	R.Identity();
	C3DVECT3 Dir = To - From;
	float Len = C3DLength( Dir );
	if( Len < 0.00001f )
		return R;
	Dir /= Len;
	float D = C3DDot( Dir, Up );
	C3DVECT3 Y = Up - Dir * D;
	float YLen;
	if( (YLen = C3DLength( Y )) < 0.00001f )
	{
		Y = C3DVECT3( 0.f, 1.f, 0.f ) - Dir.y * Dir;
		if( (YLen = C3DLength( Y )) < 0.00001f )
		{
			Y = C3DVECT3( 0.f, 0.f, 1.f ) - Dir.z * Dir;
			if( (YLen = C3DLength( Y )) < 0.00001f )
				return R;
		}
	}
	Y /= YLen;
	C3DVECT3 X = C3DCross( Y, Dir );
	R.M[0][0] = X.x;
	R.M[0][1] = Y.x;
	R.M[0][2] = Dir.x;
	R.M[1][0] = X.y;
	R.M[1][1] = Y.y;
	R.M[1][2] = Dir.y;
	R.M[2][0] = X.z;
	R.M[2][1] = Y.z;
	R.M[2][2] = Dir.z;
	R.M[3][0] = -C3DDot( From, X );
	R.M[3][1] = -C3DDot( From, Y );
	R.M[3][2] = -C3DDot( From, Dir );
	return R;
}

C3DTRMATRIX C3DScaleMatrix( const C3DVECT3& S )
{
	C3DTRMATRIX R;
	R.Identity();
	if( S.x == 1.f && S.y == 1.f && S.z == 1.f )
		return R;
	R.M[0][0] = S.x;
	R.M[1][1] = S.y;
	R.M[2][2] = S.z;
	R.Flags &= ~TRM_NOSCALE;
	return R;
}

// A rotation by Angle about the unit vector Axis.
C3DTRMATRIX C3DAxisAngleMatrix( const C3DVECT3& Axis, float Angle )
{
	C3DTRMATRIX R;
	if( Angle == 0.f )
	{
		R.Identity();
		return R;
	}
	float C = appCos( Angle );
	float S = appSin( Angle );
	float T = 1.f - C;
	float XX = Axis.x*Axis.x;
	R.M[0][0] = XX + (1.f - XX)*C;
	float XYT = Axis.x*Axis.y*T;
	float ZS = Axis.z*S;
	R.M[0][1] = XYT + ZS;
	float XZT = Axis.x*Axis.z*T;
	float YS = Axis.y*S;
	R.M[0][2] = XZT - YS;
	R.M[1][0] = XYT - ZS;
	float YY = Axis.y*Axis.y;
	R.M[1][1] = YY + (1.f - YY)*C;
	float YZT = Axis.y*Axis.z*T;
	float XS = Axis.x*S;
	R.M[1][2] = YZT + XS;
	R.M[2][0] = XZT + YS;
	R.M[2][1] = YZT - XS;
	float ZZ = Axis.z*Axis.z;
	R.M[2][2] = ZZ + (1.f - ZZ)*C;
	R.M[3][0] = 0.f;
	R.M[3][1] = 0.f;
	R.M[3][2] = 0.f;
	R.Flags &= ~TRM_NOROTATION;
	return R;
}

// Yaw about Y, then pitch about X, then roll about Z (radians).
C3DTRMATRIX C3DEulerMatrix( float Yaw, float Pitch, float Roll )
{
	C3DTRMATRIX R;
	if( Yaw == 0.f && Pitch == 0.f && Roll == 0.f )
	{
		R.Identity();
		return R;
	}
	float CY = appCos( Yaw );
	float SY = appSin( Yaw );
	float CP = appCos( Pitch );
	float SP = appSin( Pitch );
	float CR = appCos( Roll );
	float SR = appSin( Roll );
	R.M[0][0] = CY*CR + SY*SP*SR;
	R.M[0][1] = CP*SR;
	R.M[0][2] = CY*SP*SR - SY*CR;
	R.M[1][0] = SY*SP*CR - CY*SR;
	R.M[1][1] = CP*CR;
	R.M[1][2] = CY*SP*CR + SY*SR;
	R.M[2][0] = SY*CP;
	R.M[2][1] = -SP;
	R.M[2][2] = CY*CP;
	R.M[3][0] = 0.f;
	R.M[3][1] = 0.f;
	R.M[3][2] = 0.f;
	R.Flags &= ~TRM_NOROTATION;
	return R;
}

C3DTRMATRIX C3DInverse( const C3DTRMATRIX& M )
{
	if( M.IsIdentity() )
		return M;
	C3DTRMATRIX R;
	if( M.Flags & TRM_NOSCALE )
	{
		// Orthonormal: the inverse rotation is the transpose.
		R.M[0][0] = M.M[0][0];
		R.M[0][1] = M.M[1][0];
		R.M[0][2] = M.M[2][0];
		R.M[1][0] = M.M[0][1];
		R.M[1][1] = M.M[1][1];
		R.M[1][2] = M.M[2][1];
		R.M[2][0] = M.M[0][2];
		R.M[2][1] = M.M[1][2];
		R.M[2][2] = M.M[2][2];
	}
	else
	{
		R.M[0][0] = M.M[1][1]*M.M[2][2] - M.M[1][2]*M.M[2][1];
		R.M[1][0] = M.M[1][2]*M.M[2][0] - M.M[1][0]*M.M[2][2];
		R.M[2][0] = M.M[1][0]*M.M[2][1] - M.M[1][1]*M.M[2][0];
		R.M[0][1] = M.M[0][2]*M.M[2][1] - M.M[0][1]*M.M[2][2];
		R.M[1][1] = M.M[0][0]*M.M[2][2] - M.M[0][2]*M.M[2][0];
		R.M[2][1] = M.M[0][1]*M.M[2][0] - M.M[0][0]*M.M[2][1];
		R.M[0][2] = M.M[0][1]*M.M[1][2] - M.M[0][2]*M.M[1][1];
		R.M[1][2] = M.M[0][2]*M.M[1][0] - M.M[0][0]*M.M[1][2];
		R.M[2][2] = M.M[0][0]*M.M[1][1] - M.M[0][1]*M.M[1][0];
		float Det = M.M[0][0]*R.M[0][0] + M.M[1][0]*R.M[0][1] + M.M[2][0]*R.M[0][2];
		float InvDet;
		if( Det == 0.f )
			InvDet = 10000000.f;
		else
			InvDet = 1.f / Det;
		R.M[0][0] *= InvDet;
		R.M[0][1] *= InvDet;
		R.M[0][2] *= InvDet;
		R.M[1][0] *= InvDet;
		R.M[1][1] *= InvDet;
		R.M[1][2] *= InvDet;
		R.M[2][0] *= InvDet;
		R.M[2][1] *= InvDet;
		R.M[2][2] *= InvDet;
	}
	// The second reference and the brackets make VC6 add these terms in the
	// original's order.
	const C3DTRMATRIX& MRef = M;
	float X = -((MRef.M[3][0]*R.M[0][0] + MRef.M[3][2]*R.M[2][0]) + MRef.M[3][1]*R.M[1][0]);
	float Y = -((MRef.M[3][0]*R.M[0][1] + MRef.M[3][2]*R.M[2][1]) + MRef.M[3][1]*R.M[1][1]);
	float Z = -((MRef.M[3][0]*R.M[0][2] + MRef.M[3][2]*R.M[2][2]) + MRef.M[3][1]*R.M[1][2]);
	R.M[3][0] = X;
	R.M[3][1] = Y;
	R.M[3][2] = Z;
	R.Flags = M.Flags;
	return R;
}

C3DVECT3 operator*( const C3DTRMATRIX& M, const C3DVECT3& V )
{
	if( M.IsIdentity() )
		return V;
	return C3DVECT3
	(
		V.x*M.M[0][0] + V.y*M.M[1][0] + V.z*M.M[2][0] + M.M[3][0],
		V.x*M.M[0][1] + V.y*M.M[1][1] + V.z*M.M[2][1] + M.M[3][1],
		V.x*M.M[0][2] + V.y*M.M[1][2] + V.z*M.M[2][2] + M.M[3][2]
	);
}

C3DVECT3 operator*( const C3DVECT3& V, const C3DTRMATRIX& M )
{
	if( M.IsIdentity() )
		return V;
	if( (M.Flags & (TRM_NOROTATION|TRM_NOSCALE)) == (TRM_NOROTATION|TRM_NOSCALE) )
		return C3DVECT3( M.M[3][0] + V.x, M.M[3][1] + V.y, M.M[3][2] + V.z );
	return C3DVECT3
	(
		V.x*M.M[0][0] + V.y*M.M[1][0] + V.z*M.M[2][0] + M.M[3][0],
		V.x*M.M[0][1] + V.y*M.M[1][1] + V.z*M.M[2][1] + M.M[3][1],
		V.x*M.M[0][2] + V.y*M.M[1][2] + V.z*M.M[2][2] + M.M[3][2]
	);
}

// V turned (and scaled) by M, without the translation.
C3DVECT3 C3DRotate( const C3DVECT3& V, const C3DTRMATRIX& M )
{
	if( (M.Flags & (TRM_NOROTATION|TRM_NOSCALE)) == (TRM_NOROTATION|TRM_NOSCALE) )
		return V;
	return C3DVECT3
	(
		V.x*M.M[0][0] + V.y*M.M[1][0] + V.z*M.M[2][0],
		V.x*M.M[0][1] + V.y*M.M[1][1] + V.z*M.M[2][1],
		V.x*M.M[0][2] + V.y*M.M[1][2] + V.z*M.M[2][2]
	);
}

// B as seen from A's frame.
C3DTRMATRIX C3DRelative( const C3DTRMATRIX& A, const C3DTRMATRIX& B )
{
	if( A.IsIdentity() )
		return B;
	return B * C3DInverse( A );
}

C3DTRMATRIX C3DConjugate( const C3DTRMATRIX& A, const C3DTRMATRIX& B )
{
	if( A.IsIdentity() )
		return B;
	if( B.IsIdentity() )
		return C3DIdentityMatrix;
	return A * B * C3DInverse( A );
}

// Splits M into a rotation and translation (Out) and its scale factors.
void C3DDecompose( C3DTRMATRIX& Out, const C3DTRMATRIX& M, float* ScaleX, float* ScaleY, float* ScaleZ )
{
	C3DAFFINEPARTS Parts;
	C3DDecompAffine( M, &Parts );
	Parts.Q.ToMatrix( Out );
	Out.SetRow( 3, Parts.T );
	*ScaleX = Parts.K.x;
	*ScaleY = Parts.K.y;
	*ScaleZ = Parts.K.z;
}

// The upper 4x3 of a 4x4 matrix (rows of four floats); no flags.
C3DTRMATRIX C3DMatrixFrom4x4( const float Src[4][4] )
{
	C3DTRMATRIX R;
	for( int i=0; i<4; i++ )
		R.Row(i) = *(const C3DVECT3*)Src[i];
	R.Flags &= ~TRM_IDENTITY;
	return R;
}

FArchive& operator<<( FArchive& Ar, C3DTRMATRIX& M )
{
	Ar.TagStart( C3DSTRING(typeid(C3DTRMATRIX).name()) );
	for( int i=0; i<4; i++ )
		for( int j=0; j<3; j++ )
			Ar << M.M[i][j];
	Ar << (DWORD&)M.Flags;
	Ar.TagEnd();
	return Ar;
}

C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRMATRIX& M )
{
	Mem.AddType( C3DSTRING(typeid(C3DTRMATRIX).name()), sizeof(C3DTRMATRIX) );
	Mem.Total += sizeof(M.M);
	Mem.AddType( C3DSTRING(typeid(M.Flags).name()), sizeof(M.Flags) );
	Mem.Total += sizeof(M.Flags);
	return Mem;
}

#define C3DCLAMPCOS(c) if( c < -1.0 ) c = -1.0; else if( c > 1.0 ) c = 1.0;

// The angles C3DEulerMatrix would take to build M's rotation.
void C3DGetAngles( const C3DTRMATRIX& M, float* Yaw, float* Pitch, float* Roll )
{
	double S = -M.M[2][1];
	C3DCLAMPCOS(S);
	*Pitch = appAsin( S );
	double L = appSqrt( M.M[2][0]*M.M[2][0] + M.M[2][2]*M.M[2][2] );
	if( L < 0.0001 )
		*Yaw = 0.f;
	else
	{
		double C = M.M[2][0] / L;
		C3DCLAMPCOS(C);
		float A = appAsin( C );
		if( M.M[2][2] < 0.0 )
		{
			if( M.M[2][0] < 0.0 )
				*Yaw = -3.1415927f - A;
			else
				*Yaw = 3.1415927f - A;
		}
		else
			*Yaw = A;
	}
	float SY = -appSin( *Yaw );
	float CY = appCos( *Yaw );
	C3DVECT3 X( CY, 0.f, SY );
	float D = C3DDot( X, M.Row(0) );
	if( D < 0.9999 )
	{
		C3DVECT3 N = C3DCross( X, M.Row(0) );
		float Side = N.x*M.M[2][0] + (N.y*M.M[2][1] + N.z*M.M[2][2]);
		double C = D;
		C3DCLAMPCOS(C);
		*Roll = appAcos( C );
		if( Side < 0.0 )
			*Roll *= -1.0;
	}
	else
		*Roll = 0.f;
}

// Minus the arc sine of F, clamped to its range first (rounding can take F
// a little past it).
inline float C3DNegAsin( float F )
{
	checkSlow(F>-1.01f);
	checkSlow(F<1.01f);
	double S = F;
	C3DCLAMPCOS(S);
	float R = appAsin( S );
	R *= -1.0;
	checkSlow(R>=-PI/2 && R<=PI/2);
	return R;
}

// C3DLength, with the squares added in the order the original adds them in
// the two-axis cases below (VC6 picks it without the brackets).
inline float C3DLengthYZX( const C3DVECT3& V )
{
	return appSqrt( (V.y*V.y + V.z*V.z) + V.x*V.x );
}

// Turns M so that the basis axes picked by the flags line up with the world
// axes again, undoing any tilt of the remaining axis. With one flag set the
// turn's inverse is applied in M's own frame; with two, the turn itself is.
#define C3DALIGN(Len,Index,AX,AY,AZ,Result) \
	{ \
		C3DVECT3& V = M.Row(Index); \
		float Along = V[Index]; \
		if( Along < -0.99 ) \
			return; \
		C3DVECT3 Axis = C3DCross( V, C3DVECT3(AX,AY,AZ) ); \
		float Angle = C3DNegAsin( Len( Axis ) ); \
		Axis = -1.f * C3DNormalize( Axis ); \
		C3DTRMATRIX Turn = C3DAxisAngleMatrix( Axis, Angle ); \
		M = Result; \
	}
#define C3DALIGNONE(Len,Index,AX,AY,AZ)	C3DALIGN(Len,Index,AX,AY,AZ,M * C3DInverse( Turn ) * C3DInverse( M ))
#define C3DALIGNTWO(Len,Index,AX,AY,AZ)	C3DALIGN(Len,Index,AX,AY,AZ,M * Turn)

void C3DAlignAxes( C3DTRMATRIX& M, int AlignX, int AlignY, int AlignZ )
{
	if( AlignX && !AlignY && !AlignZ )
		C3DALIGNONE(C3DLength,1,0.f,1.f,0.f)
	else if( !AlignX && AlignY && !AlignZ )
		C3DALIGNONE(C3DLength,0,1.f,0.f,0.f)
	else if( !AlignX && !AlignY && AlignZ )
		C3DALIGNONE(C3DLength,2,0.f,0.f,1.f)
	else if( AlignX && AlignY && !AlignZ )
		C3DALIGNTWO(C3DLength,2,0.f,0.f,1.f)
	else if( !AlignX && AlignY && AlignZ )
		C3DALIGNTWO(C3DLengthYZX,1,0.f,1.f,0.f)
	else if( AlignX && !AlignY && AlignZ )
		C3DALIGNTWO(C3DLengthYZX,0,1.f,0.f,0.f)
	else if( AlignX && AlignY && AlignZ )
		M.Identity();
}

// The shortest rotation taking direction From to direction To.
C3DTRMATRIX C3DRotationBetween( const C3DVECT3& From, const C3DVECT3& To )
{
	float D = C3DDot( From, To );
	C3DVECT3 Axis = C3DCross( From, To );
	Axis = C3DNormalize( Axis );
	double C = D;
	C3DCLAMPCOS(C);
	float Angle = appAcos( C );
	C3DTRMATRIX R = C3DAxisAngleMatrix( Axis, Angle );
	return R;
}

// The basis transposed, the translation kept; no flags.
C3DTRMATRIX C3DTranspose( const C3DTRMATRIX& M )
{
	C3DTRMATRIX R;
	R.M[0][0] = M.M[0][0];
	R.M[0][1] = M.M[1][0];
	R.M[0][2] = M.M[2][0];
	R.M[1][0] = M.M[0][1];
	R.M[1][1] = M.M[1][1];
	R.M[1][2] = M.M[2][1];
	R.M[2][0] = M.M[0][2];
	R.M[2][1] = M.M[1][2];
	R.M[2][2] = M.M[2][2];
	R.M[3][0] = M.M[3][0];
	R.M[3][1] = M.M[3][1];
	R.M[3][2] = M.M[3][2];
	R.Flags = 0;
	return R;
}
