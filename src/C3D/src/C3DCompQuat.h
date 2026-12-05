/*=============================================================================
	C3DCompQuat.h: splitting a matrix into translation, rotation and
	stretch (polar decomposition).
=============================================================================*/

#ifndef _INC_C3DCOMPQUAT
#define _INC_C3DCOMPQUAT

#include "C3DQuat.h"

// A 4x4 matrix as the decomposition works on it: column vectors, so the
// transpose of a C3DTRMATRIX.
typedef float C3DHMATRIX[4][4];

// sizeof 60. M = T F Q U K U', with T the translation, F a sign (-1 when
// M mirrors), Q the rotation, U the stretch axes and K the stretch along
// them.
class C3DAFFINEPARTS
{
public:
	C3DVECT3 T;		// Translation.
	C3DQUAT Q;		// Rotation.
	C3DQUAT U;		// Stretch axes.
	C3DVECT3 K;		// Stretch along them.
	float F;		// Sign of the determinant.
};

void C3DDecompAffine( C3DTRMATRIX M, C3DAFFINEPARTS* Parts );
float C3DPolarDecomp( C3DHMATRIX M, C3DHMATRIX Q, C3DHMATRIX S );
void C3DMatMult( C3DHMATRIX A, C3DHMATRIX B, C3DHMATRIX AB );
float C3DVDot( float* A, float* B );
void C3DAdjointTranspose( C3DHMATRIX M, C3DHMATRIX MadjT );
void C3DVCross( float* A, float* B, float* V );
float C3DNormInf( C3DHMATRIX M );
float C3DMatNorm( C3DHMATRIX M, int Transpose );
float C3DNormOne( C3DHMATRIX M );
void C3DDoRank2( C3DHMATRIX M, C3DHMATRIX MadjT, C3DHMATRIX Q );
int C3DFindMaxCol( C3DHMATRIX M );
void C3DMakeReflector( float* V, float* U );
void C3DReflectCols( C3DHMATRIX M, float* U );
void C3DReflectRows( C3DHMATRIX M, float* U );
void C3DDoRank1( C3DHMATRIX M, C3DHMATRIX Q );
C3DVECT3 C3DSpectDecomp( C3DHMATRIX S, C3DHMATRIX U );
C3DQUAT C3DSnuggle( C3DQUAT Q, C3DVECT3* K );
void C3DSpectDecomp( C3DTRMATRIX S, C3DVECT3& K, C3DQUAT& U );
void C3DInvertAffine( C3DAFFINEPARTS* Parts, C3DAFFINEPARTS* Inverse );

#endif
