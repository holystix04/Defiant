/*=============================================================================
	UnDynBsp.cpp: Moving brushes, whose polygons live in the level's BSP as
	long as they stay where they are.
=============================================================================*/

#include "EnginePrivate.h"


/*-----------------------------------------------------------------------------
	ABrush.
-----------------------------------------------------------------------------*/

void ABrush::InitPosRotScale()
{
	guard(ABrush::InitPosRotScale);
	check(Brush);
	MainScale = GMath.UnitScale;
	PostScale = GMath.UnitScale;
	Location  = FVector(0,0,0);
	Rotation  = FRotator(0,0,0);
	PrePivot  = FVector(0,0,0);
	unguard;
}

void ABrush::PostLoad()
{
	guard(ABrush::PostLoad);
	Super::PostLoad();
	unguard;
}
IMPLEMENT_CLASS(ABrush);

/*-----------------------------------------------------------------------------
	FMovingBrushTracker.
-----------------------------------------------------------------------------*/

//
// The mover a BSP node belongs to, and the node's parent.
//
struct FActorIndex
{
	AMover* Actor;
	INT Index;
	FActorIndex( AMover* InActor=NULL, INT InIndex=0 )
	: Actor(InActor), Index(InIndex)
	{}
	operator UBOOL()
	{
		return Actor!=NULL;
	}
};

//
// Keeps the movers' polygons in the level's BSP. Each has its surfaces there
// for good; nodes, vertices and points come and go as the mover moves. They
// are behind the level's own in the model's arrays.
//
class FMovingBrushTracker : public FMovingBrushTrackerBase
{
public:
	// FMovingBrushTrackerBase interface.
	FMovingBrushTracker( ULevel *ThisLevel );
	~FMovingBrushTracker();
	void Flush( AActor *Actor );
	void Update( AActor *Actor );
	void CountBytes( FArchive& Ar );
	UBOOL SurfIsDynamic( INT iSurf );

private:
	// Variables.
	ULevel*				Level;
	FVector				FPolyNormal;
	INT					iNodeRover, iVertRover;
	INT					iFirstRovingPoint;
	INT					iOriginalTopSurf, iOriginalTopVector, iOriginalTopPoint, iOriginalTopNode, iOriginalTopVert;
	AMover*				AddActor;
	INT*				iActorNodePrevLink;
	FActorLink*			GroupActors;

	// Free lists.
	INT					iFreePoints;

	// Arrays.
	TArray<AMover*>		PointOwners;
	TArray<FActorIndex>	NodeMaps;
	TArray<AMover*>		VertPoolOwners;

	// Functions.
	INT NewVertPoolIndex( AMover* Actor, INT NumVerts );
	void FreeVertPoolIndex( DWORD i, INT NumVerts );
	void SetupActorBrush( AMover* Actor );
	void FlushActorBrush( AMover* Actor );
	void ForceGroupFlush( INT iNode );
	void FilterFPoly( INT iAddSurf, INT iNode, INT iCoplanarParent, FPoly *EdPoly, INT Outside );
	void AddPolyFragment( INT iAddSurf, INT iNode, INT iCoplanarParent, INT IsFront, FPoly* EdPoly );
	void AddGroupActor( AActor* InActor )
	{
		if( !InActor->bAssimilated )
		{
			InActor->bAssimilated = 1;
			GroupActors = new(GEngineMem)FActorLink( InActor, GroupActors );
			((AMover*)InActor)->SavedPos = InActor->Location;
			((AMover*)InActor)->SavedRot = InActor->Rotation;
		}
	}
};

/*-----------------------------------------------------------------------------
	Allocation.
-----------------------------------------------------------------------------*/

template <class T, class U> void AllocDbThing( TArray<T>& Result, TArray<U>& Array, INT OriginalNum )
{
	guard(FMovingBrushTracker::AllocDbThing);
	Result.Empty    ( Array.Num() - OriginalNum );
	Result.AddZeroed( Array.Num() - OriginalNum );
	unguard;
}

