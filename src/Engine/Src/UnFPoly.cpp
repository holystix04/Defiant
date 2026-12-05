/*=============================================================================
	UnFPoly.cpp: The editor's polygons.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	FPoly.
-----------------------------------------------------------------------------*/

void FPoly::Init()
{
	guard(FPoly::Init);
	Base			= FVector(0,0,0);
	Normal			= FVector(0,0,0);
	TextureU		= FVector(0,0,0);
	TextureV		= FVector(0,0,0);
	PolyFlags       = 0;
	Actor			= NULL;
	Texture         = NULL;
	ItemName        = NAME_None;
	NumVertices     = 0;
	iLink           = INDEX_NONE;
	iBrushPoly		= INDEX_NONE;
	PanU			= 0;
	PanV			= 0;
	unguard;
}

// Turns the polygon around: its normal and the order of its vertices.
void FPoly::Reverse()
{
	guard(FPoly::Reverse);
	FVector Temp;
	int i,c;
	Normal *= -1;
	c = NumVertices/2;
	for( i=0; i<c; i++ )
	{
		Temp = Vertex[i];
		Vertex[i] = Vertex[(NumVertices-1)-i];
		Vertex[(NumVertices-1)-i] = Temp;
	}
	unguard;
}

// Drops vertices that coincide with the one before; returns how many remain.
int FPoly::Fix()
{
	guard(FPoly::Fix);
	int i,j,prev;
	j=0; prev=NumVertices-1;
	for( i=0; i<NumVertices; i++ )
	{
		if( !FPointsAreSame( Vertex[i], Vertex[prev] ) )
		{
			if( j != i )
				Vertex[j] = Vertex[i];
			prev = j;
			j++;
		}
		else debugf( NAME_Warning, TEXT("FPoly::Fix: Collapsed a point") );
	}
	if( j>=3 )
		NumVertices = j;
	else
		NumVertices = 0;
	return NumVertices;
	unguard;
}

FLOAT FPoly::Area()
{
	guard(FPoly::Area);
	FVector Side1,Side2;
	FLOAT Area;
	int i;
	Area  = 0.f;
	Side1 = Vertex[1] - Vertex[0];
	for( i=2; i<NumVertices; i++ )
	{
		Side2 = Vertex[i] - Vertex[0];
		Area += (Side1 ^ Side2).Size();
		Side1 = Side2;
	}
	return Area;
	unguard;
}

