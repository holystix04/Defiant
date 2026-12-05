/*=============================================================================
	UnTrace.cpp: Collision of points, lines and boxes with the BSP.
=============================================================================*/

#include "EnginePrivate.h"

/*-----------------------------------------------------------------------------
	Bounds.
-----------------------------------------------------------------------------*/

FBox UModel::GetCollisionBoundingBox( const AActor* Owner ) const
{
	guard(UModel::GetCollisionBoundingBox);
	return Owner ? BoundingBox.TransformBy(Owner->ToWorld()) : BoundingBox;
	unguard;
}

FBox UModel::GetRenderBoundingBox( const AActor* Owner, UBOOL Exact )
{
	guard(UModel::GetRenderBoundingBox);
	if( !Owner )
	{
		return BoundingBox;
	}
	else if( !Exact || !Polys )
	{
		return BoundingBox.TransformBy(Owner->ToWorld());
	}
	else
	{
		FCoords C(Owner->ToWorld());
		FBox B(0);
		for( int i=0; i<Polys->Element.Num(); i++ )
			for( int j=0; j<Polys->Element(i).NumVertices; j++ )
				B += Polys->Element(i).Vertex[j].TransformPointBy(C);
		return B;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Boxes against the BSP. A solid leaf's hull is grown by the box, so the box
	can be taken as a point: each of the hull's planes is pushed out, and so
	are the leaf's bounds and the hull's edges against the box's edges.
-----------------------------------------------------------------------------*/

//
// What the box checks share.
//
struct FBoxCheckInfo
{
	// The directions a hull plane faces.
	enum EConvolveFlags
	{
		CV_XM = 0x01,
		CV_XP = 0x02,
		CV_YM = 0x04,
		CV_YP = 0x08,
		CV_ZM = 0x10,
		CV_ZP = 0x20,
	};

	// The check.
	FCheckResult&	Hit;
	UModel&			Model;
	AActor*			Owner;
	FCoords			Coords;
	FVector			Extent;
	DWORD			ExtraFlags;
	INT				NumHulls;
	FVector			LocalHit;
	FBox			Box;
	FLOAT			T0,T1;

	// The hull.
	FPlane			Hulls[64];
	INT				Flags[64];
	const INT		*HullNodes;

	// Constructor.
	FBoxCheckInfo
	(
		FCheckResult&	InHit,
		UModel&			InModel,
		AActor*			InOwner,
		FVector			InExtent,
		DWORD			InExtraFlags
	)
	:	Hit				(InHit)
	,	Model			(InModel)
	,	Owner			(InOwner)
	,	Coords			(Owner ? Owner->ToWorld() : GMath.UnitCoords)
	,	Extent			(InExtent)
	,	ExtraFlags		(InExtraFlags)
	,	Box				(0)
	{}

	// Reads a leaf's hull, and the bounds behind it.
	void SetupHulls( const FBspNode& Node )
	{
		HullNodes = &Model.LeafHulls( Node.iCollisionBound );
		for( NumHulls=0; HullNodes[NumHulls]!=INDEX_NONE && NumHulls<ARRAY_COUNT(Hulls); NumHulls++ )
		{
			FPlane& Hull = Hulls[NumHulls];
			Hull         = Model.Nodes(HullNodes[NumHulls] & ~0x40000000).Plane;
			if( Owner )
				Hull = Hull.TransformPlaneByOrtho( Coords );
			if( HullNodes[NumHulls] & 0x40000000 )
				Hull = Hull.Flip();
			Flags[NumHulls]
			=	((Hull.X < 0.0) ? CV_XM : (Hull.X > 0.0) ? CV_XP : 0)
			|	((Hull.Y < 0.0) ? CV_YM : (Hull.Y > 0.0) ? CV_YP : 0)
			|	((Hull.Z < 0.0) ? CV_ZM : (Hull.Z > 0.0) ? CV_ZP : 0);
		}
		const FLOAT* Temp = (FLOAT*)&Model.LeafHulls( Node.iCollisionBound + NumHulls + 1 );
		Box.Min.X = Temp[0]; Box.Min.Y = Temp[1]; Box.Min.Z = Temp[2];
		Box.Max.X = Temp[3]; Box.Max.Y = Temp[4]; Box.Max.Z = Temp[5];
	}
};

// Grows the edge between hulls i and j along one axis of the box.
#define CONVOLVE_EDGE(a,b,c,mask) \
{ \
	if( (Or2 & (mask)) == (mask) ) \
	{ \
		FVector C1 = FVector(a,b,c)^Hulls[i]; \
		FVector C2 = FVector(a,b,c)^Hulls[j]; \
		if( (C1 | C2) > 0.001 ) \
		{ \
			FVector I,D;\
			FIntersectPlanes2( I, D, Hulls[i], Hulls[j] ); \
			FVector A = (FVector(a,b,c) ^ D).UnsafeNormal(); \
			if( (Hulls[i] | A) < 0.0 ) \
				A *= -1.f; \
			if( !ClipTo( FPlane(I,A), INDEX_NONE ) ) \
				goto NoBlock; \
		} \
	} \
}

// Clips to the hull's planes, its bounds (a little inside its sides) and its
// edges; goes to NoBlock if the box is outside any.
#define CLIP_COLLISION_PRIMITIVE \
{ \
	guardSlow(CLIP_COLLISION_PRIMITIVE); \
	FVector Hit=FVector(0,0,0); \
	int i; \
	for( i=0; i<NumHulls; i++ ) \
		if( !ClipTo( Hulls[i], HullNodes[i] & ~0x40000000) ) \
			goto NoBlock; \
	\
	if( !Owner ) \
		if \
		(   !ClipTo( FPlane( 0.f, 0.f,-1.f,0.1-Box.Min.Z), INDEX_NONE ) \
		||	!ClipTo( FPlane( 0.f, 0.f,+1.f,Box.Max.Z+0.1), INDEX_NONE ) \
		||	!ClipTo( FPlane(-1.f, 0.f, 0.f,0.1-Box.Min.X), INDEX_NONE ) \
		||	!ClipTo( FPlane(+1.f, 0.f, 0.f,Box.Max.X-0.1), INDEX_NONE ) \
		||  !ClipTo( FPlane( 0.f,-1.f, 0.f,0.1-Box.Min.Y), INDEX_NONE ) \
		||	!ClipTo( FPlane( 0.f,+1.f, 0.f,Box.Max.Y-0.1), INDEX_NONE ) ) \
			goto NoBlock; \
	\
	for( i=0; i<NumHulls; i++ ) \
	{ \
		for( int j=0; j<i; j++ ) \
		{ \
			INT Or2 = Flags[i] | Flags[j]; \
			CONVOLVE_EDGE(1,0,0,CV_XM|CV_XP); \
			CONVOLVE_EDGE(0,1,0,CV_YM|CV_YP); \
			CONVOLVE_EDGE(0,0,1,CV_ZM|CV_ZP); \
		} \
	} \
	unguardSlow; \
}

/*-----------------------------------------------------------------------------
	Points.
-----------------------------------------------------------------------------*/

//
// A box that isn't moving; if it overlaps, it is pushed out the nearest way.
//
struct FBoxPointCheckInfo : public FBoxCheckInfo
{
	// Variables.
	const FVector		Point;
	FLOAT				BestDist;

	// Constructor.
	FBoxPointCheckInfo
	(
		FCheckResult		&InHit,
		UModel				&InModel,
		AActor*				InOwner,
		FVector				InPoint,
		FVector				InExtent,
		FLOAT 				InExtraFlags
	)
	:	FBoxCheckInfo	    (InHit, InModel, InOwner, InExtent, InExtraFlags)
	,	Point				(InPoint)
	,	BestDist			(100000)
	{}

	// Functions.
	UBOOL ClipTo( const FPlane& Hull, INT Item )
	{
		FLOAT Push = FBoxPushOut( Hull, Extent );
		FLOAT Dist = Hull.PlaneDot( Point );
		if( Dist>0 && Dist<BestDist && Dist<Push )
		{
			BestDist      = Dist;
			Hit.Location  = Point + 1.02f * Hull * (Push - Dist);
			Hit.Normal    = Hull;
			Hit.Actor     = Owner;
			Hit.Primitive = &Model;
			Hit.Item      = Item;
			Hit.Time      = 0.f;
		}
		return Dist < Push;
	}
	UBOOL BoxPointCheck( INT iParent, INT iNode, UBOOL Outside )
	{
		UBOOL Result = 1;
		while( iNode != INDEX_NONE )
		{
			const  FBspNode& Node = Model.Nodes( iNode );
			FPlane Plane          = Owner ? Node.Plane.TransformPlaneByOrtho(Coords) : Node.Plane;
			FLOAT  PushOut        = FBoxPushOut   ( Plane, Extent * 1.1f );
			FLOAT  Dist           = Plane.PlaneDot( Point );

			// In front, perhaps.
			if( Dist > -PushOut )
				if( !BoxPointCheck( iNode, Node.iFront, Outside || Node.IsCsg(ExtraFlags) ) )
					Result = 0;

			// And behind.
			iParent = iNode;
			iNode   = Node.iBack;
			Outside = Outside && !Node.IsCsg(ExtraFlags);
			if( Dist > PushOut )
				goto NoBlock;
		}
		if( !Outside && Model.Nodes(iParent).iCollisionBound!=INDEX_NONE )
		{
			SetupHulls(Model.Nodes(iParent));
			CLIP_COLLISION_PRIMITIVE;
			Result = 0;
		}
		NoBlock:;
		return Result;
	}
};

UBOOL UModel::PointCheck
(
	FCheckResult&	Hit,
	AActor*			Owner,
	FVector			Location,
	FVector			Extent,
	DWORD           ExtraNodeFlags
)
{
	guard(UModel::PointCheck);
	Hit.Normal    = FVector(0,0,0);
	Hit.Location  = Location;
	Hit.Primitive = this;
	Hit.Actor     = Owner;
	Hit.Time      = 0.f;
	UBOOL Outside = RootOutside;
	if( Nodes.Num() )
	{
		if( Extent != FVector(0,0,0) )
		{
			FBoxPointCheckInfo Check( Hit, *this, Owner, Location, Extent, ExtraNodeFlags );
			Outside = Check.BoxPointCheck( 0, 0, Outside );
			check(Hit.Actor==Owner);
		}
		else
		{
			// A point: just go down to its leaf.
			INT iPrevNode = INDEX_NONE, iNode=0;
			UBOOL IsFront=0;
			FCoords Coords = Owner ? Owner->ToWorld() : GMath.UnitCoords;
			do
			{
				iPrevNode = iNode;
				const FBspNode& Node = Nodes(iNode);
				IsFront = Node.Plane.TransformPlaneByOrtho(Coords).PlaneDot(Location) > 0.0;
				Outside = Node.ChildOutside( IsFront, Outside );
				iNode   = Node.iChild[IsFront];
			} while( iNode != INDEX_NONE );
			Hit.Item = iPrevNode*2 + IsFront;
		}
	}
	return Outside;
	unguard;
}

/*-----------------------------------------------------------------------------
	A quick yes or no for lines.
-----------------------------------------------------------------------------*/

FBspNode* GLineCheckNodes;

// Returns whether a line stays outside.
static BYTE LineCheckInner( INT iNode, FVector End, FVector Start, BYTE Outside )
{
	while( iNode != INDEX_NONE )
	{
		const FBspNode&	Node = GLineCheckNodes[iNode];
		FLOAT Dist1	         = Node.Plane.PlaneDot(Start);
		FLOAT Dist2	         = Node.Plane.PlaneDot(End  );
		BYTE  NotCsg         = Node.NodeFlags & NF_NotCsg;
		INT   G1             = *(INT*)&Dist1 >= 0;
		INT   G2             = *(INT*)&Dist2 >= 0;
		if( G1!=G2 )
		{
			FVector Middle;
			FLOAT Alpha = Dist1/(Dist1-Dist2);
			Middle.X    = Start.X + (End.X-Start.X) * Alpha;
			Middle.Y    = Start.Y + (End.Y-Start.Y) * Alpha;
			Middle.Z    = Start.Z + (End.Z-Start.Z) * Alpha;
			if( !LineCheckInner(Node.iChild[G2],Middle,End,G2^((G2^Outside) & NotCsg)) )
				return 0;
			End = Middle;
		}
		Outside = G1^((G1^Outside)&NotCsg);
		iNode   = Node.iChild[G1];
	}
	return Outside;
}

BYTE UModel::FastLineCheck( FVector End, FVector Start )
{
	guard(UModel::FastLineCheck);
	GLineCheckNodes = &Nodes(0);
	return Nodes.Num() ? LineCheckInner(0,End,Start,RootOutside) : RootOutside;
	unguard;
}

/*-----------------------------------------------------------------------------
	Lines.
-----------------------------------------------------------------------------*/

UBOOL GOutOfCorner;

// Finds where a line enters a solid leaf; returns 0 if it does.
UBOOL LineCheck
(
	FCheckResult&	Hit,
	UModel&			Model,
	const FCoords*	Coords,
	INT  			iHit,
	INT				iNode,
	FVector			End,
	FVector			Start,
	UBOOL			Outside,
	DWORD			InNodeFlags
)
{
	guardSlow(LineCheck);
	while( iNode != INDEX_NONE )
	{
		const FBspNode*	Node = &Model.Nodes(iNode);
		FLOAT Dist1	= Coords ? Node->Plane.TransformPlaneByOrtho(*Coords).PlaneDot(Start) : Node->Plane.PlaneDot(Start);
		FLOAT Dist2	= Coords ? Node->Plane.TransformPlaneByOrtho(*Coords).PlaneDot(End)   : Node->Plane.PlaneDot(End);
		if( Dist1>-0.001 && Dist2>-0.001 )
		{
			// All in front.
			Outside |= Node->IsCsg(InNodeFlags & ~NF_BrightCorners);
			iNode    = Node->iFront;
		}
		else if( Dist1<0.001 && Dist2<0.001 )
		{
			// All behind.
			Outside &= !Node->IsCsg(InNodeFlags & ~NF_BrightCorners);
			iNode    = Node->iBack;
		}
		else
		{
			// Both: the near part, then the far part.
			FVector Middle     = Start + (Start-End) * (Dist1/(Dist2-Dist1));
			INT     FrontFirst = Dist1>0.0;
			if( !LineCheck( Hit, Model, Coords, iHit, Node->iChild[FrontFirst], Middle, Start, Node->ChildOutside(FrontFirst,Outside,InNodeFlags), InNodeFlags ) )
				return 0;
			Outside = Node->ChildOutside( 1-FrontFirst, Outside, InNodeFlags );
			iHit    = iNode;
			iNode   = Node->iChild[1-FrontFirst];
			Start   = Middle;
		}
	}
	if( !Outside )
	{
		// A line may start in a corner, if it asks to.
		if( GOutOfCorner || !(InNodeFlags&NF_BrightCorners) )
		{
			Hit.Location  = Start;
			Hit.Normal    = Model.Nodes(iHit).Plane;
			Hit.Primitive = &Model;
			Hit.Item      = iHit;
		}
		else Outside=1;
	}
	else GOutOfCorner=1;
	return Outside;
	unguardSlow;
}

//
// A box that moves along a line.
//
struct FBoxLineCheckInfo : public FBoxCheckInfo
{
	// Variables.
	const FVector		End;
	const FVector		Start;
	FVector				Vector;
	FLOAT				Dist;
	UBOOL				DidHit;
	INT					LocalItem;

	// Constructor.
	FBoxLineCheckInfo
	(
		FCheckResult&	Hit,
		UModel&			InModel,
		AActor*			InOwner,
		FVector			InEnd,
		FVector			InStart,
		FVector			InExtent,
		DWORD			InExtraFlags
	)
	:	FBoxCheckInfo	(Hit, InModel, InOwner, InExtent, InExtraFlags)
	,	End				(InEnd)
	,	Start			(InStart)
	,	Vector			(InEnd-InStart)
	,	Dist			(Vector.Size())
	,	DidHit			(0)
	{}

	// Functions.
	UBOOL ClipTo( const FPlane& Hull, INT Item )
	{
		guardSlow(ClipTo);
		FLOAT PushOut = FBoxPushOut( Hull, Extent );
		FLOAT D0      = Hull.PlaneDot(Start);
		FLOAT D1      = Hull.PlaneDot(End);
		FLOAT AdjD0 = D0-PushOut;
		if( D0>D1 && AdjD0>=-PushOut && AdjD0<0 )
			AdjD0 = 0.f;
		FLOAT T = (AdjD0)/(D0-D1);
		if     ( (D0-D1) < -0.00001       )	{ if( T < T1 ) { T1 = T; }                  }
		else if( (D0-D1) > +0.00001       ) { if( T > T0 ) { T0 = T; LocalHit = Hull; if( Item!=INDEX_NONE ) LocalItem = Item; } }
		else if( D0>PushOut && D1>PushOut ) { return 0;                                 }
		return T0 < T1;
		unguardSlow;
	}
	void BoxLineCheck( INT iParent, INT iNode, UBOOL IsFront, UBOOL Outside )
	{
		guardSlow(BoxLineCheck);
		while( iNode != INDEX_NONE )
		{
			const FBspNode& Node       = Model.Nodes(iNode);
			FPlane          Plane      = Owner ? Node.Plane.TransformPlaneByOrtho(Coords) : Node.Plane;
			FLOAT           D0         = Plane.PlaneDot(Start);
			FLOAT           D1         = Plane.PlaneDot(End);
			FLOAT           PushOut    = FBoxPushOut( Plane, Extent * 1.1f );
			UBOOL           Use[2]     = {D0<=PushOut || D1<=PushOut, D0>=-PushOut || D1>=-PushOut};
			UBOOL           FrontFirst = D0 >= D1;

			// The near side, then the far side.
			if( Use[FrontFirst] )
				BoxLineCheck( iNode, Node.iChild[FrontFirst], FrontFirst, Node.ChildOutside(FrontFirst, Outside) );
			if( !Use[1-FrontFirst] )
				return;
			iParent = iNode;
			iNode   = Node.iChild[ 1-FrontFirst ];
			Outside = Node.ChildOutside( 1-FrontFirst, Outside );
			IsFront = !FrontFirst;
		}
		const FBspNode& Parent = Model.Nodes(iParent);
		if( Outside==0 && Parent.iCollisionBound!=INDEX_NONE )
		{
			SetupHulls(Parent);
			T0       = -1.f;
			T1       = Hit.Time;
			LocalHit = FVector(0,0,0);
			LocalItem = INDEX_NONE;
			CLIP_COLLISION_PRIMITIVE;
			if( T0>-1.0 && T0<T1 && T1>0.0 )
			{
				Hit.Time	  = T0;
				Hit.Normal	  = LocalHit;
				Hit.Actor     = Owner;
				Hit.Primitive = &Model;
				if( LocalItem>=0 )
					Hit.Item  = LocalItem;
				else if( Hit.Item==INDEX_NONE )
					Hit.Item  = iParent;
				DidHit        = 1;
			}
			NoBlock:;
		}
		unguardSlow;
	}
};

UBOOL UModel::LineCheck
(
	FCheckResult&	Hit,
	AActor*			Owner,
	FVector			End,
	FVector			Start,
	FVector			Extent,
	DWORD           ExtraNodeFlags
)
{
	guard(UModel::LineCheck);
	if( Nodes.Num() )
	{
		if( Extent == FVector(0,0,0) )
		{
			GOutOfCorner = 0;
			UBOOL Outside = 0;
			if( Owner )
			{
				FCoords C = Owner->ToWorld();
				Outside = ::LineCheck( Hit, *this, &C, 0, 0, End, Start, RootOutside, ExtraNodeFlags );
			}
			else Outside = ::LineCheck( Hit, *this, NULL, 0, 0, End, Start, RootOutside, ExtraNodeFlags );
			if( !Outside )
			{
				FVector V       = End-Start;
				Hit.Time        = ((Hit.Location-Start)|V)/(V|V);
				Hit.Time		= Clamp( Hit.Time - 0.5f / V.Size(), 0.f, 1.f );
				Hit.Location	= Start + V * Hit.Time;
				Hit.Actor		= Owner;
				if( Owner )
					Hit.Normal = Hit.Normal.TransformVectorBy(Owner->ToWorld());
				else if( (-V|Hit.Normal) < 0.f )
					Hit.Normal = -Hit.Normal;
			}
			return Outside;
		}
		else
		{
			// Stop a little short.
			Hit.Time = 2.f;
			Hit.Item = INDEX_NONE;
			FBoxLineCheckInfo Trace( Hit, *this, Owner, End, Start, Extent, ExtraNodeFlags );
			Trace.BoxLineCheck( 0, 0, 0, RootOutside );
			if( Trace.DidHit )
			{
				Hit.Time      = Clamp( Hit.Time - 0.1f/Trace.Dist, 0.f, 1.f );
				Hit.Location  = Start + (End-Start) * Hit.Time;
				return Hit.Time==1.0;
			}
			else return 1;
		}
	}
	else return RootOutside;
	unguard;
}

/*-----------------------------------------------------------------------------
	Regions.
-----------------------------------------------------------------------------*/

FPointRegion UModel::PointRegion( AZoneInfo* Zone, FVector Location ) const
{
	guard(UModel::PointRegion);
	check(Zone!=NULL);
	FPointRegion Result( Zone, INDEX_NONE, 0 );
	if( Nodes.Num() )
	{
		UBOOL Outside=RootOutside, IsFront=0;
		INT iNode=0, iParent=0;
		while( iNode != INDEX_NONE )
		{
			const FBspNode& Node = Nodes(iNode);
			IsFront = Node.Plane.PlaneDot(Location) >= 0.0;
			Outside = Node.ChildOutside(IsFront,Outside);
			iParent = iNode;
			iNode   = Node.iChild[IsFront];
		}
		Result.iLeaf      = Nodes(iParent).iLeaf[IsFront];
		Result.ZoneNumber = NumZones ? Nodes(iParent).iZone[IsFront] : 0;
		Result.Zone       = Zones[Result.ZoneNumber].ZoneActor ? Zones[Result.ZoneNumber].ZoneActor : Zone;
	}
	return Result;
	unguard;
}

/*-----------------------------------------------------------------------------
	The nearest vertex.
-----------------------------------------------------------------------------*/

static FLOAT FindNearestVertex
(
	const UModel	&Model,
	const FVector	&SourcePoint,
	FVector			&DestPoint,
	FLOAT			MinRadius,
	INT				iNode,
	INT				&pVertex
)
{
	FLOAT ResultRadius = -1.f;
	while( iNode != INDEX_NONE )
	{
		const FBspNode	*Node	= &Model.Nodes(iNode);
		INT			    iBack   = Node->iBack;
		FLOAT PlaneDist = Node->Plane.PlaneDot( SourcePoint );
		if( PlaneDist>=-MinRadius && Node->iFront!=INDEX_NONE )
		{
			FLOAT TempRadius = FindNearestVertex( Model, SourcePoint, DestPoint, MinRadius, Node->iFront, pVertex );
			if( TempRadius >= 0.0 ) {ResultRadius = TempRadius; MinRadius = TempRadius;}
		}
		if( PlaneDist>-MinRadius && PlaneDist<=MinRadius )
		{
			// The polygons in this plane: their base points and vertices.
			while( iNode != INDEX_NONE )
			{
				Node                    = &Model.Nodes	(iNode);
				const FBspSurf* Surf    = &Model.Surfs	(Node->iSurf);
				const FVector *Base	    = &Model.Points	(Surf->pBase);
				FLOAT TempRadiusSquared	= FDistSquared( SourcePoint, *Base );
				if( TempRadiusSquared < Square(MinRadius) )
				{
					pVertex = Surf->pBase;
					ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
					DestPoint = *Base;
				}
				const FVert* VertPool = &Model.Verts(Node->iVertPool);
				for( BYTE B=0; B<Node->NumVertices; B++ )
				{
					const FVector *Vertex   = &Model.Points(VertPool->pVertex);
					FLOAT TempRadiusSquared = FDistSquared( SourcePoint, *Vertex );
					if( TempRadiusSquared < Square(MinRadius) )
					{
						pVertex      = VertPool->pVertex;
						ResultRadius = MinRadius = appSqrt(TempRadiusSquared);
						DestPoint    = *Vertex;
					}
					VertPool++;
				}
				iNode = Node->iPlane;
			}
		}
		if( PlaneDist > MinRadius )
			break;
		iNode = iBack;
	}
	return ResultRadius;
}

FLOAT UModel::FindNearestVertex
(
	const FVector	&SourcePoint,
	FVector			&DestPoint,
	FLOAT			MinRadius,
	INT				&pVertex
) const
{
	guard(UModel::FindNearestVertex);
	return Nodes.Num() ? ::FindNearestVertex( *this,SourcePoint,DestPoint,MinRadius,0,pVertex ) : -1.0;
	unguard;
}

/*-----------------------------------------------------------------------------
	Sphere filter.
-----------------------------------------------------------------------------*/

// Marks the nodes whose plane a sphere is entirely in front of or behind.
void PrecomputeSphereFilter( UModel& Model, INT iNode, const FPlane& Sphere )
{
	do
	{
		FBspNode* Node   = &Model.Nodes( iNode );
		Node->NodeFlags &= ~(NF_IsFront | NF_IsBack);
		FLOAT Dist       = Node->Plane.PlaneDot( Sphere );
		if( Dist < -Sphere.W )
		{
			Node->NodeFlags |= NF_IsBack;
			iNode = Node->iBack;
		}
		else
		{
			if( Dist > Sphere.W )
				Node->NodeFlags |= NF_IsFront;
			else if( Node->iBack != INDEX_NONE )
				PrecomputeSphereFilter( Model, Node->iBack, Sphere );
			iNode = Node->iFront;
		}
	}
	while( iNode != INDEX_NONE );
}

void UModel::PrecomputeSphereFilter( const FPlane& Sphere )
{
	guard(UModel::PrecomputeSphereFilter);
	if( Nodes.Num() )
		::PrecomputeSphereFilter( *this, 0, Sphere );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