// Makes room behind what is there.
template <class T> INT ExpandDb( TArray<T>& Array, INT Slack, INT MaxCount )
{
	guard(ExpandDb);
	INT Index = Array.Num();
	INT Add   = Min<INT>(5*Array.Num()/4 + Slack, MaxCount) - Array.Num();
	if( Add > 0 )
		Array.AddZeroed( Add );
	Array.Shrink();
	return Index;
	unguard;
}

// Finds an element without an owner, going round from TopThing.
template <class T> INT NewThing
(
	INT&		TopThing,
	const INT&	NumThings,
	const INT&	MaxThings,
	TArray<T>&	ThingOwners,
	const T&	Actor
)
{
	INT StartThing = TopThing;
	T* ThingOwner = &ThingOwners(TopThing-NumThings);
	while( TopThing < MaxThings )
	{
		if( !*ThingOwner )
		{
			*ThingOwner = Actor;
			return TopThing;
		}
		TopThing++;
		ThingOwner++;
	}
	TopThing = NumThings;
	ThingOwner = &ThingOwners(0);
	while( TopThing < StartThing )
	{
		if( !*ThingOwner )
		{
			*ThingOwner = Actor;
			return TopThing;
		}
		TopThing++;
		ThingOwner++;
	}
	return INDEX_NONE;
}

// Takes an element from the free list, or adds one.
template <class T, class U> INT NewThang
(
	INT&			FirstMaster,
	TArray<T>&		Master,
	TArray<U>&		Helper,
	INT&			FirstLink,
	const U&		HelperValue
)
{
	guard(NewThang);
	check(Master.Num()-FirstMaster==Helper.Num());
	INT Index;
	if( FirstLink!=INDEX_NONE )
	{
		Index = FirstLink;
		FirstLink = *(INT*)&Helper( FirstLink - FirstMaster );
	}
	else
	{
		Index = Master.AddZeroed();
		Helper.AddZeroed();
	}
	Helper( Index - FirstMaster ) = HelperValue;
	return Index;
	unguard;
}

// Puts an element on the free list.
template <class T> void FreeThang
(
	INT				Index,
	INT				FirstMaster,
	TArray<T>&		Helper,
	INT&			FirstLink
)
{
	INT& Ptr  = *(INT*)&Helper( Index - FirstMaster );
	Ptr       = FirstLink;
	FirstLink = Index;
}

/*-----------------------------------------------------------------------------
	Public functions.
-----------------------------------------------------------------------------*/

// Takes a mover out of the BSP.
void FMovingBrushTracker::Flush( AActor* Actor )
{
	guard(FMovingBrushTracker::Flush);
	if( Actor->IsMovingBrush() )
		FlushActorBrush( CastChecked<AMover>(Actor) );
	unguard;
}