// Tells which side of a plane the polygon is on; if it straddles the plane
// and FrontPoly is given, cuts it in two.
int FPoly::SplitWithPlane
(
	const FVector&	PlaneBase,
	const FVector&	PlaneNormal,
	FPoly*			FrontPoly,
	FPoly*			BackPoly,
	int				VeryPrecise
) const
{
	guard(FPoly::SplitWithPlane);
	FVector 	Intersection;
	FLOAT   	Dist=0,MaxDist=0,MinDist=0;
	FLOAT		PrevDist,Thresh;
	enum 	  	{V_FRONT,V_BACK,V_EITHER} Status,PrevStatus=V_EITHER;
	int     	i,j;

	if( VeryPrecise )	Thresh = THRESH_SPLIT_POLY_PRECISELY;
	else				Thresh = THRESH_SPLIT_POLY_WITH_PLANE;
	check(NumVertices>=3);
	check(NumVertices<=MAX_VERTICES);

	// The distances of the nearest and farthest vertex from the plane tell
	// which side the polygon is on.
	for( i=0; i<NumVertices; i++ )
	{
		Dist = FPointPlaneDist( Vertex[i], PlaneBase, PlaneNormal );
		if( i==0 || Dist>MaxDist ) MaxDist=Dist;
		if( i==0 || Dist<MinDist ) MinDist=Dist;
		if     ( Dist > +Thresh ) PrevStatus = V_FRONT;
		else if( Dist < -Thresh ) PrevStatus = V_BACK;
	}
	if( MaxDist<Thresh && MinDist>-Thresh )
	{
		return SP_Coplanar;
	}
	else if( MaxDist<Thresh )
	{
		return SP_Back;
	}
	else if( MinDist>-Thresh )
	{
		return SP_Front;
	}
	else
	{
		// It straddles the plane.
		if( FrontPoly==NULL )
			return SP_Split;
		if( NumVertices > MAX_VERTICES )
			appErrorf( TEXT("%s"), TEXT("FPoly::SplitWithPlane: Vertex overflow") );
		*FrontPoly = *this;
		FrontPoly->PolyFlags |= PF_EdCut;
		FrontPoly->NumVertices = 0;
		*BackPoly = *this;
		BackPoly->PolyFlags |= PF_EdCut;
		BackPoly->NumVertices = 0;
		j = NumVertices-1;
		for( i=0; i<NumVertices; i++ )
		{
			PrevDist = Dist;
			Dist     = FPointPlaneDist( Vertex[i], PlaneBase, PlaneNormal );
			if     ( Dist > +Thresh ) Status = V_FRONT;
			else if( Dist < -Thresh ) Status = V_BACK;
			else                      Status = PrevStatus;
			if( Status != PrevStatus )
			{
				// This side crosses the plane.
				if( Dist>=-Thresh && Dist<+Thresh )
				{
					// At its end.
					if( PrevStatus == V_FRONT )
					{
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[i];
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[i];
					}
					else
					{
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[i];
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[i];
					}
				}
				else if( PrevDist>=-Thresh && PrevDist<+Thresh )
				{
					// At its start.
					if( Status == V_FRONT )
					{
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[j];
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[i];
					}
					else
					{
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[j];
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[i];
					}
				}
				else
				{
					// In between.
					Intersection = FLinePlaneIntersection( Vertex[j], Vertex[i], PlaneBase, PlaneNormal );
					if( PrevStatus == V_FRONT )
					{
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Intersection;
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Intersection;
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[i];
					}
					else
					{
						BackPoly ->Vertex[BackPoly ->NumVertices++] = Intersection;
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Intersection;
						FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[i];
					}
				}
			}
			else
			{
				if( Status==V_FRONT ) FrontPoly->Vertex[FrontPoly->NumVertices++] = Vertex[i];
				else                  BackPoly ->Vertex[BackPoly ->NumVertices++] = Vertex[i];
			}
			j          = i;
			PrevStatus = Status;
		}

		// Rounding may have left a sliver on one side.
		if( FrontPoly->Fix()<3 )
		{
			debugf( NAME_Warning, TEXT("FPoly::SplitWithPlane: Ignored front sliver") );
			return SP_Back;
		}
		else if( BackPoly->Fix()<3 )
		{
			debugf( NAME_Warning, TEXT("FPoly::SplitWithPlane: Ignored back sliver") );
			return SP_Front;
		}
		else return SP_Split;
	}
	unguard;
}

// SplitWithPlane by a BSP node's plane.
int FPoly::SplitWithNode
(
	const UModel*	Model,
	INT				iNode,
	FPoly*			FrontPoly,
	FPoly*			BackPoly,
	INT				VeryPrecise
) const
{
	guard(FPoly::SplitWithNode);
	const FBspNode& Node = Model->Nodes(iNode);
	const FBspSurf& Surf = Model->Surfs(Node.iSurf);
	return SplitWithPlane
	(
		Model->Points (Surf.pBase),
		Model->Vectors(Surf.vNormal),
		FrontPoly,
		BackPoly,
		VeryPrecise
	);
	unguard;
}

// A quicker SplitWithPlane that cuts exactly at the plane and leaves slivers.
int FPoly::SplitWithPlaneFast
(
	const FPlane	Plane,
	FPoly*			FrontPoly,
	FPoly*			BackPoly
) const
{
	guard(FPoly::SplitWithPlaneFast);
	enum {V_FRONT=0,V_BACK=1} Status,PrevStatus,VertStatus[MAX_VERTICES],*StatusPtr;
	int Front=0,Back=0;

	StatusPtr = &VertStatus[0];
	int i;
	for( i=0; i<NumVertices; i++ )
	{
		FLOAT Dist = Plane.PlaneDot(Vertex[i]);
		if( Dist >= 0.0 )
		{
			*StatusPtr++ = V_FRONT;
			if( Dist > +THRESH_SPLIT_POLY_WITH_PLANE )
				Front=1;
		}
		else
		{
			*StatusPtr++ = V_BACK;
			if( Dist < -THRESH_SPLIT_POLY_WITH_PLANE )
				Back=1;
		}
	}
	if( !Front )
	{
		if( Back ) return SP_Back;
		else       return SP_Coplanar;
	}
	if( !Back )
	{
		return SP_Front;
	}
	else
	{
		if( FrontPoly )
		{
			const FVector *V  = &Vertex            [0];
			const FVector *W  = &Vertex            [NumVertices-1];
			FVector *V1       = &FrontPoly->Vertex [0];
			FVector *V2       = &BackPoly ->Vertex [0];
			PrevStatus        = VertStatus         [NumVertices-1];
			StatusPtr         = &VertStatus        [0];

			int N1=0, N2=0;
			for( i=0; i<NumVertices; i++ )
			{
				Status = *StatusPtr++;
				if( Status != PrevStatus )
				{
					*V1++ = *V2++ = FLinePlaneIntersection( *W, *V, Plane );
					if( PrevStatus == V_FRONT )	{*V2++ = *V; N1++; N2+=2;}
					else						{*V1++ = *V; N2++; N1+=2;}
				}
				else if( Status==V_FRONT )	{*V1++ = *V; N1++;}
				else						{*V2++ = *V; N2++;}
				PrevStatus = Status;
				W          = V++;
			}
			FrontPoly->NumVertices	= N1;
			FrontPoly->Base			= Base;
			FrontPoly->Normal		= Normal;
			FrontPoly->PolyFlags	= PolyFlags;

			BackPoly->NumVertices	= N2;
			BackPoly->Base			= Base;
			BackPoly->Normal		= Normal;
			BackPoly->PolyFlags		= PolyFlags;
		}
		return SP_Split;
	}
	unguard;
}

