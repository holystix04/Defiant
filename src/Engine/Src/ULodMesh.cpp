/*=============================================================================
	ULodMesh.cpp: Meshes that change their level of detail.
=============================================================================*/

#include "EnginePrivate.h"


// C3DEngine.cpp.
void C3DGetFrame( UMesh* Mesh, AActor* Owner, FCoords& Coords, FVector* Verts, INT Size, UC3DMESHSTATE* State, bool UseLod, INT& LODRequest );

/*-----------------------------------------------------------------------------
	ULodMesh object implementation.
-----------------------------------------------------------------------------*/

void ULodMesh::Serialize( FArchive& Ar )
{
	guard(ULodMesh::Serialize);

	// Drawing a lod mesh needs no triangles.
	if( Ar.IsSaving() )
		Tris.Empty();
	Super::Serialize( Ar );

	Ar << CollapsePointThus;
	Ar << FaceLevel;
	Ar << Faces;
	Ar << CollapseWedgeThus;
	Ar << Wedges;
	Ar << Materials;
	Ar << SpecialFaces;
	Ar << ModelVerts << SpecialVerts;
	Ar << MeshScaleMax;
	Ar << LODHysteresis << LODStrength << LODMinVerts << LODMorph << LODZDisplace;
	Ar << RemapAnimVerts << OldFrameVerts;

	// Put the vertices of every frame in the lod's order.
	if( Ar.IsLoading() && RemapAnimVerts.Num() )
	{
		Verts.Load();

		TArray<FMeshVert> NewVerts;
		NewVerts.Add( FrameVerts * AnimFrames );
		for( INT f=0; f<AnimFrames; f++ )
		{
			INT OldStart = f * OldFrameVerts;
			INT NewStart = f * FrameVerts;
			for( INT v=0; v<FrameVerts; v++ )
				NewVerts(NewStart + v) = Verts(RemapAnimVerts(v) + OldStart);
		}

		Verts.Empty();
		Verts.Add( NewVerts.Num() );
		ExchangeArray( Verts, NewVerts );
		NewVerts.Empty();
		RemapAnimVerts.Empty();
	}
	unguardobj;
}
IMPLEMENT_CLASS(ULodMesh);

/*-----------------------------------------------------------------------------
	ULodMesh interface.
-----------------------------------------------------------------------------*/

void ULodMesh::SetScale( FVector NewScale )
{
	guard(ULodMesh::SetScale);
	Scale = NewScale;
	MeshScaleMax = (1.f/128.f) * BoundingSphere.W * Max(Abs(Scale.X), Max(Abs(Scale.Y), Abs(Scale.Z)));
	unguardobj;
}

ULodMesh::ULodMesh( INT NumPolys, INT NumVerts, INT NumFrames )
{
	guard(ULodMesh::ULodMesh);

	// Lod settings.
	LODMinVerts		= 10;
	LODStrength		= 1.f;
	LODMorph		= 0.3f;
	LODZDisplace	= 0.f;
	LODHysteresis	= 0.f;

	FrameVerts		= NumVerts;
	AnimFrames		= NumFrames;

	Tris			.Add(NumPolys);
	Verts			.Add(NumVerts * NumFrames);
	BoundingBoxes	.Add(NumFrames);
	BoundingSpheres	.Add(NumFrames);

	for( INT i=0; i<Textures.Num(); i++ )
		Textures(i) = NULL;

	unguardobj;
}

/*-----------------------------------------------------------------------------
	Animation.
-----------------------------------------------------------------------------*/

//
// What GetFrame keeps of an actor's last frame, with its vertices behind it.
//
class CFLodHeader
{
public:
	UObject*	CachedMesh;
	FLOAT		CachedFrame;
	FName		CachedSeq;
	INT			CachedLodVerts;
	FLOAT		TweenIndicator;
};

