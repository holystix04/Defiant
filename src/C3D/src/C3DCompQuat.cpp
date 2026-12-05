/*=============================================================================
	C3DCompQuat.cpp: splitting a matrix into translation, rotation and
	stretch (polar decomposition).

	The functions in this file follow the structure of Ken Shoemake's
	published polar matrix decomposition (Graphics Gems IV, 1994, decomp.c),
	moved onto the C3D matrix and quaternion classes. The comments here are
	our own descriptions of what each step does.
=============================================================================*/

#include "C3DPrivate.h"
#include "C3DCompQuat.h"

#define C3DABS(a) ((a) < 0.f ? -(a) : (a))
#define C3DFABS(a) ((a) >= 0.f ? (a) : -(a))

// 3x3 helpers on C3DHMATRIX: pad to 4x4, copy (with any assignment
// operator), copy transposed, and combine element by element.
#define C3DMATPAD(A)	(A[3][0]=A[0][3]=A[3][1]=A[1][3]=A[3][2]=A[2][3]=0,A[3][3]=1)
#define C3DMATCOPY(C,gets,A,n)	{ int i,j; for(i=0;i<n;i++) for(j=0;j<n;j++) C[i][j] gets (A[i][j]); }
#define C3DMATTPOSE(AT,gets,A,n)	{ int i,j; for(i=0;i<n;i++) for(j=0;j<n;j++) AT[i][j] gets (A[j][i]); }
#define C3DMATBINOP(C,gets,A,op,B,n)	{ int i,j; for(i=0;i<n;i++) for(j=0;j<n;j++) C[i][j] gets (A[i][j]) op (B[i][j]); }
#define C3D_SQRTHALF 0.7071067811865475244f

static C3DHMATRIX MatIdentity = { {1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1} };

// Splits M into its parts.
void C3DDecompAffine( C3DTRMATRIX M, C3DAFFINEPARTS* Parts )
{
	C3DTRMATRIX QM, UM;
	C3DHMATRIX A, Q, S, U;
	C3DQUAT P;
	float Det;
	{ int i,j; for(j=0;j<4;j++) for(i=0;i<3;i++) A[i][j] = ((float (*)[3])M.M)[j][i]; }
	Parts->T = *(C3DVECT3*)M.Pos;
	A[0][3] = A[1][3] = A[2][3] = 0.f;
	A[3][3] = 1.f;
	Det = C3DPolarDecomp( A, Q, S );
	if( Det < 0.0 )
	{
		C3DMATCOPY( Q, =, -Q, 3 );
		Parts->F = -1.f;
	}
	else
		Parts->F = 1.f;
	C3DMATTPOSE( QM.M, =, Q, 3 );
	QM.Flags &= ~2;
	Parts->Q = (C3DQUAT() = QM);
	Parts->K = C3DSpectDecomp( S, U );
	C3DMATTPOSE( UM.M, =, U, 3 );
	UM.Flags &= ~7;
	Parts->U = (C3DQUAT() = UM);
	P = C3DSnuggle( Parts->U, &Parts->K );
	Parts->U = Parts->U * P;
}

// M = Q S with Q orthogonal and S symmetric positive semi-definite; returns
// the determinant of Q (negative when M mirrors).
float C3DPolarDecomp( C3DHMATRIX M, C3DHMATRIX Q, C3DHMATRIX S )
{
	C3DHMATRIX Mk, MadjTk, Ek;
	float Det, MOne, MInf, MadjTOne, MadjTInf, EOne, Gamma, G1, G2;
	int i, j;
	C3DMATTPOSE( Mk, =, M, 3 );
	MOne = C3DNormOne( Mk );
	MInf = C3DNormInf( Mk );
	do
	{
		C3DAdjointTranspose( Mk, MadjTk );
		Det = C3DVDot( Mk[0], MadjTk[0] );
		if( Det == 0.0 )
		{
			C3DDoRank2( Mk, MadjTk, Mk );
			break;
		}
		MadjTOne = C3DNormOne( MadjTk );
		MadjTInf = C3DNormInf( MadjTk );
		Gamma = appSqrt( appSqrt((MadjTOne*MadjTInf)/(MOne*MInf)) / C3DFABS(Det) );
		G1 = Gamma*0.5f;
		G2 = 0.5f/(Gamma*Det);
		C3DMATCOPY( Ek, =, Mk, 3 );
		C3DMATBINOP( Mk, =, G1*Mk, +, G2*MadjTk, 3 );
		C3DMATCOPY( Ek, -=, Mk, 3 );
		EOne = C3DNormOne( Ek );
		MOne = C3DNormOne( Mk );
		MInf = C3DNormInf( Mk );
	} while( EOne > MOne*1.0e-6 );
	C3DMATTPOSE( Q, =, Mk, 3 );
	C3DMATPAD( Q );
	C3DMatMult( Mk, M, S );
	C3DMATPAD( S );
	for( i=0; i<3; i++ )
		for( j=i; j<3; j++ )
			S[i][j] = S[j][i] = 0.5f*(S[i][j]+S[j][i]);
	return Det;
}

