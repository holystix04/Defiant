/*=============================================================================
	C3DTrMatrix.h: a 4x3 transformation matrix (rotation and scale in the
	first three rows, translation in the fourth) with flags that let the
	common cases skip work.
=============================================================================*/

#ifndef _INC_C3DTRMATRIX
#define _INC_C3DTRMATRIX

#include "C3DString.h"
#include "C3DVect3.h"

class FArchive;

// What a matrix is known not to hold; all three make the identity.
enum
{
	TRM_NOTRANSLATION	= 1,	// The fourth row is zero.
	TRM_NOROTATION		= 2,	// The first three rows are the unit axes.
	TRM_NOSCALE			= 4,	// The first three rows are unit length.
	TRM_IDENTITY		= 7,
};

enum EC3DIdentity { C3D_IDENTITY };

// sizeof 52. Points are row vectors: P' = P * M, so A * B applies A first.
// The rows are one array (loops run over all four), with the translation
// also reachable as Pos.
class C3DTRMATRIX
{
public:
	union
	{
		float M[4][3];
		struct
		{
			float Rot[3][3];
			float Pos[3];
		};
	};
	unsigned int Flags;

	C3DTRMATRIX()
	{
		M[0][0] = 1.f; M[0][1] = 0.f; M[0][2] = 0.f;
		M[1][0] = 0.f; M[1][1] = 1.f; M[1][2] = 0.f;
		M[2][0] = 0.f; M[2][1] = 0.f; M[2][2] = 1.f;
		M[3][0] = 0.f; M[3][1] = 0.f; M[3][2] = 0.f;
		Flags = TRM_IDENTITY;
	}
	// The identity, set a second time from the static table.
	C3DTRMATRIX( EC3DIdentity )
	{
		M[0][0] = 1.f; M[0][1] = 0.f; M[0][2] = 0.f;
		M[1][0] = 0.f; M[1][1] = 1.f; M[1][2] = 0.f;
		M[2][0] = 0.f; M[2][1] = 0.f; M[2][2] = 1.f;
		M[3][0] = 0.f; M[3][1] = 0.f; M[3][2] = 0.f;
		Flags = TRM_IDENTITY;
		Identity();
	}
	// Only the flags set; the rows are left as they are.
	C3DTRMATRIX( int InFlags )
	{
		Flags = InFlags;
	}

	C3DVECT3& Row( int i )
	{
		return *(C3DVECT3*)M[i];
	}
	const C3DVECT3& Row( int i ) const
	{
		return *(const C3DVECT3*)M[i];
	}
	int IsIdentity() const
	{
		return (Flags & TRM_IDENTITY) == TRM_IDENTITY;
	}
	void SetTranslation( C3DVECT3 V )
	{
		Row(3) = V;
		Flags &= ~TRM_NOTRANSLATION;
	}
	C3DVECT3 GetTranslation() const
	{
		return Row(3);
	}

	// Setting parts.
	void ClearTranslation();
	void SetRow( int Row, C3DVECT3 V );
	void Identity();
	void ClearRotation();
	void RemoveScale();
	void Orthonormalize();
	void UpdateFlags();

	// Arithmetic.
	C3DTRMATRIX& operator*=( const C3DTRMATRIX& B );
	C3DTRMATRIX& operator+=( const C3DTRMATRIX& B );
	C3DTRMATRIX& operator-=( const C3DTRMATRIX& B );
	int operator==( const C3DTRMATRIX& B ) const;
	C3DTRMATRIX operator*( const C3DTRMATRIX& B ) const;
	C3DTRMATRIX operator+( const C3DTRMATRIX& B ) const;
	C3DTRMATRIX operator-( const C3DTRMATRIX& B ) const;

	// Moving, turning and scaling in place. The Rotate and Scale forms
	// act on every row (after this matrix); the Pre forms on the basis
	// rows only (before it).
	void Translate( const C3DVECT3& V );
	void TranslateLocal( const C3DVECT3& V );
	void RotateX( float Angle );
	void PreRotateX( float Angle );
	void RotateY( float Angle );
	void PreRotateY( float Angle );
	void RotateZ( float Angle );
	void PreRotateZ( float Angle );
	void Scale( const C3DVECT3& S, int bTranslation );
	void PreScale( const C3DVECT3& S, int bTranslation );
	int IsMirrored() const;
};

// The identity.
extern C3DTRMATRIX C3DIdentityMatrix;

// Building matrices.
C3DTRMATRIX C3DTranslationMatrix( const C3DVECT3& V );
C3DTRMATRIX C3DRotationX( float Angle );
C3DTRMATRIX C3DRotationY( float Angle );
C3DTRMATRIX C3DRotationZ( float Angle );
C3DTRMATRIX C3DYawPitchMatrix( float Yaw, float Pitch );
C3DTRMATRIX C3DLookAtMatrix( const C3DVECT3& From, const C3DVECT3& To, const C3DVECT3& Up );
C3DTRMATRIX C3DScaleMatrix( const C3DVECT3& S );
C3DTRMATRIX C3DAxisAngleMatrix( const C3DVECT3& Axis, float Angle );
C3DTRMATRIX C3DEulerMatrix( float Yaw, float Pitch, float Roll );
C3DTRMATRIX C3DRotationBetween( const C3DVECT3& From, const C3DVECT3& To );
C3DTRMATRIX C3DTranspose( const C3DTRMATRIX& M );
C3DTRMATRIX C3DMatrixFrom4x4( const float Src[4][4] );

// Combining matrices.
C3DTRMATRIX C3DInverse( const C3DTRMATRIX& M );
C3DTRMATRIX C3DRelative( const C3DTRMATRIX& A, const C3DTRMATRIX& B );
C3DTRMATRIX C3DConjugate( const C3DTRMATRIX& A, const C3DTRMATRIX& B );

// Transforming vectors.
C3DVECT3 operator*( const C3DTRMATRIX& M, const C3DVECT3& V );
C3DVECT3 operator*( const C3DVECT3& V, const C3DTRMATRIX& M );
C3DVECT3 C3DRotate( const C3DVECT3& V, const C3DTRMATRIX& M );

// Taking matrices apart.
void C3DDecompose( C3DTRMATRIX& Out, const C3DTRMATRIX& M, float* ScaleX, float* ScaleY, float* ScaleZ );
void C3DGetAngles( const C3DTRMATRIX& M, float* Yaw, float* Pitch, float* Roll );
void C3DAlignAxes( C3DTRMATRIX& M, int AlignX, int AlignY, int AlignZ );

FArchive& operator<<( FArchive& Ar, C3DTRMATRIX& M );
C3DMEMORY& operator<<( C3DMEMORY& Mem, C3DTRMATRIX& M );

#endif