// Puts a mover that has moved, or all of them, into the BSP again, along with
// those whose nodes are below its own.
void FMovingBrushTracker::Update( AActor* InActor )
{
	guard(FMovingBrushTracker::Update);
	AMover* Actor = Cast<AMover>( InActor );
	FMemMark DynMark(GEngineMem);
	GroupActors = NULL;
	if( Actor==NULL )
	{
		for( INT iActor=0; iActor<Level->Actors.Num(); iActor++ )
			if( Level->Actors(iActor) && Level->Actors(iActor)->IsMovingBrush() )
				AddGroupActor( Level->Actors(iActor) );
	}
	else if( Actor->SavedPos!=Actor->Location || Actor->SavedRot!=Actor->Rotation )
	{
		AddGroupActor( Actor );
	}

	// Find the others that have to go.
	FActorLink* Link;
	for( Link=GroupActors; Link; Link=Link->Next )
	{
		INT iNode = ((AMover*)Link->Actor)->Brush->MoverLink;
		while( iNode != INDEX_NONE )
		{
			FBspNode* Node = &Level->Model->Nodes(iNode);
			ForceGroupFlush( iNode );
			iNode = Node->iRenderBound;
		}
	}

	// Take them all out.
	for( Link=GroupActors; Link; Link=Link->Next )
		FlushActorBrush( (AMover*)Link->Actor );

	// Put them back.
	for( Link=GroupActors; Link; Link=Link->Next )
	{
		FMemMark Mark(GMem);
		AMover* Actor = (AMover*)Link->Actor;
		Actor->bAssimilated = 0;
		AddActor           = Actor;
		UModel* Brush      = Actor->Brush;

		// Its polygons where they are now, and a sphere around them.
		FModelCoords Coords;
		FLOAT Orientation = ((ABrush*)Actor)->BuildCoords(&Coords,NULL);
		INT Total=0;
		INT i;
		for( i=0; i<Brush->Polys->Element.Num(); i++ )
			Total += Brush->Polys->Element(i).NumVertices;
		FPoly* TransformedPolys = new( GMem, Brush->Polys->Element.Num() )FPoly;
		FVector* Points = new( GMem, Total )FVector;
		INT Count=0;
		for( i=0; i<Brush->Polys->Element.Num(); i++ )
		{
			TransformedPolys[i] = Brush->Polys->Element(i);
			TransformedPolys[i].Transform( Coords, ((ABrush*)Actor)->PrePivot, Actor->Location, Orientation );
			for( INT j=0; j<TransformedPolys[i].NumVertices; j++ )
				Points[Count++] = TransformedPolys[i].Vertex[j];
		}
		FSphere Sphere( Points, Count );
		Level->Model->PrecomputeSphereFilter( Sphere );

		// Set up the surfaces, and filter the polygons through the BSP.
		iActorNodePrevLink = &Actor->Brush->MoverLink;
		for( i=0; i<Brush->Polys->Element.Num(); i++ )
		{
			FPoly* Poly                            = &TransformedPolys[i];
			INT iSurf                              = Poly->iLink;
			FBspSurf* Surf                         = &Level->Model->Surfs(iSurf);
			FPolyNormal                            = Poly->Normal;
			Level->Model->Points (Surf->pBase    ) = Poly->Base;
			Level->Model->Vectors(Surf->vNormal  ) = Poly->Normal;
			Level->Model->Vectors(Surf->vTextureU) = Poly->TextureU;
			Level->Model->Vectors(Surf->vTextureV) = Poly->TextureV;
			if( Level->Model->Nodes.Num() > 0 )
				FilterFPoly( iSurf, 0, INDEX_NONE, Poly, 1 );
		}
		*iActorNodePrevLink = INDEX_NONE;

		// The new nodes aren't new any more.
		INT iNode = Brush->MoverLink;
		while( iNode != INDEX_NONE )
		{
			FBspNode* Node   = &Level->Model->Nodes(iNode);
			check(NodeMaps(iNode-iOriginalTopNode).Actor==Actor);
			Node->NodeFlags &= ~NF_IsNew;
			iNode            = Node->iRenderBound;
		}
		Mark.Pop();
	}
	DynMark.Pop();
	unguard;
}

UBOOL FMovingBrushTracker::SurfIsDynamic( INT iSurf )
{
	return iSurf>=iOriginalTopSurf;
}

/*-----------------------------------------------------------------------------
	Init and exit.
-----------------------------------------------------------------------------*/

FMovingBrushTracker::FMovingBrushTracker( ULevel* ThisLevel )
{
	guard(FMovingBrushTracker::FMovingBrushTracker);
	Level				= ThisLevel;
	iOriginalTopSurf    = Level->Model->Surfs  .Num();
	iOriginalTopVector	= Level->Model->Vectors.Num();
	iOriginalTopPoint   = Level->Model->Points .Num();
	iOriginalTopNode	= Level->Model->Nodes  .Num();
	iOriginalTopVert	= Level->Model->Verts  .Num();
	iFreePoints			= INDEX_NONE;

	for( INT i=0; i<Level->Actors.Num(); i++ )
		if( Level->Actors(i) && Level->Actors(i)->IsMovingBrush() )
			SetupActorBrush( CastChecked<AMover>(Level->Actors(i)) );
	iFirstRovingPoint   = Level->Model->Points.Num();

	Level->Model->Vectors.Shrink();
	Level->Model->Surfs.Shrink();
	iNodeRover		       = ExpandDb( Level->Model->Nodes, 512, MAX_NODES );
	iVertRover		       = ExpandDb( Level->Model->Verts, 512, MAXINT    );
	AllocDbThing( NodeMaps, Level->Model->Nodes,  iOriginalTopNode );
	VertPoolOwners.Empty    ( Level->Model->Verts.Num() - iOriginalTopVert );
	VertPoolOwners.AddZeroed( Level->Model->Verts.Num() - iOriginalTopVert );

	Update( NULL );
	debugf( NAME_Init, TEXT("Initialized moving brush tracker for %s"), Level->GetFullName() );
	unguard;
}