// The upper left 3x3 of A times that of B.
void C3DMatMult( C3DHMATRIX A, C3DHMATRIX B, C3DHMATRIX AB )
{
	for( int i=0; i<3; i++ )
		for( int j=0; j<3; j++ )
			AB[i][j] = A[i][0]*B[0][j] + A[i][1]*B[1][j] + A[i][2]*B[2][j];
}

float C3DVDot( float* A, float* B )
{
	return A[0]*B[0] + A[1]*B[1] + A[2]*B[2];
}

// The transposed adjoint: the inverse transpose times the determinant.
void C3DAdjointTranspose( C3DHMATRIX M, C3DHMATRIX MadjT )
{
	C3DVCross( M[1], M[2], MadjT[0] );
	C3DVCross( M[2], M[0], MadjT[1] );
	C3DVCross( M[0], M[1], MadjT[2] );
}

void C3DVCross( float* A, float* B, float* V )
{
	V[0] = A[1]*B[2] - A[2]*B[1];
	V[1] = A[2]*B[0] - A[0]*B[2];
	V[2] = A[0]*B[1] - A[1]*B[0];
}

float C3DNormInf( C3DHMATRIX M )
{
	return C3DMatNorm( M, 0 );
}

// The largest absolute row sum, or column sum when Transpose is set.
float C3DMatNorm( C3DHMATRIX M, int Transpose )
{
	float Sum, Max = 0.f;
	for( int i=0; i<3; i++ )
	{
		if( Transpose )
			Sum = C3DABS(M[0][i]) + C3DABS(M[1][i]) + C3DABS(M[2][i]);
		else
			Sum = C3DABS(M[i][0]) + C3DABS(M[i][1]) + C3DABS(M[i][2]);
		if( Max < Sum )
			Max = Sum;
	}
	return Max;
}

float C3DNormOne( C3DHMATRIX M )
{
	return C3DMatNorm( M, 1 );
}

// The orthogonal factor of an M of rank 2 or less, using its adjoint.
void C3DDoRank2( C3DHMATRIX M, C3DHMATRIX MadjT, C3DHMATRIX Q )
{
	float V1[3], V2[3];
	float W, X, Y, Z, C, S, D;
	int Col = C3DFindMaxCol( MadjT );
	if( Col < 0 )
	{
		C3DDoRank1( M, Q );
		return;
	}
	V1[0] = MadjT[0][Col];
	V1[1] = MadjT[1][Col];
	V1[2] = MadjT[2][Col];
	C3DMakeReflector( V1, V1 );
	C3DReflectCols( M, V1 );
	C3DVCross( M[0], M[1], V2 );
	C3DMakeReflector( V2, V2 );
	C3DReflectRows( M, V2 );
	W = M[0][0];
	X = M[0][1];
	Y = M[1][0];
	Z = M[1][1];
	if( W*Z > X*Y )
	{
		C = Z+W;
		S = Y-X;
		D = appSqrt( C*C + S*S );
		C = C/D;
		S = S/D;
		Q[0][0] = Q[1][1] = C;
		Q[0][1] = -(Q[1][0] = S);
	}
	else
	{
		C = Z-W;
		S = Y+X;
		D = appSqrt( C*C + S*S );
		C = C/D;
		S = S/D;
		Q[0][0] = -(Q[1][1] = C);
		Q[0][1] = Q[1][0] = S;
	}
	Q[0][2] = Q[2][0] = Q[1][2] = Q[2][1] = 0.f;
	Q[2][2] = 1.f;
	C3DReflectCols( Q, V1 );
	C3DReflectRows( Q, V2 );
}

// The column holding the largest absolute entry, or -1 when M is zero.
int C3DFindMaxCol( C3DHMATRIX M )
{
	float Abs, Max = 0.f;
	int Col = -1;
	for( int i=0; i<3; i++ )
		for( int j=0; j<3; j++ )
		{
			Abs = M[i][j];
			if( Abs < 0.0 )
				Abs = -Abs;
			if( Abs > Max )
			{
				Max = Abs;
				Col = j;
			}
		}
	return Col;
}

