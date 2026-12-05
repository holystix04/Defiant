/*=============================================================================
	C3DQuat.cpp: quaternions.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DQuat.h"

// Core exports appAsin but our Core headers don't declare it.
CORE_API DOUBLE appAsin( DOUBLE Value );

#define C3DABS(a) ((a) < 0.f ? -(a) : (a))
#define C3D_PI		3.1415927f
#define C3D_2PI		6.2831855f
#define C3D_HALFPI	1.5707964f

C3DQUAT C3DQuatIdentity( C3D_IDENTITY );

// Which axis follows each one, for the matrix conversion.
static int NextAxis[3] = { 1, 2, 0 };

// Writes the rotation into M, with no translation.
void C3DQUAT::ToMatrix( C3DTRMATRIX& M ) const
{
	if( w == 1.f && x == 0.f && y == 0.f && z == 0.f )
	{
		M.Identity();
		return;
	}
	float Norm = x*x + y*y + z*z + w*w;
	float S = (Norm == 0.0) ? 1.f : 2.f / Norm;
	float XS = x*S, YS = y*S, ZS = z*S;
	float WX = w*XS, WY = w*YS, WZ = w*ZS;
	float XX = x*XS, XY = x*YS, XZ = x*ZS;
	float YY = y*YS, YZ = y*ZS, ZZ = z*ZS;
	M.M[0][0] = 1.f - (YY + ZZ);
	M.M[0][1] = XY - WZ;
	M.M[0][2] = XZ + WY;
	M.M[1][0] = XY + WZ;
	M.M[1][1] = 1.f - (XX + ZZ);
	M.M[1][2] = YZ - WX;
	M.M[2][0] = XZ - WY;
	M.M[2][1] = YZ + WX;
	M.M[2][2] = 1.f - (XX + YY);
	M.Pos[0] = 0.f;
	M.Pos[1] = 0.f;
	M.Pos[2] = 0.f;
	M.Flags = (M.Flags & ~2) | 5;
}

// The angle is brought within a turn first, but the rotation is built
// from the angle as given.
C3DQUAT& C3DQUAT::operator=( const C3DAXISANGLE& A )
{
	float Angle = A.Angle;
	float Turn = C3DABS(Angle);
	while( Turn > C3D_2PI )
		Turn -= C3D_2PI;
	volatile float Left; // Set but never read; the original keeps the store.
	if( C3DABS(Turn) > C3D_2PI )
		Left = Turn - C3D_2PI;
	*this = C3DQuatFromAxisAngle( Angle, A.Axis );
	return *this;
}

// Flips the sign if needed so this is on the same side as Q.
C3DQUAT& C3DQUAT::MakeClosest( const C3DQUAT& Q )
{
	if( Q.w*w + Q.z*z + Q.y*y + Q.x*x < 0.0 )
	{
		x = -x;
		y = -y;
		z = -z;
		w = -w;
	}
	return *this;
}

int C3DQUAT::IsIdentity() const
{
	if( C3DABS(x) < 1e-5 && C3DABS(y) < 1e-5 && C3DABS(z) < 1e-5 )
		return 1;
	return 0;
}

// Whether the two rotations are the same, whatever their lengths.
int C3DQUAT::Equals( const C3DQUAT& Q ) const
{
	C3DQUAT A = *this;
	C3DQUAT B = Q;
	A.Normalize();
	B.Normalize();
	return A.Div(B).IsIdentity();
}

C3DQUAT& C3DQUAT::operator*=( const C3DQUAT& Q )
{
	*this = *this * Q;
	return *this;
}

C3DQUAT& C3DQUAT::operator/=( const C3DQUAT& Q )
{
	*this = *this / Q;
	return *this;
}

C3DQUAT& C3DQUAT::operator*=( float S )
{
	x *= S;
	y *= S;
	z *= S;
	w *= S;
	return *this;
}

C3DQUAT& C3DQUAT::Concat( const C3DQUAT& Q )
{
	*this = *this * Q;
	return *this;
}

C3DQUAT& C3DQUAT::operator/=( float S )
{
	x /= S;
	y /= S;
	z /= S;
	w /= S;
	return *this;
}

// Scales to unit length; a zero quaternion becomes no rotation.
void C3DQUAT::Normalize()
{
	double Len = appSqrt( x*x + y*y + z*z + w*w );
	if( Len == 0.0 )
	{
		w = 1.f;
		x = 0.f;
		z = 0.f;
		y = 0.f;
		return;
	}
	double Inv = 1.0 / Len;
	x *= Inv;
	y *= Inv;
	z *= Inv;
	w *= Inv;
}

// This rotation followed by... the Hamilton product this * Q.
C3DQUAT C3DQUAT::operator*( const C3DQUAT& Q ) const
{
	C3DQUAT R;
	R.w = w*Q.w - Q.x*x - y*Q.y - z*Q.z;
	R.x = w*Q.x + x*Q.w + y*Q.z - z*Q.y;
	R.y = Q.y*w + y*Q.w + z*Q.x - Q.z*x;
	R.z = Q.z*w + z*Q.w + Q.y*x - y*Q.x;
	return R;
}

// The rotation that takes Q to this one.
C3DQUAT C3DQUAT::operator/( const C3DQUAT& Q ) const
{
	return C3DInverse(Q) * *this;
}

// The rotation part of M.
C3DQUAT& C3DQUAT::operator=( const C3DTRMATRIX& M )
{
	if( M.Flags & 2 )
	{
		*this = C3DQuatIdentity;
	}
	else
	{
		float Trace = M.M[1][1] + M.M[2][2] + M.M[0][0];
		if( Trace > 0.0 )
		{
			float S = appSqrt( Trace + 1.f );
			w = S * 0.5f;
			S = 0.5f / S;
			x = (M.M[2][1] - M.M[1][2]) * S;
			y = (M.M[0][2] - M.M[2][0]) * S;
			z = (M.M[1][0] - M.M[0][1]) * S;
		}
		else
		{
			int i = 0;
			if( M.M[1][1] > M.M[0][0] )
				i = 1;
			if( M.M[2][2] > M.M[i][i] )
				i = 2;
			int j = NextAxis[i];
			int k = NextAxis[j];
			float S = appSqrt( M.M[i][i] - (M.M[k][k] + M.M[j][j]) + 1.f );
			float* Q = &x;
			Q[i] = S * 0.5f;
			if( S != 0.f )
				S = 0.5f / S;
			w    = (M.M[k][j] - M.M[j][k]) * S;
			Q[j] = (M.M[i][j] + M.M[j][i]) * S;
			Q[k] = (M.M[i][k] + M.M[k][i]) * S;
		}
	}
	return *this;
}

C3DQUAT C3DQUAT::Mul( const C3DQUAT& Q ) const
{
	return *this * Q;
}

C3DQUAT C3DQUAT::Div( const C3DQUAT& Q ) const
{
	return *this / Q;
}

C3DQUAT& C3DQUAT::operator=( const C3DCOMPQUAT& C )
{
	x = C.X * (1.f/1023.f) - 1.f;
	y = C.Y * (1.f/1023.f) - 1.f;
	z = C.Z * (1.f/511.f) - 1.f;
	w = C.W * (1.f/32767.f) - 1.f;
	return *this;
}

C3DCOMPQUAT& C3DCOMPQUAT::operator=( const C3DQUAT& Q )
{
	int V;
	V = appRound((Q.x + 1.f) * 1023.f);
	V = (V < 0) ? 0 : V;
	if( V > 2046 ) V = 2046;
	X = V;
	V = appRound((Q.y + 1.f) * 1023.f);
	V = (V < 0) ? 0 : V;
	if( V > 2046 ) V = 2046;
	Y = V;
	V = appRound((Q.z + 1.f) * 511.f);
	V = (V < 0) ? 0 : V;
	if( V > 1022 ) V = 1022;
	Z = V;
	V = appRound((Q.w + 1.f) * 32767.f);
	V = (V < 0) ? 0 : V;
	if( V > 65534 ) V = 65534;
	W = V;
	return *this;
}

C3DQUAT operator*( const C3DQUAT& Q, float S )
{
	return C3DQUAT( S*Q.x, S*Q.y, S*Q.z, S*Q.w );
}

C3DQUAT operator*( float S, const C3DQUAT& Q )
{
	return C3DQUAT( S*Q.x, S*Q.y, S*Q.z, S*Q.w );
}

C3DQUAT operator/( const C3DQUAT& Q, float S )
{
	return C3DQUAT( Q.x/S, Q.y/S, Q.z/S, Q.w/S );
}

C3DQUAT C3DInverse( const C3DQUAT& Q )
{
	float Norm = Q.x*Q.x + Q.y*Q.y + Q.z*Q.z + Q.w*Q.w;
	if( Norm == 0.f )
		Norm = 1.f;
	float Inv = 1.f / Norm;
	return C3DQUAT( -Q.x*Inv, -Q.y*Inv, -Q.z*Inv, Q.w*Inv );
}

C3DQUAT C3DConjugate( const C3DQUAT& Q )
{
	C3DQUAT R;
	R.x = -Q.x;
	R.y = -Q.y;
	R.z = -Q.z;
	R.w = Q.w;
	return R;
}

C3DQUAT C3DLog( const C3DQUAT& Q )
{
	float S = appSqrt( Q.x*Q.x + Q.y*Q.y + Q.z*Q.z );
	float Angle = appAtan2( S, Q.w );
	if( S > 0.f )
		S = Angle / S;
	C3DQUAT R;
	R.x = S*Q.x;
	R.y = S*Q.y;
	R.z = S*Q.z;
	R.w = 0.f;
	return R;
}

C3DQUAT C3DExp( const C3DQUAT& Q )
{
	float Angle = appSqrt( Q.x*Q.x + Q.y*Q.y + Q.z*Q.z );
	float S = 1.f;
	if( Angle > 0.0001f )
		S = appSin(Angle) / Angle;
	C3DQUAT R;
	R.x = S*Q.x;
	R.y = S*Q.y;
	R.z = S*Q.z;
	R.w = appCos(Angle);
	return R;
}

// M = M * the rotation of Q.
void C3DPostRotate( C3DTRMATRIX& M, const C3DQUAT& Q )
{
	C3DTRMATRIX R;
	Q.ToMatrix( R );
	R.Flags &= ~2;
	M = M * R;
}

// M = the rotation of Q * M.
void C3DPreRotate( const C3DQUAT& Q, C3DTRMATRIX& M )
{
	C3DTRMATRIX R;
	Q.ToMatrix( R );
	R.Flags &= ~2;
	M = R * M;
}

// Q with its vector part rotated by M.
C3DQUAT C3DRotate( const C3DTRMATRIX& M, const C3DQUAT& Q )
{
	C3DVECT3 V = C3DVECT3( Q.x, Q.y, Q.z );
	V = C3DRotate( V, M );
	return C3DQUAT( V.x, V.y, V.z, Q.w );
}

// Spherical interpolation from A (Alpha 0) to B (Alpha 1).
C3DQUAT C3DSlerp( const C3DQUAT& A, const C3DQUAT& B, float Alpha )
{
	C3DQUAT R;
	float ScaleA, ScaleB;
	float Cos = B.z*A.z + B.y*A.y + B.w*A.w + A.x*B.x;
	int i;
	if( Cos + 1.f > 1e-6f )
	{
		if( 1.f - Cos > 1e-6f )
		{
			double C = Cos;
			if( C < -1.0 )
				C = -1.0;
			else if( C > 1.0 )
				C = 1.0;
			float Omega = appAcos( C );
			float SinOmega = appSin( Omega );
			ScaleA = appSin( (1.f - Alpha) * Omega ) / SinOmega;
			ScaleB = appSin( Alpha * Omega ) / SinOmega;
		}
		else
		{
			ScaleA = 1.f - Alpha;
			ScaleB = Alpha;
		}
		for( i=0; i<4; i++ )
			R[i] = ScaleA*A[i] + ScaleB*B[i];
	}
	else
	{
		R.x = -A.y;
		R.y = A.x;
		R.z = -A.w;
		R.w = A.z;
		ScaleA = appSin( (1.f - Alpha) * C3D_HALFPI );
		ScaleB = appSin( Alpha * C3D_HALFPI );
		for( i=0; i<3; i++ )
			R[i] = ScaleA*A[i] + ScaleB*R[i];
	}
	return R;
}

// The logarithm of the rotation from A to B.
C3DQUAT C3DLogRatio( const C3DQUAT& A, const C3DQUAT& B )
{
	C3DQUAT D;
	D = B / A;
	return C3DLog( D );
}

// The inner control point for squad interpolation through Q.
C3DQUAT C3DSquadTangent( const C3DQUAT& Prev, const C3DQUAT& Q, const C3DQUAT& Next )
{
	C3DQUAT L1, L2, T;
	L1 = C3DLogRatio( Q, Prev );
	L2 = C3DLogRatio( Q, Next );
	T = -0.25f * C3DQUAT( L1.x+L2.x, L1.y+L2.y, L1.z+L2.z, L1.w+L2.w );
	return Q * C3DExp( T );
}

// Spherical quadrangle interpolation from Q0 to Q1 with control points A
// and B.
C3DQUAT C3DSquad( const C3DQUAT& Q0, const C3DQUAT& A, const C3DQUAT& B, const C3DQUAT& Q1, float Alpha )
{
	return C3DSlerp( C3DSlerp(Q0, Q1, Alpha), C3DSlerp(A, B, Alpha), 2.f*(1.f-Alpha)*Alpha );
}

C3DQUAT C3DQuatFromEuler( float X, float Y, float Z )
{
	C3DTRMATRIX M;
	M.Identity();
	M.RotateX( X );
	M.RotateY( Y );
	M.RotateZ( Z );
	C3DQUAT Q;
	return Q = M;
}

// Q times the pure quaternion (V, 0).
C3DQUAT C3DQuatMulVector( const C3DQUAT& Q, const C3DVECT3& V )
{
	return Q * C3DQUAT( V.x, V.y, V.z, 0.f );
}

// Squad interpolation that also copes with a total rotation of Angle
// beyond half a turn about Axis.
C3DQUAT C3DSquadAxis( float Angle, const C3DVECT3& Axis, const C3DQUAT& Q0, const C3DQUAT& A, const C3DQUAT& B, const C3DQUAT& Q1, float Alpha )
{
	C3DQUAT R, Mid, Neg;
	float Half = Angle * 0.5f;
	float Turns = 0.f;
	if( Half < 3.1414928f )
	{
		R = C3DSquad( Q0, A, B, Q1, Alpha );
		return R;
	}
	while( Half > 3.1414928f )
	{
		Half -= C3D_PI;
		Turns += 1.f;
	}
	if( Half < 0.f )
		Half = 0.f;
	Angle = Angle * Alpha * 0.31830987f;
	if( Angle < 1.f )
	{
		Mid = C3DQuatMulVector( Q0, Axis );
		R = C3DSquad( Q0, A, Mid, Mid, Angle );
	}
	else
	{
		Alpha = Angle + 1.f - 2.f*(Half*0.31830987f + Turns);
		if( Alpha <= 0.f )
		{
			while( Angle >= 2.f )
				Angle -= 2.f;
			Mid = C3DQuatMulVector( Q0, Axis );
			R = C3DSlerp( Q0, Mid, Angle );
		}
		else
		{
			Neg = -C3DQuatMulVector( Q1, Axis );
			R = C3DSquad( Neg, Neg, B, Q1, Alpha );
		}
	}
	return R;
}

C3DQUAT C3DQuatFromAxisAngle( float Angle, const C3DVECT3& Axis )
{
	double Half = Angle * 0.5f;
	float S = appSin( Half );
	float C = appCos( Half );
	return C3DQUAT( S*Axis.x, S*Axis.y, S*Axis.z, C );
}

void C3DQuatToAxisAngle( const C3DQUAT& Q, float& Angle, C3DVECT3& Axis )
{
	C3DQUAT N = Q;
	N.Normalize();
	double C = N.w;
	if( C < -1.0 )
		C = -1.0;
	else if( C > 1.0 )
		C = 1.0;
	float Half = appAcos( C );
	Angle = Half * 2.f;
	float S = appSin( Half );
	if( C3DABS(S) > 1e-6f )
	{
		for( int i=0; i<3; i++ )
			Axis[i] = N[i] / S;
	}
	else
	{
		Axis.x = 0.f;
		Axis.y = 0.f;
		Axis.z = 0.f;
	}
}

// The angle of the rotation from A to B, with its axis.
float C3DAngleBetween( const C3DQUAT& A, const C3DQUAT& B, C3DVECT3& Axis )
{
	float Angle;
	C3DQuatToAxisAngle( B / A, Angle, Axis );
	return Angle;
}

// Splits M into translation, rotation and per-axis scale.
void C3DDecompose( const C3DTRMATRIX& M, C3DVECT3& Pos, C3DQUAT& Rot, C3DVECT3& Scale )
{
	if( M.Flags & 4 )
	{
		Scale.x = Scale.y = Scale.z = 1.f;
		Rot = (C3DQUAT() = M);
	}
	else
	{
		C3DTRMATRIX R;
		for( int i=0; i<3; i++ )
		{
			C3DVECT3 Row = *(C3DVECT3*)M.M[i];
			float Len = C3DLength( Row );
			Scale[i] = Len;
			C3DVECT3 Dir;
			if( C3DABS(Len) > 1e-8 )
			{
				Dir = Row / Len;
			}
			else
			{
				C3DVECT3& Unit = Dir;
				Unit.x = Unit.y = Unit.z = 0.f;
				Unit[i] = 1.f;
			}
			R.SetRow( i, Dir );
		}
		Rot = (C3DQUAT() = R);
	}
	Pos = M.GetTranslation();
}

// Angles about X, Y and Z, in radians.
void C3DQuatToEuler( const C3DQUAT& Q, C3DVECT3& Euler )
{
	C3DTRMATRIX M;
	Q.ToMatrix( M );
	float S = M.M[0][2];
	if( S < -1.f )
		S = -1.f;
	else if( S > 1.f )
		S = 1.f;
	float C = appSqrt( 1.f - S*S );
	if( M.M[0][0] < 0.0 && M.M[2][2] < 0.0 )
		C = -C;
	if( C3DABS(C) > 0.001 )
	{
		Euler.x = appAtan2( M.M[1][2]/C, M.M[2][2]/C );
		Euler.y = -appAtan2( S, C );
		Euler.z = appAtan2( M.M[0][1]/C, M.M[0][0]/C );
	}
	else
	{
		Euler.x = appAtan2( -M.M[2][1], M.M[1][1] );
		double D = S;
		if( D < -1.0 )
			D = -1.0;
		else if( D > 1.0 )
			D = 1.0;
		Euler.y = -appAsin( D );
		Euler.z = 0.f;
	}
}

void C3DEulerToQuat( const C3DVECT3& Euler, C3DQUAT& Q )
{
	C3DTRMATRIX M( 0 );
	M.Identity();
	M.RotateX( Euler.x );
	M.RotateY( Euler.y );
	M.RotateZ( Euler.z );
	C3DQUAT T;
	Q = T = M;
}

C3DAXISANGLE& C3DAXISANGLE::operator=( const C3DQUAT& Q )
{
	C3DQuatToAxisAngle( Q, Angle, Axis );
	return *this;
}

// Whole turns in the angle.
int C3DAXISANGLE::Turns() const
{
	return (int)(Angle * 0.15915494f);
}

void C3DAXISANGLE::AddTurns( int N )
{
	Angle += N * C3D_2PI;
}
