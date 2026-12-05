/*=============================================================================
	UnMesh.cpp: Vertex animated meshes.
=============================================================================*/

#include "EnginePrivate.h"

// C3DEngine.cpp.
void C3DGetFrame( UMesh* Mesh, AActor* Owner, FCoords& Coords, FVector* Verts, INT Size, UC3DMESHSTATE* State, bool UseLod, INT& LODRequest );

/*-----------------------------------------------------------------------------
	UMesh object implementation.
-----------------------------------------------------------------------------*/

UMesh::UMesh()
{
	guard(UMesh::UMesh);

	// The C3D mesh.
	bC3D			= 0;
	C3DMesh			= NULL;

	// Scaling.
	Scale			= FVector(1.f,1.f,1.f);
	Origin			= FVector(0.f,0.f,0.f);
	RotOrigin		= FRotator(0.f,0.f,0.f);

	// Flags.
	AndFlags		= ~(DWORD)0;
	OrFlags			= 0;

	unguardobj;
}

void UMesh::Serialize( FArchive& Ar )
{
	guard(UMesh::Serialize);
	Super::Serialize(Ar);

	Ar << Verts;
	Ar << Tris;
	Ar << AnimSeqs;
	Ar << Connects << BoundingBox << BoundingSphere << VertLinks << Textures;

	// The C3D mesh.
	Ar << bC3D;
	if( bC3D )
	{
		if( Ar.IsLoading() )
			C3DMesh = new C3DMESH;
		Ar << *C3DMesh;
	}

	Ar << BoundingBoxes << BoundingSpheres;
	Ar << FrameVerts << AnimFrames;
	Ar << AndFlags << OrFlags;
	Ar << Scale << Origin << RotOrigin;
	Ar << CurPoly << CurVertex;
	if( Ar.Ver()==65 )
		{FLOAT F; Ar << F;}
	if( Ar.Ver()>=66 )
		Ar << TextureLOD;

	unguardobj;
}

void UMesh::SetScale( FVector NewScale )
{
	Scale = NewScale;
}
IMPLEMENT_CLASS(UMesh);

/*-----------------------------------------------------------------------------
	UMesh collision interface.
-----------------------------------------------------------------------------*/

//
// The bounds of the owner's mesh in the world.
//
FBox UMesh::GetRenderBoundingBox( const AActor* Owner, UBOOL Exact )
{
	guard(UMesh::GetRenderBoundingBox);
	FBox Bound;

	if( bC3D )
	{
		// The bounds of the pose, with the axes as Unreal's.
		Bound.Min.X = -Owner->C3DOurMeshState->Bounds2.Max.z;
		Bound.Min.Y = -Owner->C3DOurMeshState->Bounds2.Max.x;
		Bound.Min.Z =  Owner->C3DOurMeshState->Bounds2.Min.y;
		Bound.Max.X = -Owner->C3DOurMeshState->Bounds2.Min.z;
		Bound.Max.Y = -Owner->C3DOurMeshState->Bounds2.Min.x;
		Bound.Max.Z =  Owner->C3DOurMeshState->Bounds2.Max.y;

		FLOAT DrawScale = Owner->bParticles ? 1.5 : Owner->DrawScale;
		Bound = FBox( Owner->AxisScale*DrawScale*(Bound.Min - Origin), Owner->AxisScale*DrawScale*(Bound.Max - Origin) ).ExpandBy(1.0);
		FCoords Coords = GMath.UnitCoords / RotOrigin / Owner->PreRotate / Owner->Rotation;
		Coords.Origin  = Owner->Location + Owner->PrePivot;
		return Bound.TransformBy( Coords.Transpose() );
	}
	else
	{
		// Between which frames.
		INT iFrame1 = 0, iFrame2 = 0;
		const FMeshAnimSeq* Seq = GetAnimSeq( Owner->AnimSequence );
		if( Seq && Owner->AnimFrame>=0.0 )
		{
			// What holds both.
			INT iFrame = appFloor((Owner->AnimFrame+1.0) * Seq->NumFrames);
			iFrame1    = Seq->StartFrame + ((iFrame + 0) % Seq->NumFrames);
			iFrame2    = Seq->StartFrame + ((iFrame + 1) % Seq->NumFrames);
			Bound      = BoundingBoxes(iFrame1) + BoundingBoxes(iFrame2);
		}
		else
		{
			// Tweening, perhaps from anywhere.
			Bound = BoundingBox;
		}

		// Put it where the owner is.
		FLOAT DrawScale = Owner->bParticles ? 1.5 : Owner->DrawScale;
		Bound = FBox( Owner->AxisScale*Scale*DrawScale*(Bound.Min - Origin), Owner->AxisScale*Scale*DrawScale*(Bound.Max - Origin) ).ExpandBy(1.0);
		FCoords Coords = GMath.UnitCoords / RotOrigin / Owner->PreRotate / Owner->Rotation;
		Coords.Origin  = Owner->Location + Owner->PrePivot;
		return Bound.TransformBy( Coords.Transpose() );
	}
	unguardobj;
}