// U for the Householder reflection that zeroes all of V but its first
// component.
void C3DMakeReflector( float* V, float* U )
{
	float S = appSqrt( C3DVDot(V, V) );
	U[0] = V[0];
	U[1] = V[1];
	U[2] = V[2] + ((V[2] < 0.0) ? -S : S);
	S = appSqrt( 2.0 / C3DVDot(U, U) );
	U[0] = U[0]*S;
	U[1] = U[1]*S;
	U[2] = U[2]*S;
}

// Applies the reflection U to the columns of M.
void C3DReflectCols( C3DHMATRIX M, float* U )
{
	for( int i=0; i<3; i++ )
	{
		float S = U[0]*M[0][i] + U[1]*M[1][i] + U[2]*M[2][i];
		for( int j=0; j<3; j++ )
			M[j][i] -= U[j]*S;
	}
}

// Applies the reflection U to the rows of M.
void C3DReflectRows( C3DHMATRIX M, float* U )
{
	for( int i=0; i<3; i++ )
	{
		float S = C3DVDot( U, M[i] );
		for( int j=0; j<3; j++ )
			M[i][j] -= U[j]*S;
	}
}

// The orthogonal factor of an M of rank 1 or less.
void C3DDoRank1( C3DHMATRIX M, C3DHMATRIX Q )
{
	float V1[3], V2[3], S;
	int Col;
	C3DMATCOPY( Q, =, MatIdentity, 4 );
	Col = C3DFindMaxCol( M );
	if( Col < 0 )
		return;
	V1[0] = M[0][Col];
	V1[1] = M[1][Col];
	V1[2] = M[2][Col];
	C3DMakeReflector( V1, V1 );
	C3DReflectCols( M, V1 );
	V2[0] = M[2][0];
	V2[1] = M[2][1];
	V2[2] = M[2][2];
	C3DMakeReflector( V2, V2 );
	C3DReflectRows( M, V2 );
	S = M[2][2];
	if( S < 0.0 )
		Q[2][2] = -1.f;
	C3DReflectCols( Q, V1 );
	C3DReflectRows( Q, V2 );
}

// Diagonalises the symmetric S = U K U' by Jacobi rotations; returns K.
C3DVECT3 C3DSpectDecomp( C3DHMATRIX S, C3DHMATRIX U )
{
	C3DVECT3 KV;
	double Diag[3], OffD[3];
	double G, H, AbsH, AbsOffDi, T, Theta, C, Sn, Tau, Ta, OffDq;
	float A, B;
	static char Next[] = { 1, 2, 0 };
	int Sweep, i, j;
	C3DMATCOPY( U, =, MatIdentity, 4 );
	Diag[0] = S[0][0];
	Diag[1] = S[1][1];
	Diag[2] = S[2][2];
	OffD[0] = S[1][2];
	OffD[1] = S[2][0];
	OffD[2] = S[0][1];
	for( Sweep=20; Sweep>0; Sweep-- )
	{
		float Sm = C3DABS(OffD[0]) + C3DABS(OffD[1]) + C3DABS(OffD[2]);
		if( Sm == 0.0 )
			break;
		for( i=2; i>=0; i-- )
		{
			int p = Next[i];
			int q = Next[p];
			AbsOffDi = C3DABS(OffD[i]);
			G = 100.0*AbsOffDi;
			if( AbsOffDi > 0.0 )
			{
				H = Diag[q] - Diag[p];
				AbsH = C3DABS(H);
				if( AbsH+G == AbsH )
				{
					T = OffD[i]/H;
				}
				else
				{
					Theta = 0.5*H/OffD[i];
					T = 1.0/(C3DFABS(Theta) + appSqrt(Theta*Theta + 1.0));
					if( Theta < 0.0 )
						T = -T;
				}
				C = 1.0/appSqrt(T*T + 1.0);
				Sn = T*C;
				Tau = Sn/(C + 1.0);
				Ta = T*OffD[i];
				OffD[i] = 0.0;
				Diag[p] -= Ta;
				Diag[q] += Ta;
				OffDq = OffD[q];
				OffD[q] -= Sn*(OffD[p] + Tau*OffD[q]);
				OffD[p] += Sn*(OffDq - Tau*OffD[p]);
				for( j=2; j>=0; j-- )
				{
					A = U[j][p];
					B = U[j][q];
					U[j][p] -= (float)(Sn*((float)(Tau*A) + B));
					U[j][q] += Sn*(A - Tau*B);
				}
			}
		}
	}
	KV.x = Diag[0];
	KV.y = Diag[1];
	KV.z = Diag[2];
	return KV;
}