// Gives the second half of the vertices to another polygon.
void FPoly::SplitInHalf( FPoly* OtherHalf )
{
	guard(FPoly::SplitInHalf);
	int m = NumVertices/2;
	int i;
	if( (NumVertices<=3) || (NumVertices>MAX_VERTICES) )
		appErrorf( TEXT("FPoly::SplitInHalf: %i Vertices"), NumVertices );
	*OtherHalf = *this;
	OtherHalf->NumVertices = (NumVertices-m) + 1;
	NumVertices            = (m            ) + 1;
	for( i=0; i<(OtherHalf->NumVertices-1); i++ )
		OtherHalf->Vertex[i] = Vertex[i+m];
	OtherHalf->Vertex[OtherHalf->NumVertices-1] = Vertex[0];
	PolyFlags            |= PF_EdCut;
	OtherHalf->PolyFlags |= PF_EdCut;
	unguard;
}

// Computes the normal; returns 1 if the polygon has no area.
int FPoly::CalcNormal()
{
	guard(FPoly::CalcNormal);
	Normal = FVector(0,0,0);
	for( int i=2; i<NumVertices; i++ )
		Normal += (Vertex[i-1] - Vertex[0]) ^ (Vertex[i] - Vertex[0]);
	if( Normal.SizeSquared() < (FLOAT)THRESH_ZERO_NORM_SQUARED )
	{
		debugf( NAME_Warning, TEXT("FPoly::CalcNormal: Zero-area polygon") );
		return 1;
	}
	Normal.Normalize();
	return 0;
	unguard;
}

void FPoly::Transform
(
	const FModelCoords&	Coords,
	const FVector&		PreSubtract,
	const FVector&		PostAdd,
	FLOAT				Orientation
)
{
	guard(FPoly::Transform);
	FVector 	Temp;
	int 		i,m;

	TextureU = TextureU.TransformVectorBy(Coords.VectorXform);
	TextureV = TextureV.TransformVectorBy(Coords.VectorXform);

	Base = (Base - PreSubtract).TransformVectorBy(Coords.PointXform) + PostAdd;
	for( i=0; i<NumVertices; i++ )
		Vertex[i] = (Vertex[i] - PreSubtract).TransformVectorBy(Coords.PointXform) + PostAdd;

	// A mirroring transform reverses the order of the vertices.
	if( Orientation < 0.0 )
	{
		m = NumVertices/2;
		for( i=0; i<m; i++ )
		{
			Temp = Vertex[i];
			Vertex[i] = Vertex[(NumVertices-1)-i];
			Vertex[(NumVertices-1)-i] = Temp;
		}
	}

	Normal = Normal.TransformVectorBy(Coords.VectorXform).SafeNormal();
	unguard;
}