//
// The vertices of the owner's current frame, transformed by the coordinates.
// Returns in LODRequest the number of vertices found.
//
void ULodMesh::GetFrame( FVector* ResultVerts, INT Size, FCoords Coords, AActor* Owner, INT& LODRequest )
{
	guard(UMesh::GetFrame);

	Verts.Load();
	if( bC3D )
	{
		C3DGetFrame( this, Owner, Coords, ResultVerts, Size, Owner->C3DOurMeshState, true, LODRequest );
		return;
	}

	AActor* AnimOwner;
	if( Owner->bAnimByOwner && Owner->Owner!=NULL )
		AnimOwner = Owner->Owner;
	else
		AnimOwner = Owner;

	INT VertsRequested = Min( LODRequest + SpecialVerts, FrameVerts );
	INT VertexNum = VertsRequested;

	// Get the cached frame.
	FMemCache::FCacheItem* Item = NULL;
	UBOOL WasCached = 1;
	QWORD CacheID = MakeCacheID( CID_TweenAnim, Owner, NULL );
	BYTE* Mem = GCache.Get( CacheID, Item );
	CFLodHeader* FrameHdr = (CFLodHeader*)Mem;
	if( Mem==NULL || FrameHdr->CachedMesh!=this )
	{
		if( Mem != NULL )
		{
			// The actor has another mesh now.
			Item->Unlock();
			GCache.Flush( CacheID );
		}
		Mem = GCache.Create( CacheID, Item, sizeof(CFLodHeader) + FrameVerts * sizeof(FVector) );
		FrameHdr = (CFLodHeader*)Mem;
		WasCached = 0;
		FrameHdr->TweenIndicator = 1.f;
	}
	if( !WasCached )
	{
		FrameHdr->CachedMesh		= this;
		FrameHdr->CachedSeq			= NAME_None;
		FrameHdr->CachedFrame		= 0.f;
		FrameHdr->CachedLodVerts	= 0;
	}

	// Where the mesh is.
	FVector* CachedVerts = (FVector*)((BYTE*)Mem + sizeof(CFLodHeader));
	FLOAT DrawScale = AnimOwner->bParticles ? 1.0 : Owner->DrawScale;
	Coords = Coords * (Owner->Location + Owner->PrePivot) * Owner->Rotation * Owner->PreRotate * RotOrigin * FScale(Owner->AxisScale * Scale * DrawScale, 0.f, SHEER_None);
	const FMeshAnimSeq* Seq = GetAnimSeq( AnimOwner->AnimSequence );

	if( AnimOwner->AnimFrame>=0.0 || !WasCached )
	{
		LODRequest = VertexNum - SpecialVerts;
		FrameHdr->CachedLodVerts = VertexNum;

		// Between which frames.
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

		if( Alpha <= 0.f )
		{
			// Just one frame.
			FMeshVert* MeshVertex1 = &Verts( iFrameOffset1 );
			for( INT i=0; i<VertexNum; i++ )
			{
				CachedVerts[i] = FVector( MeshVertex1[i].X, MeshVertex1[i].Y, MeshVertex1[i].Z );
				*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
				*(BYTE**)&ResultVerts += Size;
			}
		}
		else
		{
			// Between two frames.
			FMeshVert* MeshVertex1 = &Verts( iFrameOffset1 );
			FMeshVert* MeshVertex2 = &Verts( iFrameOffset2 );
			for( INT i=0; i<VertexNum; i++ )
			{
				FVector V1( MeshVertex1[i].X, MeshVertex1[i].Y, MeshVertex1[i].Z );
				FVector V2( MeshVertex2[i].X, MeshVertex2[i].Y, MeshVertex2[i].Z );
				CachedVerts[i] = V1 + (V2-V1)*Alpha;
				*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
				*(BYTE**)&ResultVerts += Size;
			}
		}
	}
	else
	{
		// Tween from the cached frame, as far as it goes.
		VertexNum = Min( VertexNum, FrameHdr->CachedLodVerts );
		FrameHdr->CachedLodVerts = VertexNum;
		LODRequest = VertexNum - SpecialVerts;

		FLOAT StartFrame = Seq ? (-1.0 / Seq->NumFrames) : 0.0;
		INT iFrameOffset = Seq ? Seq->StartFrame * FrameVerts : 0;
		FLOAT Alpha = 1.0 - AnimOwner->AnimFrame / FrameHdr->CachedFrame;
		if( FrameHdr->CachedSeq!=AnimOwner->AnimSequence )
			FrameHdr->TweenIndicator = 0.f;
		if( FrameHdr->CachedSeq!=AnimOwner->AnimSequence || Alpha<0.f || Alpha>1.f )
		{
			FrameHdr->CachedFrame = StartFrame;
			Alpha                 = 0.f;
			FrameHdr->CachedSeq   = AnimOwner->AnimSequence;
		}

		// Near enough to the target, stop tweening and complete the vertices.
		FrameHdr->TweenIndicator += (1.f - FrameHdr->TweenIndicator) * Alpha;
		if( FrameHdr->TweenIndicator > 0.97f )
		{
			Alpha = 0.f;
			if( VertexNum < VertsRequested )
			{
				FMeshVert* MeshVertex = &Verts( iFrameOffset );
				for( INT i=VertexNum; i<VertsRequested; i++ )
					CachedVerts[i] = FVector( MeshVertex[i].X, MeshVertex[i].Y, MeshVertex[i].Z );
				VertexNum = VertsRequested;
				LODRequest = VertexNum - SpecialVerts;
				FrameHdr->CachedLodVerts = VertexNum;
			}
		}

		if( Alpha <= 0.f )
		{
			for( INT i=0; i<VertexNum; i++ )
			{
				*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
				*(BYTE**)&ResultVerts += Size;
			}
		}
		else
		{
			FMeshVert* MeshVertex = &Verts( iFrameOffset );
			for( INT i=0; i<VertexNum; i++ )
			{
				FVector V2( MeshVertex[i].X, MeshVertex[i].Y, MeshVertex[i].Z );
				CachedVerts[i] += (V2 - CachedVerts[i]) * Alpha;
				*ResultVerts = (CachedVerts[i] - Origin).TransformPointBy(Coords);
				*(BYTE**)&ResultVerts += Size;
			}
		}
		FrameHdr->CachedFrame = AnimOwner->AnimFrame;
	}
	Item->Unlock();
	unguardobj;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