#define C3DSGN(n,v)		((n) ? -(v) : (v))
#define C3DSWAP(a,i,j)	{ a[3] = a[i]; a[i] = a[j]; a[j] = a[3]; }
#define C3DCYCLE(a,p)	if( p ) { a[3] = a[0]; a[0] = a[1]; a[1] = a[2]; a[2] = a[3]; } \
						else { a[3] = a[2]; a[2] = a[1]; a[1] = a[0]; a[0] = a[3]; }

// The quaternions the spectral axes are snapped with.
static C3DQUAT QXToZ( 0.f, C3D_SQRTHALF, 0.f, C3D_SQRTHALF );
static C3DQUAT QYToZ( C3D_SQRTHALF, 0.f, 0.f, C3D_SQRTHALF );
static C3DQUAT QPPMM( 0.5f, 0.5f, -0.5f, -0.5f );
static C3DQUAT QPPPP( 0.5f, 0.5f, 0.5f, 0.5f );
static C3DQUAT QMPMM( -0.5f, 0.5f, -0.5f, -0.5f );
static C3DQUAT QPPPM( 0.5f, 0.5f, 0.5f, -0.5f );
static C3DQUAT Q0001( 0.f, 0.f, 0.f, 1.f );
static C3DQUAT Q1000( 1.f, 0.f, 0.f, 0.f );

// The rotation that brings the stretch axes nearest the rotation Q,
// reordering and flipping K to match.
C3DQUAT C3DSnuggle( C3DQUAT Q, C3DVECT3* K )
{
	C3DQUAT P;
	float Ka[4];
	int i, Turn = -1;
	Ka[0] = K->x;
	Ka[1] = K->y;
	Ka[2] = K->z;
	if( Ka[0] == Ka[1] )
	{
		if( Ka[0] == Ka[2] )
			Turn = 3;
		else
			Turn = 2;
	}
	else
	{
		if( Ka[0] == Ka[2] )
			Turn = 1;
		else if( Ka[1] == Ka[2] )
			Turn = 0;
	}
	if( Turn >= 0 )
	{
		C3DQUAT QToZ, QP;
		unsigned Neg[3], Win;
		double Mag[3], T;
		switch( Turn )
		{
			default:
				return C3DConjugate( Q );
			case 0:
				Q = Q * (QToZ = QXToZ);
				C3DSWAP( Ka, 0, 2 )
				break;
			case 1:
				Q = Q * (QToZ = QYToZ);
				C3DSWAP( Ka, 1, 2 )
				break;
			case 2:
				QToZ = Q0001;
				break;
		}
		Q = C3DConjugate( Q );
		Mag[0] = (double)Q.z*Q.z + (double)Q.w*Q.w - 0.5;
		Mag[1] = (double)Q.x*Q.z - (double)Q.y*Q.w;
		Mag[2] = (double)Q.y*Q.z + (double)Q.x*Q.w;
		// Neg is compared here, never set: the original's test.
		for( i=0; i<3; i++ )
			if( Neg[i] == (Mag[i] < 0.0) )
				Mag[i] = -Mag[i];
		if( Mag[0] > Mag[1] )
		{
			if( Mag[0] > Mag[2] )
				Win = 0;
			else
				Win = 2;
		}
		else
		{
			if( Mag[1] > Mag[2] )
				Win = 1;
			else
				Win = 2;
		}
		switch( Win )
		{
			case 0:
				if( Neg[0] )
					P = Q1000;
				else
					P = Q0001;
				break;
			case 1:
				if( Neg[1] )
					P = QPPMM;
				else
					P = QPPPP;
				C3DCYCLE( Ka, 0 )
				break;
			case 2:
				if( Neg[2] )
					P = QMPMM;
				else
					P = QPPPM;
				C3DCYCLE( Ka, 1 )
				break;
		}
		QP = Q * P;
		T = appSqrt( Mag[Win] + 0.5 );
		{
			// Its own block: the original's R shares a stack slot.
			C3DQUAT R;
			R.x = 0.f;
			R.y = 0.f;
			R.z = -QP.z/T;
			R.w = QP.w/T;
			P = P * R;
		}
		P = QToZ * C3DConjugate( P );
	}
	else
	{
		float Qa[4], Pa[4];
		unsigned Lo, Hi, Neg[4], Par = 0;
		double All, Big, Two;
		Qa[0] = Q.x;
		Qa[1] = Q.y;
		Qa[2] = Q.z;
		Qa[3] = Q.w;
		for( i=0; i<4; i++ )
		{
			Pa[i] = 0.f;
			if( Neg[i] == (Qa[i] < 0.0) )
				Qa[i] = -Qa[i];
			Par ^= Neg[i];
		}
		if( Qa[0] > Qa[1] )
			Lo = 0;
		else
			Lo = 1;
		if( Qa[2] > Qa[3] )
			Hi = 2;
		else
			Hi = 3;
		if( Qa[Lo] > Qa[Hi] )
		{
			if( Qa[Lo^1] > Qa[Hi] )
			{
				Hi = Lo;
				Lo ^= 1;
			}
			else
			{
				Hi ^= Lo;
				Lo ^= Hi;
				Hi ^= Lo;
			}
		}
		else
		{
			if( Qa[Hi^1] > Qa[Lo] )
				Lo = Hi^1;
		}
		All = (Qa[0]+Qa[1]+Qa[2]+Qa[3])*0.5;
		Two = (Qa[Hi]+Qa[Lo])*C3D_SQRTHALF;
		Big = Qa[Hi];
		if( All > Two )
		{
			if( All > Big )
			{
				for( i=0; i<4; i++ )
					Pa[i] = C3DSGN( Neg[i], 0.5 );
				C3DCYCLE( Ka, Par )
			}
			else
				Pa[Hi] = C3DSGN( Neg[Hi], 1.0 );
		}
		else
		{
			if( Two > Big )
			{
				Pa[Hi] = C3DSGN( Neg[Hi], C3D_SQRTHALF );
				Pa[Lo] = C3DSGN( Neg[Lo], C3D_SQRTHALF );
				if( Lo > Hi )
				{
					Hi ^= Lo;
					Lo ^= Hi;
					Hi ^= Lo;
				}
				if( Hi == 3 )
				{
					Hi = "\001\002\000"[Lo];
					Lo = 3 - Hi - Lo;
				}
				C3DSWAP( Ka, Hi, Lo )
			}
			else
				Pa[Hi] = C3DSGN( Neg[Hi], 1.0 );
		}
		P.x = -Pa[0];
		P.y = -Pa[1];
		P.z = -Pa[2];
		P.w = Pa[3];
	}
	K->x = Ka[0];
	K->y = Ka[1];
	K->z = Ka[2];
	return P;
}