// Drops vertices that lie on a line with their neighbours; returns 0 if the
// polygon collapses or isn't convex.
INT FPoly::RemoveColinears()
{
	guard(FPoly::RemoveColinears);
	FVector  SidePlaneNormal[MAX_VERTICES];
	FVector  Side;
	INT      i,j;

	for( i=0; i<NumVertices; i++ )
	{
		j=i-1; if( j<0 ) j=NumVertices-1;

		// The plane through this side, square to the polygon.
		Side = Vertex[i] - Vertex[j];
		SidePlaneNormal[i] = Side ^ Normal;
		if( !SidePlaneNormal[i].Normalize() )
		{
			// The two vertices are too close.
			appMemcpy( &Vertex[i], &Vertex[i+1], (NumVertices-(i+1)) * sizeof(FVector) );
			if( --NumVertices<3 ) {NumVertices = 0; return 0;}
			i--;
		}
	}
	for( i=0; i<NumVertices; i++ )
	{
		j=i+1; if( j>=NumVertices ) j=0;
		if( FPointsAreNear(SidePlaneNormal[i],SidePlaneNormal[j],FLOAT_NORMAL_THRESH) )
		{
			// The two sides are in line.
			appMemcpy( &Vertex[i], &Vertex[i+1], (NumVertices-(i+1)) * sizeof(FVector) );
			appMemcpy( &SidePlaneNormal[i], &SidePlaneNormal[i+1], (NumVertices-(i+1)) * sizeof(FVector) );
			if( --NumVertices<3 ) {NumVertices = 0; return 0;}
			i--;
		}
		else
		{
			for( j=0; j<NumVertices; j++ )
			{
				if( j != i )
				{
					switch( SplitWithPlane( Vertex[i], SidePlaneNormal[i], NULL, NULL, 0 ) )
					{
						case SP_Front: return 0;
						case SP_Split: return 0;
					}
				}
			}
		}
	}
	return 1;
	unguard;
}

// Cuts off what is behind a plane; returns how many vertices remain.
int FPoly::Split( const FVector& Normal, const FVector& Base, int NoOverflow )
{
	guard(FPoly::Split);
	if( NoOverflow && NumVertices>=FPoly::VERTEX_THRESHOLD )
	{
		// No room to cut.
		if( SplitWithPlaneFast( FPlane(Base,Normal), NULL, NULL )==SP_Back )
			return 0;
		else
			return NumVertices;
	}
	else
	{
		FPoly Front, Back;
		switch( SplitWithPlaneFast( FPlane(Base,Normal), &Front, &Back ) )
		{
			case SP_Back:
				return 0;
			case SP_Split:
				*this = Front;
				return NumVertices;
			default:
				return NumVertices;
		}
	}
	unguard;
}

// Checks the polygon and fills in its normal and texture directions.
int FPoly::Finalize( int NoError )
{
	guard(FPoly::Finalize);
	Fix();
	if( NumVertices<3 )
	{
		debugf( NAME_Warning, TEXT("FPoly::Finalize: Not enough vertices (%i)"), NumVertices );
		if( NoError )
			return -1;
		else
			appErrorf( TEXT("FPoly::Finalize: Not enough vertices (%i)"), NumVertices );
	}

	// The normal.
	if( Normal.IsZero() && NumVertices>=3 )
	{
		if( CalcNormal() )
		{
			debugf( NAME_Warning, TEXT("FPoly::Finalize: Normalization failed, verts=%i, size=%f"), NumVertices, Normal.Size() );
			if( NoError )
				return -1;
			else
				appErrorf( TEXT("FPoly::Finalize: Normalization failed, verts=%i, size=%f"), NumVertices, Normal.Size() );
		}
	}

	// The texture directions.
	if( TextureU.IsZero() && TextureV.IsZero() )
	{
		for( int i=1; i<NumVertices; i++ )
		{
			TextureU = ((Vertex[0] - Vertex[i]) ^ Normal).SafeNormal();
			TextureV = (Normal ^ TextureU).SafeNormal();
			if( TextureU.SizeSquared()!=0 && TextureV.SizeSquared()!=0 )
				break;
		}
	}
	return 0;
	unguard;
}

/*-----------------------------------------------------------------------------
	UPolys.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UPolys);

/*-----------------------------------------------------------------------------
	Facing.
-----------------------------------------------------------------------------*/

// Whether the front of each polygon can be seen from the other.
int FPoly::Faces( const FPoly& Test ) const
{
	guardSlow(FPoly::Faces);
	if( IsCoplanar( Test ) )
		return 0;
	for( int i=0; i<Test.NumVertices; i++ )
	{
		if( !IsBackfaced( Test.Vertex[i] ) )
		{
			for( int j=0; j<NumVertices; j++ )
				if( Test.IsBackfaced( Vertex[j] ) )
					return 1;
			return 0;
		}
	}
	return 0;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