//
// Meshes have no bounding spheres.
//
FSphere UMesh::GetRenderBoundingSphere( const AActor* Owner, UBOOL Exact )
{
	guard(UMesh::GetRenderBoundingSphere);
	return FSphere(0);
	unguardobj;
}

//
// Check a line or a box against the owner's cylinder.
//
UBOOL UMesh::LineCheck
(
	FCheckResult&	Result,
	AActor*			Owner,
	FVector			End,
	FVector			Start,
	FVector			Size,
	DWORD			ExtraNodeFlags
)
{
	guard(UMesh::LineCheck);
	if( Size != FVector(0,0,0) )
		return UPrimitive::LineCheck( Result, Owner, End, Start, Size, ExtraNodeFlags );
	else
		return UPrimitive::LineCheck( Result, Owner, End, Start, FVector(0,0,0), ExtraNodeFlags );
	unguardobj;
}

/*-----------------------------------------------------------------------------
	UMesh animation interface.
-----------------------------------------------------------------------------*/

//
// The vertices of the owner's current frame, transformed by the coordinates.
//
void UMesh::GetFrame( FVector* ResultVerts, INT Size, FCoords Coords, AActor* Owner )
{
	guard(UMesh::GetFrame);

	Verts.Load();
	Tris.Load();
	Connects.Load();
	VertLinks.Load();

	if( bC3D )
	{
		INT LODRequest = 0;
		C3DGetFrame( this, Owner, Coords, ResultVerts, Size, Owner->C3DOurMeshState, false, LODRequest );
		return;
	}

	AActor* AnimOwner;
	if( Owner->bAnimByOwner && Owner->Owner!=NULL )
		AnimOwner = Owner->Owner;
	else
		AnimOwner = Owner;

	// Get the cached frame.
	FMemCache::FCacheItem* Item = NULL;
	UBOOL WasCached = 1;
	QWORD CacheID = MakeCacheID( CID_TweenAnim, Owner, NULL );
	BYTE* Mem = GCache.Get( CacheID, Item );
	if( Mem==NULL || *(UMesh**)Mem!=this )
	{
		if( Mem != NULL )
		{
			// The actor has another mesh now.
			Item->Unlock();
			GCache.Flush( CacheID );
		}
		Mem = GCache.Create( CacheID, Item, sizeof(UMesh*) + sizeof(FLOAT) + sizeof(FName) + FrameVerts * sizeof(FVector) );
		WasCached = 0;
	}
	UMesh*& CachedMesh  = *(UMesh**)Mem; Mem += sizeof(UMesh*);
	FLOAT&  CachedFrame = *(FLOAT *)Mem; Mem += sizeof(FLOAT );
	FName&  CachedSeq   = *(FName *)Mem; Mem += sizeof(FName);
	if( !WasCached )
	{
		CachedMesh  = this;
		CachedSeq   = NAME_None;
		CachedFrame = 0.f;
	}

	// Where the mesh is.
	FVector* CachedVerts = (FVector*)Mem;
	FLOAT DrawScale = AnimOwner->bParticles ? 1.0 : Owner->DrawScale;
	Coords = Coords * (Owner->Location + Owner->PrePivot) * Owner->Rotation * Owner->PreRotate * RotOrigin * FScale(Owner->AxisScale * Scale * DrawScale, 0.f, SHEER_None);
	const FMeshAnimSeq* Seq = GetAnimSeq( AnimOwner->AnimSequence );

	if( AnimOwner->AnimFrame>=0.0 || !WasCached )
	{
		// Between two frames.
		FLOAT Alpha = 0.f;
		INT iFrameOffset1=0, iFrameOffset2=0;
		if( Seq )
		{
			FLOAT Frame   = ::Max(AnimOwner->AnimFrame,0.f) * Seq->NumFrames;
			INT iFrame    = appFloor(Frame);
			Alpha         = Frame - iFrame;
			iFrameOffset1 = (Seq->StartFrame + ((iFrame + 0) % Seq->NumFrames)) * FrameVerts;
			iFrameOffset2 = (Seq->StartFrame + ((iFrame + 1) % Seq->NumFrames)) * FrameVerts;
		}
		FMeshVert* MeshVertex1 = &Verts( iFrameOffset1 );
		FMeshVert* MeshVertex2 = &Verts( iFrameOffset2 );
		for( INT i=0; i<FrameVerts; i++ )
		{
			FVector V1( MeshVertex1[i].X, MeshVertex1[i].Y, MeshVertex1[i].Z );
			FVector V2( MeshVertex2[i].X, MeshVertex2[i].Y, MeshVertex2[i].Z );
			CachedVerts[i] = V1 + (V2-V1)*Alpha;
			*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
			*(BYTE**)&ResultVerts += Size;
		}
	}
	else
	{
		// Tween from the cached frame.
		FLOAT StartFrame = Seq ? (-1.0 / Seq->NumFrames) : 0.0;
		INT iFrameOffset = Seq ? Seq->StartFrame * FrameVerts : 0;
		FLOAT Alpha = 1.0 - AnimOwner->AnimFrame / CachedFrame;
		if( CachedSeq!=AnimOwner->AnimSequence || Alpha<0.0 || Alpha>1.0 )
		{
			CachedSeq   = AnimOwner->AnimSequence;
			CachedFrame = StartFrame;
			Alpha       = 0.f;
		}
		FMeshVert* MeshVertex = &Verts( iFrameOffset );
		for( INT i=0; i<FrameVerts; i++ )
		{
			FVector V2( MeshVertex[i].X, MeshVertex[i].Y, MeshVertex[i].Z );
			CachedVerts[i] += (V2 - CachedVerts[i]) * Alpha;
			*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
			*(BYTE**)&ResultVerts += Size;
		}
		CachedFrame = AnimOwner->AnimFrame;
	}
	Item->Unlock();
	unguardobj;
}

/*-----------------------------------------------------------------------------
	UMesh constructor.
-----------------------------------------------------------------------------*/

//
// A mesh with room for so many polygons, vertices and frames.
//
UMesh::UMesh( INT NumPolys, INT NumVerts, INT NumFrames )
{
	guard(UMesh::UMesh);

	// The C3D mesh.
	bC3D		= 0;
	C3DMesh		= NULL;

	// Counts.
	FrameVerts	= NumVerts;
	AnimFrames	= NumFrames;

	// Arrays.
	Tris			.Add(NumPolys);
	Verts			.Add(NumVerts * NumFrames);
	Connects		.Add(NumVerts);
	BoundingBoxes	.Add(NumFrames);
	BoundingSpheres	.Add(NumFrames);

	for( INT i=0; i<Textures.Num(); i++ )
		Textures(i) = NULL;

	unguardobj;
}

//
// Destroy the C3D mesh with the mesh.
//
void UMesh::Destroy()
{
	guard(UMesh::Destroy);
	if( C3DMesh )
		delete C3DMesh;
	Super::Destroy();
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