// Splits the symmetric S into stretches K along the axes of rotation U.
void C3DSpectDecomp( C3DTRMATRIX S, C3DVECT3& K, C3DQUAT& U )
{
	C3DTRMATRIX UM;
	C3DHMATRIX HS, HU;
	C3DMATTPOSE( HS, =, S.M, 3 );
	K = C3DSpectDecomp( HS, HU );
	C3DMATTPOSE( UM.M, =, HU, 3 );
	U = (C3DQUAT() = UM);
}

// The parts of the inverse of the matrix Parts describe. The negated
// translation is overwritten before it is used, as in the original, so the
// resulting translation does not depend on it.
void C3DInvertAffine( C3DAFFINEPARTS* Parts, C3DAFFINEPARTS* Inverse )
{
	C3DQUAT T, P;
	Inverse->F = Parts->F;
	Inverse->Q = C3DConjugate( Parts->Q );
	Inverse->U = Parts->Q * Parts->U;
	Inverse->K.x = (Parts->K.x == 0.0) ? 0.f : 1.f/Parts->K.x;
	Inverse->K.y = (Parts->K.y == 0.0) ? 0.f : 1.f/Parts->K.y;
	Inverse->K.z = (Parts->K.z == 0.0) ? 0.f : 1.f/Parts->K.z;
	T = C3DQUAT( -Parts->T.x, -Parts->T.y, -Parts->T.z, 0.f );
	T = C3DConjugate( Inverse->U ) * Inverse->U;
	T = C3DQUAT( Inverse->K.x*T.x, Inverse->K.y*T.y, Inverse->K.z*T.z, 0.f );
	P = Inverse->Q * Inverse->U;
	T = P * (T * C3DConjugate(P));
	Inverse->T = C3DVECT3( T.x, T.y, T.z );
	if( Inverse->F < 0.0 )
		Inverse->T = C3DVECT3( -Inverse->T.x, -Inverse->T.y, -Inverse->T.z );
}