FMovingBrushTracker::~FMovingBrushTracker()
{
	guard(FMovingBrushTracker::~FMovingBrushTracker);
	Level->Model->Surfs  .Remove( iOriginalTopSurf,   Level->Model->Surfs  .Num() - iOriginalTopSurf );
	Level->Model->Points .Remove( iOriginalTopPoint,  Level->Model->Points .Num() - iOriginalTopPoint  );
	Level->Model->Vectors.Remove( iOriginalTopVector, Level->Model->Vectors.Num() - iOriginalTopVector );
	Level->Model->Nodes  .Remove( iOriginalTopNode,   Level->Model->Nodes  .Num() - iOriginalTopNode   );
	Level->Model->Verts  .Remove( iOriginalTopVert,   Level->Model->Verts  .Num() - iOriginalTopVert   );
	for( INT i=0,Num=Level->Model->Nodes.Num(); i<Num; i++ )
	{
		FBspNode& Node = Level->Model->Nodes(i);
		if( Node.iFront >= Num ) Node.iFront = INDEX_NONE;
		if( Node.iBack  >= Num ) Node.iBack  = INDEX_NONE;
		if( Node.iPlane >= Num ) Node.iPlane = INDEX_NONE;
	}
	debugf( NAME_Init, TEXT("Shut down moving brush tracker for %s"), Level->GetFullName() );
	unguard;
}

void FMovingBrushTracker::CountBytes( FArchive& Ar )
{
	guard(FMovingBrushTracker::CountBytes);
	NodeMaps		.CountBytes( Ar );
	VertPoolOwners	.CountBytes( Ar );
	PointOwners		.CountBytes( Ar );
	unguard;
}

/*-----------------------------------------------------------------------------
	Vertex pools.
-----------------------------------------------------------------------------*/

// Finds NumVerts unowned vertices in a row.
inline INT FMovingBrushTracker::NewVertPoolIndex( AMover* Actor, INT NumVerts )
{
	guardSlow(FMovingBrushTracker::NewVertPoolIndex);
	INT		iStart		= iVertRover;
	INT		NumFree		= 0;
	INT     OwnerIndex  = iVertRover - iOriginalTopVert;
	while( iVertRover+NumVerts < Level->Model->Verts.Num() )
	{
		if( VertPoolOwners(OwnerIndex)==NULL )
		{
			if( ++NumFree >= NumVerts )
			{
				while( NumFree-- > 0 )
					VertPoolOwners(OwnerIndex--) = Actor;
				return iVertRover + 1 - NumVerts;
			}
		}
		else NumFree=0;
		iVertRover++;
		OwnerIndex++;
	}
	iVertRover		= iOriginalTopVert;
	NumFree			= 0;
	OwnerIndex      = 0;
	while( iVertRover+NumVerts < iStart )
	{
		if( VertPoolOwners(OwnerIndex) == NULL )
		{
			if( ++NumFree >= NumVerts )
			{
				while( NumFree-- > 0 )
					VertPoolOwners(OwnerIndex--) = Actor;
				return iVertRover + 1 - NumVerts;
			}
		}
		else NumFree=0;
		iVertRover++;
		OwnerIndex++;
	}
	return INDEX_NONE;
	unguardSlow;
}

inline void FMovingBrushTracker::FreeVertPoolIndex( DWORD i, INT NumVerts )
{
	for( INT j=0; j<NumVerts; j++ )
		VertPoolOwners(j+i-iOriginalTopVert) = NULL;
}

/*-----------------------------------------------------------------------------
	What a mover keeps for good.
-----------------------------------------------------------------------------*/

void FMovingBrushTracker::SetupActorBrush( AMover* Actor )
{
	guard(FMovingBrushTracker::SetupActorBrush);
	check(Actor);
	check(Actor->IsMovingBrush());
	UModel* Brush       = Actor->Brush;
	Brush->MoverLink    = INDEX_NONE;
	Actor->SavedPos     = FVector(-1,-1,-1);
	Actor->SavedRot     = FRotator(123,456,789);
	Actor->bAssimilated = 0;
	for( INT i=0; i<Brush->Polys->Element.Num(); i++ )
	{
		FPoly* Poly               = &Brush->Polys->Element(i);
		INT iSurf                 = Level->Model->Surfs.AddZeroed();
		FBspSurf* Surf            = &Level->Model->Surfs(iSurf);
		Surf->vNormal             = Level->Model->Vectors.AddZeroed();
		Surf->vTextureU           = Level->Model->Vectors.AddZeroed();
		Surf->vTextureV           = Level->Model->Vectors.AddZeroed();
		Surf->pBase               = Level->Model->Points .AddZeroed();
		Surf->iLightMap           = Poly->iBrushPoly;
		Surf->Texture  		      = Poly->Texture;
		Surf->PanU 		 	      = Poly->PanU;
		Surf->PanV 		 	      = Poly->PanV;
		Surf->iBrushPoly	      = i;
		Surf->Actor			      = Actor;
		Surf->PolyFlags 	      = Poly->PolyFlags & ~PF_NoAddToBSP;
		if( Actor->bSpecialLit )
			Surf->PolyFlags      |= PF_SpecialLit;
		Poly->iLink               = iSurf;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Filtering polygons through the BSP.
-----------------------------------------------------------------------------*/

// Adds a node for a piece that has reached a leaf.
void FMovingBrushTracker::AddPolyFragment
(
	INT		iAddSurf,
	INT		iParent,
	INT		iCoplanarParent,
	INT		IsFront,
	FPoly*	EdPoly
)
{
	guard(FMovingBrushTracker::AddPolyFragment);
	INT iFirstParent = iParent;
	INT ZoneFront = IsFront;

	// A coplanar piece goes to the end of the plane's list.
	INT Different=0;
	if( iCoplanarParent != INDEX_NONE )
	{
		Different = iParent!=iCoplanarParent;
		iParent   = iCoplanarParent;
		IsFront   = 2;
		FBspNode* Parent = &Level->Model->Nodes(iParent);
		while( Parent->iPlane != INDEX_NONE )
		{
			iParent = Parent->iPlane;
			Parent = &Level->Model->Nodes(iParent);
		}
	}

	// The node.
	INT iNode = NewThing( iNodeRover, iOriginalTopNode, Level->Model->Nodes.Num(), NodeMaps, FActorIndex(AddActor,iParent) );
	if( iNode == INDEX_NONE )
	{
		return;
	}
	FBspNode* Node        = &Level->Model->Nodes(iNode);
	FBspNode* Parent      = &Level->Model->Nodes(iParent);
	FBspNode* FirstParent = &Level->Model->Nodes(iFirstParent);
	Node->iSurf       	  = iAddSurf;
	Node->iCollisionBound = INDEX_NONE;
	Node->iRenderBound    = INDEX_NONE;
	Node->ZoneMask		  = Parent->ZoneMask;
	Node->NumVertices	  = EdPoly->NumVertices;
	Node->iFront		  = INDEX_NONE;
	Node->iBack			  = INDEX_NONE;
	Node->iPlane		  = INDEX_NONE;
	Node->Plane			  = FPlane( EdPoly->Base, EdPoly->Normal );
	Node->NodeFlags   	  = NF_IsNew;
	if( EdPoly->PolyFlags & PF_NotSolid              ) Node->NodeFlags |= NF_NotCsg;
	if( EdPoly->PolyFlags & (PF_Invisible|PF_Portal) ) Node->NodeFlags |= NF_NotVisBlocking;
	if( EdPoly->PolyFlags & PF_Masked                ) Node->NodeFlags |= NF_ShootThrough;

	// Its leaves and zones.
	if( iCoplanarParent==INDEX_NONE || Different )
	{
		Node->iZone[0] = Node->iZone[1]	= FirstParent->iZone[ZoneFront];
		Node->iLeaf[0] = Node->iLeaf[1]	= FirstParent->iLeaf[ZoneFront];
	}
	else
	{
		INT IsFlipped  = (Node->Plane|Parent->Plane)<0.0;
		Node->iZone[0] = Parent->iZone[IsFlipped  ]; Node->iLeaf[0] = Parent->iLeaf[IsFlipped  ];
		Node->iZone[1] = Parent->iZone[1-IsFlipped]; Node->iLeaf[1] = Parent->iLeaf[1-IsFlipped];
	}
	FirstParent->ZoneMask |= ((QWORD)1 << Node->iZone[0]) | ((QWORD)1 << Node->iZone[1]);

	// Its vertices.
	INT iVertPool = Node->iVertPool = NewVertPoolIndex(AddActor,EdPoly->NumVertices);
	if( iVertPool==INDEX_NONE )
	{
		NodeMaps( iNode-iOriginalTopNode ) = FActorIndex();
		return;
	}
	FVert* VertPool = &Level->Model->Verts( iVertPool );
	for( INT i=0; i<EdPoly->NumVertices; i++ )
	{
		INT pVertex = NewThang( iFirstRovingPoint, Level->Model->Points, PointOwners, iFreePoints, AddActor );
		if( pVertex==INDEX_NONE )
		{
			while( --i >= 0 )
				FreeThang( (--VertPool)->pVertex, iFirstRovingPoint, PointOwners, iFreePoints );
			NodeMaps( iNode-iOriginalTopNode ) = FActorIndex();
			return;
		}
		VertPool->iSide		          = INDEX_NONE;
		VertPool->pVertex	          = pVertex;
		Level->Model->Points(pVertex) = EdPoly->Vertex[i];
		VertPool++;
	}

	// Link it.
	Parent->iChild[IsFront] = iNode;
	*iActorNodePrevLink     = iNode;
	iActorNodePrevLink      = &Node->iRenderBound;
	unguard;
}

// Filters a polygon down from a node.
void FMovingBrushTracker::FilterFPoly
(
	INT		iAddSurf,
	INT		iNode,
	INT		iCoplanarParent,
	FPoly*	EdPoly,
	INT		Outside
)
{
	FPoly* TempFrontEdPoly = new(GMem)FPoly;
	FPoly* TempBackEdPoly  = new(GMem)FPoly;
FilterLoop:
	FBspNode* Node = &Level->Model->Nodes(iNode);
	if( EdPoly->NumVertices >= FPoly::VERTEX_THRESHOLD )
	{
		// Too many vertices to split by a plane.
		TempFrontEdPoly = new(GMem)FPoly;
		EdPoly->SplitInHalf( TempFrontEdPoly );
		FilterFPoly( iAddSurf, iNode, iCoplanarParent, TempFrontEdPoly, Outside );
	}
	INT SplitResult
	=	(Node->NodeFlags & NF_IsFront) ? SP_Front
	:	(Node->NodeFlags & NF_IsBack)  ? SP_Back
	:	EdPoly->SplitWithPlaneFast( Node->Plane, TempFrontEdPoly, TempBackEdPoly );
	if( SplitResult == SP_Front )
	{
	Front:
		Outside = Outside || Node->IsCsg();
		if( Node->iFront != INDEX_NONE )
		{
			iNode = Node->iFront;
			goto FilterLoop;
		}
		else if( Outside )
			AddPolyFragment( iAddSurf, iNode, iCoplanarParent, 1, EdPoly );
	}
	else if( SplitResult == SP_Back )
	{
	Back:
		Outside = Outside && !Node->IsCsg();
		if( Node->iBack != INDEX_NONE )
		{
			iNode = Node->iBack;
			goto FilterLoop;
		}
		else if( Outside )
			AddPolyFragment( iAddSurf, iNode, iCoplanarParent, 0, EdPoly );
	}
	else if( SplitResult == SP_Coplanar )
	{
		if( (Node->Plane | FPolyNormal) >= 0.0 )
			iCoplanarParent = iNode;
		goto Front;
	}
	else if( SplitResult == SP_Split )
	{
		if( Node->iFront != INDEX_NONE )
			FilterFPoly( iAddSurf, Node->iFront, iCoplanarParent, TempFrontEdPoly, Outside || Node->IsCsg() );
		else if( Outside || Node->IsCsg() )
			AddPolyFragment( iAddSurf, iNode, iCoplanarParent, 1, TempFrontEdPoly );
		Node            = &Level->Model->Nodes(iNode);
		EdPoly			= TempBackEdPoly;
		TempBackEdPoly	= new(GMem)FPoly;
		goto Back;
	}
}

/*-----------------------------------------------------------------------------
	Taking movers out of the BSP.
-----------------------------------------------------------------------------*/

// Adds the movers with nodes below a node to the group.
void FMovingBrushTracker::ForceGroupFlush( INT iNode )
{
	guard(FMovingBrushTracker::ForceGroupFlush);
	FBspNode& Node = Level->Model->Nodes( iNode );
	if( !(Node.NodeFlags & NF_IsNew) )
	{
		Node.NodeFlags |= NF_IsNew;
		if( Node.iFront!=INDEX_NONE )
			ForceGroupFlush( Node.iFront );
		if( Node.iBack!=INDEX_NONE )
			ForceGroupFlush( Node.iBack );
		if( Node.iPlane!=INDEX_NONE )
			ForceGroupFlush( Node.iPlane );
		AActor* OwnerActor = NodeMaps(iNode-iOriginalTopNode).Actor;
		if( OwnerActor )
			AddGroupActor( OwnerActor );
	}
	unguard;
}

// Frees a mover's nodes and all that belongs to them.
void FMovingBrushTracker::FlushActorBrush( AMover* Actor )
{
	guard(FMovingBrushTracker::FlushActorBrush);
	INT iNode = Actor->Brush->MoverLink;
	while( iNode != INDEX_NONE )
	{
		FBspNode* Node   = &Level->Model->Nodes(iNode);
		INT iParent      = NodeMaps(iNode-iOriginalTopNode).Index;
		FBspNode* Parent = &Level->Model->Nodes(iParent);
		if	   ( Parent->iFront==iNode ) Parent->iFront=INDEX_NONE;
		else if( Parent->iBack ==iNode ) Parent->iBack =INDEX_NONE;
		else if( Parent->iPlane==iNode ) Parent->iPlane=INDEX_NONE;
		FVert* VertPool = &Level->Model->Verts( Node->iVertPool );
		for( DWORD j=0; j<Node->NumVertices; j++ )
			FreeThang( VertPool[j].pVertex, iFirstRovingPoint, PointOwners, iFreePoints );
		FreeVertPoolIndex( Node->iVertPool, Node->NumVertices );
		NodeMaps( iNode-iOriginalTopNode ) = FActorIndex();
		iNode = Node->iRenderBound;
	}
	Actor->Brush->MoverLink = INDEX_NONE;
	unguard;
}

/*-----------------------------------------------------------------------------
	Instantiation.
-----------------------------------------------------------------------------*/

ENGINE_API FMovingBrushTrackerBase* GNewBrushTracker( ULevel* InLevel )
{
	guard(GNewBrushTracker);
	return new(TEXT("FMovingBrushTracker"))FMovingBrushTracker( InLevel );
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
