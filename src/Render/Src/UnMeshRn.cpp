/*=============================================================================
	UnMeshRn.cpp: drawing meshes, and the shadows they cast on floors.
=============================================================================*/

#include "Render.h"

/*------------------------------------------------------------------------------
	Globals.
------------------------------------------------------------------------------*/

// What The Collective's render styles use for blending.
#define PF_Blended		0x00020000	/* STY_Blended: by the device's blend ratio. */
#define PF_Subtractive	0x20000000	/* STY_Subtractive. */

// UnSprite.cpp: puts a render style's flags in place of those set before.
void GetPolyFlags2( DWORD& PolyFlags, INT Style );

// C3DEngine.cpp; called through a thunk here.
void C3DGetWldToC3DTM( C3DTRMATRIX& Matrix, UMesh* Mesh, AActor* Actor );

// The coordinate system of a mesh's special triangle.
UBOOL				HasSpecialCoords;
FCoords				SpecialCoords;

// The mesh being drawn. VertexSubset isn't static: only as a global with
// external linkage does DrawLodMesh size its particle buffer with the
// original's registers.
INT					VertexSubset;
static FLOAT		UScale;
static FLOAT		VScale;
static UTexture*	Textures[16];
static FTextureInfo	TextureInfo[16];
static FTextureInfo	EnvironmentInfo;
static FVector		GUnlitColor;

/*------------------------------------------------------------------------------
	Environment mapping.
------------------------------------------------------------------------------*/

// Texture coordinates that reflect the surroundings.
static inline void EnviroMap( FSceneNode* Frame, FTransTexture& P )
{
	FVector T = P.Point.UnsafeNormal().MirrorByVector( P.Normal ).TransformVectorBy( Frame->Uncoords );
	P.U = (T.X+1.0) * 0.5 * 256.0 * UScale;
	P.V = (T.Y+1.0) * 0.5 * 256.0 * VScale;
}

/*------------------------------------------------------------------------------
	Clipping.
------------------------------------------------------------------------------*/

// How far each corner is on the inner side of the plane.
static FLOAT Dot[32];

// Clips a polygon by its Dot.
static inline INT Clip( FSceneNode* Frame, FTransTexture** Dest, FTransTexture** Src, INT SrcNum )
{
	INT DestNum=0;
	for( INT i=0,j=SrcNum-1; i<SrcNum; j=i++ )
	{
		if( Dot[j]>=0.0 )
		{
			Dest[DestNum++] = Src[j];
		}
		if( Dot[j]*Dot[i]<0.0 )
		{
			FLOAT Alpha = Dot[j]/(Dot[j]-Dot[i]);
			FTransTexture* T = Dest[DestNum] = New<FTransTexture>(GMem);
			*T = FTransTexture( *Src[j] + (*Src[i]-*Src[j]) * Alpha );
			T->Project( Frame );

			// A device that traces shadows on the mesh (PLAN.md M78) lights
			// each corner again, with its normal, which the cut corner has
			// between the two it lies between.
			if( URender::TracingScene( Frame ) )
			{
				const FPlane& A = Src[j]->Normal;
				const FPlane& B = Src[i]->Normal;
				T->Normal = FPlane( A.X + (B.X-A.X)*Alpha, A.Y + (B.Y-A.Y)*Alpha, A.Z + (B.Z-A.Z)*Alpha, A.W + (B.W-A.W)*Alpha );
			}
			DestNum++;
		}
	}
	return DestNum;
}

/*------------------------------------------------------------------------------
	Triangles.
------------------------------------------------------------------------------*/

//
// Draws one triangle.
//
void RenderSubsurface
(
	FSceneNode*		Frame,
	FTextureInfo&	Texture,
	FSpanBuffer*	Span,
	FTransTexture**	Pts,
	DWORD			PolyFlags,
	INT				SubCount
)
{
	guard(RenderSubsurface);

	// Effects.
	if( PolyFlags & (PF_Environment | PF_Unlit | PF_Translucent) )
	{
		if( PolyFlags & PF_Environment )
			for( INT i=0; i<3; i++ )
				EnviroMap( Frame, *Pts[i] );

		if( PolyFlags & PF_Unlit )
			for( INT i=0; i<3; i++ )
				Pts[i]->Light = GUnlitColor;

		// Translucent wins over blended.
		if( (PolyFlags & (PF_Translucent | PF_Blended))==(PF_Translucent | PF_Blended) )
			PolyFlags &= ~(PF_Blended | PF_Occlude);
	}

	// Out of view altogether?
	if( Pts[0]->Flags & Pts[1]->Flags & Pts[2]->Flags )
		return;

	// Show two sided triangles from the side they are seen from.
	if( (PolyFlags & PF_TwoSided) && FTriple(Pts[0]->Point,Pts[1]->Point,Pts[2]->Point) <= 0.0 )
		Exchange( Pts[2], Pts[0] );

	// Clip to the view.
	INT NumPts=3;
	BYTE AllCodes = Pts[0]->Flags | Pts[1]->Flags | Pts[2]->Flags;
	if( AllCodes )
	{
		if( AllCodes & FVF_OutXMin )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjXM * Pts[i]->Point.Z + Pts[i]->Point.X;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutXMax )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjXP * Pts[i]->Point.Z - Pts[i]->Point.X;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMin )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjYM * Pts[i]->Point.Z + Pts[i]->Point.Y;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMax )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjYP * Pts[i]->Point.Z - Pts[i]->Point.Y;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
	}
	if( Frame->NearClip.W != 0.0 )
	{
		UBOOL Clipped=0;
		for( INT i=0; i<NumPts; i++ )
		{
			Dot[i] = Frame->NearClip.PlaneDot(Pts[i]->Point);
			Clipped |= (Dot[i]<0.0);
		}
		if( Clipped )
		{
			static FTransTexture* LocalPts[8];
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
	}

	// Keep rounding errors on the screen.
	for( INT i=0; i<NumPts; i++ )
	{
		ClipFloatFromZero(Pts[i]->ScreenX, Frame->FX);
		ClipFloatFromZero(Pts[i]->ScreenY, Frame->FY);
	}

	// Draw it.
	STAT(clock(GStat.MeshTmapTime));
	Frame->Viewport->RenDev->DrawGouraudPolygon( Frame, Texture, Pts, NumPts, PolyFlags | PF_Selected, Span );
	STAT(unclock(GStat.MeshTmapTime));
	STAT(GStat.MeshSubCount++);

	unguard;
}

/*------------------------------------------------------------------------------
	Sorting.
------------------------------------------------------------------------------*/

// A triangle DrawMesh found visible.
struct FMeshTriSort
{
	FMeshTri* Tri;
	INT Key;
};

// Farthest first.
INT Compare( const FMeshTriSort& A, const FMeshTriSort& B )
{
	return B.Key - A.Key;
}
INT Compare( const FTransform* A, const FTransform* B )
{
	return appRound(B->Point.Z - A->Point.Z);
}

/*------------------------------------------------------------------------------
	Debugging.
------------------------------------------------------------------------------*/

//
// Draws the edges of a box.
//
void DrawWireBox( FSceneNode* Frame, FVector Min, FVector Max, FPlane Color )
{
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Min, FVector(Max.X,Min.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Min, FVector(Min.X,Max.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Min, FVector(Min.X,Min.Y,Max.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Max, FVector(Min.X,Max.Y,Max.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Max, FVector(Max.X,Min.Y,Max.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, Max, FVector(Max.X,Max.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Max.X,Min.Y,Min.Z), FVector(Max.X,Max.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Max.X,Min.Y,Min.Z), FVector(Max.X,Min.Y,Max.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Min.X,Max.Y,Max.Z), FVector(Min.X,Min.Y,Max.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Min.X,Max.Y,Max.Z), FVector(Min.X,Max.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Min.X,Max.Y,Min.Z), FVector(Max.X,Max.Y,Min.Z) );
	Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, FVector(Max.X,Min.Y,Max.Z), FVector(Min.X,Min.Y,Max.Z) );
}

/*------------------------------------------------------------------------------
	Ray-traced shadows' meshes.
------------------------------------------------------------------------------*/

//
// Whether a device traces shadows (PLAN.md M78) against the mesh being
// drawn: one that is part of the level's scene.
//
static inline UBOOL TracingMesh( FSceneNode* Frame )
{
	return URender::TracingScene( Frame );
}

//
// Gives such a device a mesh as Render has posed it: its vertices, back in
// world space from the frame's, and its triangles.
//
static void TraceMesh( FSceneNode* Frame, AActor* Owner, FTransTexture* Samples, INT NumSamples, const FTraceTri* Tris, INT NumTris )
{
	guard(TraceMesh);
	FMemMark Mark(GMem);
	FVector* Verts = New<FVector>( GMem, NumSamples );
	for( INT i=0; i<NumSamples; i++ )
		Verts[i] = Samples[i].Point.TransformPointBy( Frame->Uncoords );
	Frame->Viewport->RenDev->TraceMesh( Frame, Owner, Verts, NumSamples, Tris, NumTris );
	Mark.Pop();
	unguard;
}

//
// The texture a mesh draws with its Index-th skin, as the frame's time has
// it, for such a device to find the holes of a masked triangle: NULL for
// none.
//
static UTexture* TraceSkin( FSceneNode* Frame, AActor* Owner, UMesh* Mesh, INT Index )
{
	if( Index<0 || Index>=Mesh->Textures.Num() )
		return NULL;
	UTexture* Texture = Mesh->GetTexture( Index, Owner );
	if( Index<8 && Owner->MultiSkins[Index] && Owner->MultiSkins[Index]!=Texture )
		Texture = Owner->MultiSkins[Index];
	return Texture ? Texture->Get( Frame->Viewport->CurrentTime ) : NULL;
}

/*------------------------------------------------------------------------------
	Normal meshes.
------------------------------------------------------------------------------*/

//
// Draws an actor's mesh.
//
void URender::DrawMesh
(
	FDynamicSprite*	Sprite,
	FSceneNode*		Frame,
	AActor*			Owner,
	AActor*			LightSink,
	FSpanBuffer*	SpanBuffer,
	AZoneInfo*		Zone,
	const FCoords&	Coords,
	FVolActorLink*	LeafLights,
	FActorLink*		Volumetrics,
	DWORD			ExtraFlags
)
{
	ExtraFlags |= PF_Flat;

	// Show the actor's collision cylinder and its mesh's bounds.
	if( Frame->Level->GetLevelInfo()->UnHideFlag & 0x20 )
	{
		Frame->Viewport->RenDev->SetBlendRatio( 1.f );
		FVector Size = FVector( Owner->CollisionRadius, Owner->CollisionRadius, Owner->CollisionHeight );
		DrawWireBox( Frame, Owner->Location - Size, Owner->Location + Size, FPlane(0,1,0,0) );
		FBox Box = Owner->Mesh->GetRenderBoundingBox( Owner, 0 );
		DrawWireBox( Frame, Box.Min, Box.Max, FPlane(0.5f,0,1,0) );
	}

	// Show the places of a C3D mesh that things are attached to.
	if( (Frame->Level->GetLevelInfo()->UnHideFlag & 0x40) && Owner->Mesh && Owner->Mesh->C3DMesh )
	{
		C3DTRMATRIX ToWorld, PointMatrix, Matrix;
		C3DGetWldToC3DTM( ToWorld, Owner->Mesh, Owner );
		ToWorld = C3DInverse( ToWorld );
		for( INT i=0; i<Owner->Mesh->C3DMesh->AttachPts.Num; i++ )
		{
			Owner->Mesh->C3DMesh->AttachPts[i].GetMatrix( *Owner->Mesh->C3DMesh, *(C3DMESHSTATE*)Owner->C3DOurMeshState, PointMatrix );
			Matrix = PointMatrix * ToWorld;
			C3DVECT3 Origin = C3DVECT3(0,0,0) * Matrix;
			C3DVECT3 X = C3DVECT3(10,0,0) * Matrix;
			C3DVECT3 Y = C3DVECT3(0,10,0) * Matrix;
			C3DVECT3 Z = C3DVECT3(0,0,10) * Matrix;
			Frame->Viewport->RenDev->Draw3DLine( Frame, FPlane(1,0,0,0), LINE_DepthCued, *(FVector*)&Origin, *(FVector*)&X );
			Frame->Viewport->RenDev->Draw3DLine( Frame, FPlane(0,1,0,0), LINE_DepthCued, *(FVector*)&Origin, *(FVector*)&Y );
			Frame->Viewport->RenDev->Draw3DLine( Frame, FPlane(0,0,1,0), LINE_DepthCued, *(FVector*)&Origin, *(FVector*)&Z );

			// Its name.
			UCanvas* Canvas = Frame->Viewport->Canvas;
			FLOAT ScreenX, ScreenY, Scale=1.f;
			Canvas->Render->Project( Frame, *(FVector*)&Origin, ScreenX, ScreenY, &Scale );
			Canvas->CurX = ScreenX + 5.f;
			Canvas->CurY = ScreenY;
			Canvas->Color = FColor(255,255,255);
			Canvas->WrappedPrintf( Frame->Viewport->Canvas->SmallFont, 0, TEXT("%s"), *Owner->Mesh->C3DMesh->AttachPts[i].Name );
		}
	}

	// Meshes with levels of detail are drawn elsewhere.
	if( Owner->Mesh->IsA(ULodMesh::StaticClass()) )
	{
		DrawLodMesh( Sprite, Frame, Owner, LightSink, SpanBuffer, Zone, Coords, LeafLights, Volumetrics, ExtraFlags );
		return;
	}

	guard(URender::DrawMesh);
	if( 0 ) {} // What the inliner may expand depends on the number of statements.
	if( 0 ) {}
	if( 0 ) {}
	STAT(clock(GStat.MeshTime));
	FMemMark Mark(GMem);
	UMesh* Mesh = Owner->Mesh;
	FVector Hack = FVector(0,-8,0);
	UBOOL NotWeaponHeuristic = 1;
	if( !Engine->Client->CurvedSurfaces )
		ExtraFlags |= PF_Flat;

	// Get the vertices.
	FTransTexture* Samples=NULL;
	UBOOL bWire=0;
	guardSlow(Transform);
	STAT(clock(GStat.MeshGetFrameTime));
	Samples = New<FTransTexture>(GMem,Mesh->FrameVerts);
	bWire = Frame->Viewport->IsOrtho() || Frame->Viewport->Actor->RendMap==REN_Wire;
	Mesh->GetFrame( &Samples->Point, sizeof(Samples[0]), bWire ? GMath.UnitCoords : Coords, Owner );
	STAT(unclock(GStat.MeshGetFrameTime));
	unguardSlow;

	// Where are they?
	BYTE Outcode = FVF_OutReject;
	guardSlow(Outcode);
	for( INT i=0; i<Mesh->FrameVerts; i++ )
	{
		Samples[i].Light.X = -1;
		Samples[i].ComputeOutcode( Frame );
		Outcode &= Samples[i].Flags;
	}
	unguardSlow;

	// Wireframe.
	if( bWire )
	{
		guardSlow(RenderWire);
		FPlane Color = Owner->bSelected ? FPlane(.2f,.8f,.1f,0) : FPlane(.6f,.4f,.1f,0);
		for( INT i=0; i<Mesh->Tris.Num(); i++ )
		{
			FMeshTri& Tri    = Mesh->Tris(i);
			FVector*  P1     = &Samples[Tri.iVertex[2]].Point;
			for( int j=0; j<3; j++ )
			{
				FVector* P2 = &Samples[Tri.iVertex[j]].Point;
				if( (Tri.PolyFlags & PF_TwoSided) || P1->X>=P2->X  )
					Frame->Viewport->RenDev->Draw3DLine( Frame, Color, LINE_DepthCued, *P1, *P2 );
				P1 = P2;
			}
		}
		STAT(unclock(GStat.MeshTime));
		Mark.Pop();
		unguardSlow;
		return;
	}

	// Color without lighting.
	FLOAT Unlit = Clamp( Owner->ScaleGlow*0.5f + Owner->AmbientGlow/256.f, 0.f, 1.f );
	GUnlitColor = Owner->ColorFilter * Unlit;
	if( GIsEditor && (ExtraFlags & PF_Selected) )
		GUnlitColor = GUnlitColor*0.4f + FVector(0.f,0.6f,0.f);

	// Particles: a sprite at each vertex.
	if( Owner->bParticles )
	{
		if( !Owner->Texture )
		{
			STAT(unclock(GStat.MeshTime));
			Mark.Pop();
			return;
		}
		UTexture* Texture = Owner->Texture->Get( Frame->Viewport->CurrentTime );
		FTransform** SortedPts = New<FTransform*>(GMem,Mesh->FrameVerts);
		INT Count=0;
		FPlane Color = GUnlitColor;
		if( Owner->ScaleGlow!=1.0 )
		{
			Color *= Owner->ScaleGlow;
			if( Color.X>1.0 )
				Color.X = 1.0;
			if( Color.Y>1.0 )
				Color.Y = 1.0;
			if( Color.Z>1.0 )
				Color.Z = 1.0;
		}
		INT i;
		for( i=0; i<Mesh->FrameVerts; i++ )
		{
			if( !Samples[i].Flags && Samples[i].Point.Z>1.0 )
			{
				Samples[i].Project( Frame );
				SortedPts[Count++] = &Samples[i];
			}
		}
		if( Frame->Viewport->RenDev->SpanBased )
			Sort( SortedPts, Count );
		for( i=0; i<Count; i++ )
		{
			if( !SortedPts[i]->Flags )
			{
				UTexture *SavedNext=NULL, *SavedCur=NULL;
				if( Owner->bRandomFrame )
				{
					// The frame follows the actor's age.
					Texture = Owner->MultiSkins[appCeil((SortedPts[i]-(FTransform*)Samples)/3.f) & 7];
					if( Texture )
					{
						INT Num=1;
						for( UTexture* Test=Texture->AnimNext; Test && Test!=Texture; Test=Test->AnimNext )
							Num++;
						FLOAT Age = Clamp(1.0 - Owner->LifeSpan / Owner->GetClass()->GetDefaultActor()->LifeSpan, 0.0, 1.0);
						INT Pos = Clamp( appFloor( (FLOAT)Num * (DOUBLE)Age ), 0, Num-1 );
						while( Pos-- > 0 )
							Texture = Texture->AnimNext;
						SavedNext         = Texture->AnimNext;
						SavedCur          = Texture->AnimCur;
						Texture->AnimNext = NULL;
						Texture->AnimCur  = NULL;
					}
				}
				if( Texture )
				{
					FLOAT XL = Texture->USize * SortedPts[i]->RZ * Owner->DrawScale;
					FLOAT YL = Texture->VSize * SortedPts[i]->RZ * Owner->DrawScale;
					Frame->Viewport->Canvas->DrawIcon
					(
						Texture,
						SortedPts[i]->ScreenX - XL*0.5f, SortedPts[i]->ScreenY - XL*0.5f,
						XL, YL,
						SpanBuffer,
						Samples[i].Point.Z,
						Color, FPlane(0,0,0,0),
						ExtraFlags | PF_TwoSided | Texture->PolyFlags
					);
				}
				Texture->AnimNext = SavedNext;
				Texture->AnimCur  = SavedCur;
			}
		}
		Mark.Pop();
		STAT(unclock(GStat.MeshTime));
		return;
	}

	// A device that traces shadows takes every triangle, seen or not.
	if( TracingMesh( Frame ) )
	{
		FTraceTri* Tris = New<FTraceTri>( GMem, Mesh->Tris.Num() );
		for( INT i=0; i<Mesh->Tris.Num(); i++ )
		{
			FMeshTri& Tri     = Mesh->Tris(i);
			Tris[i].iVertex[0] = Tri.iVertex[0];
			Tris[i].iVertex[1] = Tri.iVertex[1];
			Tris[i].iVertex[2] = Tri.iVertex[2];
			Tris[i].PolyFlags  = ExtraFlags | Tri.PolyFlags;
			Tris[i].Texture    = NULL;

			// A masked one's texture, which it is drawn with unless it is
			// mapped from its surroundings.
			if( (Tris[i].PolyFlags & (PF_Masked|PF_Environment))==PF_Masked )
			{
				Tris[i].Texture = TraceSkin( Frame, Owner, Mesh, Tri.TextureIndex );
				for( INT v=0; v<3; v++ )
				{
					Tris[i].U[v] = Tri.Tex[v].U / 256.f;
					Tris[i].V[v] = Tri.Tex[v].V / 256.f;
				}
			}
		}
		TraceMesh( Frame, Owner, Samples, Mesh->FrameVerts, Tris, Mesh->Tris.Num() );
	}

	// Find the visible triangles.
	INT VisibleTriangles = 0;
	HasSpecialCoords = 0;
	FMeshTriSort* TriPool=NULL;
	FVector* TriNormals=NULL;
	if( Outcode == 0 )
	{
		guardSlow(Process);
		TriPool    = New<FMeshTriSort>(GMem,Mesh->Tris.Num());
		TriNormals = New<FVector>(GMem,Mesh->Tris.Num());

		STAT(clock(GStat.MeshProcessTime));
		FMeshTriSort* TriTop = &TriPool[0];
		for( INT i=0; i<Mesh->Tris.Num(); i++ )
		{
			FMeshTri*   Tri = &Mesh->Tris(i);
			FTransform& V1  = Samples[Tri->iVertex[0]];
			FTransform& V2  = Samples[Tri->iVertex[1]];
			FTransform& V3  = Samples[Tri->iVertex[2]];
			DWORD PolyFlags = ExtraFlags | Tri->PolyFlags;

			// Its normal.
			TriNormals[i] = (V1.Point-V2.Point) ^ (V3.Point-V1.Point);
			TriNormals[i] *= DivSqrtApprox(TriNormals[i].SizeSquared()+0.001);

			// Can it be seen?
			if( !(V1.Flags & V2.Flags & V3.Flags) )
			{
				if
				(	(PolyFlags & (PF_TwoSided|PF_Flat|PF_Invisible))!=(PF_Flat)
				||	Frame->Mirror*(V1.Point|TriNormals[i])<0.0 )
				{
					TriTop->Tri = Tri;
					TriTop->Key
					=	NotWeaponHeuristic
					?	appRound( V1.Point.Z + (V2.Point.Z + V3.Point.Z) )
					:	appRound( FDistSquared(V1.Point,Hack)*FDistSquared(V2.Point,Hack)*FDistSquared(V3.Point,Hack) );
					VisibleTriangles++;
					TriTop++;
				}
			}
		}
		STAT(unclock(GStat.MeshProcessTime));
		unguardSlow;
	}

	// Draw them.
	if( VisibleTriangles>0 )
	{
		guardSlow(Render);

		// Fatness.
		UBOOL Fatten  = Owner->Fatness!=128;
		FLOAT Fatness = (Owner->Fatness/16.0)-8.0;

		// Span renderers want the farthest first.
		if( Frame->Viewport->RenDev->SpanBased )
			Sort( TriPool, VisibleTriangles );

		// Get the textures ready.
		UTexture* EnvironmentMap = NULL;
		guardSlow(Lock);
		check(Mesh->Textures.Num()<=ARRAY_COUNT(TextureInfo));
		for( INT i=0; i<Mesh->Textures.Num(); i++ )
		{
			if( i<8 && Owner->MultiSkins[i] && Owner->MultiSkins[i]!=Mesh->GetTexture( i, Owner ) )
				Textures[i] = Owner->MultiSkins[i];
			else
				Textures[i] = Mesh->GetTexture( i, Owner );
			if( Textures[i] )
			{
				Textures[i] = Textures[i]->Get( Frame->Viewport->CurrentTime );
				Textures[i]->Lock( TextureInfo[i], Frame->Viewport->CurrentTime, -1, Frame->Viewport->RenDev );
				EnvironmentMap = Textures[i];
			}
		}
		if( Owner->bMultiTextureOn )
		{
			if( Owner->MultiTextureTwo )
				EnvironmentMap = Owner->MultiTextureTwo;
		}
		else if( Owner->Texture )
			EnvironmentMap = Owner->Texture;
		else if( Owner->Region.Zone && Owner->Region.Zone->EnvironmentMap )
			EnvironmentMap = Owner->Region.Zone->EnvironmentMap;
		else if( Owner->Level->EnvironmentMap )
			EnvironmentMap = Owner->Level->EnvironmentMap;
		if( EnvironmentMap==NULL )
		{
			Mark.Pop();
			STAT(unclock(GStat.MeshTime));
			return;
		}
		check(EnvironmentMap);
		EnvironmentMap->Lock( EnvironmentInfo, Frame->Viewport->CurrentTime, -1, Frame->Viewport->RenDev );
		unguardSlow;

		// Find the lights that reach the mesh.
		STAT(clock(GStat.MeshLightSetupTime));
		ExtraFlags |= GLightManager->SetupForActor( Frame, Owner, LeafLights, Volumetrics );
		STAT(unclock(GStat.MeshLightSetupTime));

		// A device that traces shadows takes them off the mesh, by its lights.
		if( TracingMesh( Frame ) )
			GLightManager->TraceActor( Owner );

		// Light the vertices.
		guardSlow(Light);
		for( INT i=0; i<VisibleTriangles; i++ )
		{
			FMeshTri& Tri = *TriPool[i].Tri;
			for( INT j=0; j<3; j++ )
			{
				INT iVert = Tri.iVertex[j];
				FTransSample& Vert = Samples[iVert];
				if( Vert.Light.X == -1 )
				{
					// Its normal.
					FVector Norm(0,0,0);
					FMeshVertConnect& Connect = Mesh->Connects(iVert);
					for( INT k=0; k<Connect.NumVertTriangles; k++ )
						Norm += TriNormals[Mesh->VertLinks(Connect.TriangleListOffset + k)];
					Vert.Normal = FPlane( Vert.Point, Norm * DivSqrtApprox(Norm.SizeSquared()) );

					// Fatten it.
					if( Fatten )
					{
						Vert.Point += Vert.Normal * Fatness;
						Vert.ComputeOutcode( Frame );
					}

					Vert.Light = GLightManager->Light( Vert, ExtraFlags );
					Vert.Fog   = GLightManager->Fog( Vert, ExtraFlags );

					if( !Vert.Flags )
						Vert.Project( Frame );
				}
			}
		}
		unguardSlow;

		// Draw the triangles, twice when two textures are blended together.
		guardSlow(DrawVisible);
		bool UseSecond = 0;
		for( INT Pass=0; Pass<2; Pass++ )
		{
			if( Owner->bMultiTextureOn )
			{
				FLOAT GlowOne = Owner->MultiTextureOneScaleGlow;
				FLOAT GlowTwo = Owner->MultiTextureTwoScaleGlow;
				if( Pass==0 )
				{
					GetPolyFlags2( ExtraFlags, Owner->MultiTextureOneStyle );
					if( ExtraFlags & PF_Blended )
						if( !Frame->Viewport->RenDev->SetBlendRatio( GlowOne ) )
							ExtraFlags = (ExtraFlags & ~PF_Blended) | PF_Translucent;
					if( Owner->bMultiTextureOneUnlit )
					{
						GUnlitColor = Owner->ColorFilter * Clamp( GlowOne, 0.f, 1.f );
						ExtraFlags |= PF_Unlit;
					}
					else if( !(ExtraFlags & PF_Blended) && GlowOne<1.f )
					{
						FLOAT Scale = Max( GlowOne, 0.01f );
						for( INT i=0; i<Mesh->FrameVerts; i++ )
							Samples[i].Light *= Scale;
					}
				}
				else
				{
					GetPolyFlags2( ExtraFlags, Owner->MultiTextureTwoStyle );
					if( Owner->MultiTextureTwo )
						UseSecond = 1;
					if( Owner->bMultiTextureEnvMap )
						ExtraFlags |= PF_Environment;
					Fatten = Owner->MultiTextureTwoFatness!=128;
					if( ExtraFlags & PF_Blended )
						Frame->Viewport->RenDev->SetBlendRatio( GlowTwo );
					ExtraFlags &= ~PF_Unlit;
					if( Owner->bMultiTextureTwoUnlit )
					{
						GUnlitColor = Owner->ColorFilter * Clamp( GlowTwo, 0.f, 1.f );
						ExtraFlags |= PF_Unlit;
					}
					if( Fatten || (!Owner->bMultiTextureTwoUnlit && !(ExtraFlags & PF_Blended) && GlowTwo<1.f) )
					{
						FLOAT Scale = GlowTwo;
						Fatness = (Owner->MultiTextureTwoFatness/16.0)-8.0 - Fatness;
						bool DoScale = 1;
						if( GlowTwo>=1.f )
							DoScale = 0;
						for( INT i=0; i<Mesh->FrameVerts; i++ )
						{
							FTransTexture& Vert = Samples[i];
							if( DoScale )
								Vert.Light *= Scale;
							if( Fatten )
							{
								Vert.Point += Vert.Normal * Fatness;
								Vert.ComputeOutcode( Frame );
								if( !Vert.Flags )
									Vert.Project( Frame );
							}
						}
					}
				}
			}
			else if( ExtraFlags & PF_Blended )
			{
				// Fill the depth buffer first.
				if( Pass==0 )
				{
					URenderDevice* RenDev = Frame->Viewport->RenDev;
					if( RenDev->SetBlendRatio( 0.f ) )
					{
						if( RenDev->SpanBased )
						{
							RenDev->SetBlendRatio( Owner->ScaleGlow );
							Pass = 1;
						}
						else ExtraFlags |= PF_Occlude;
					}
					else
					{
						Pass = 1;
						ExtraFlags = (ExtraFlags & ~PF_Blended) | PF_Translucent;
					}
				}
				else
				{
					Frame->Viewport->RenDev->SetBlendRatio( Owner->ScaleGlow );
					ExtraFlags &= ~PF_Occlude;
				}
			}
			else Pass++;

			STAT(GStat.MeshPolyCount+=VisibleTriangles);
			for( INT i=0; i<VisibleTriangles; i++ )
			{
				FMeshTri& Tri = *TriPool[i].Tri;
				if( !(Tri.PolyFlags & PF_Invisible) )
				{
					// Its texture.
					DWORD PolyFlags = Tri.PolyFlags | ExtraFlags;
					INT Index = TriPool[i].Tri->TextureIndex;
					FTextureInfo& Info = (Textures[Index] && !(PolyFlags & PF_Environment) && !UseSecond) ? TextureInfo[Index] : EnvironmentInfo;
					UScale = Info.UScale * Info.USize / 256.0;
					VScale = Info.VScale * Info.VSize / 256.0;

					// Its corners.
					FTransTexture* Pts[6];
					for( INT j=0; j<3; j++ )
					{
						Pts[j]    = &Samples[Tri.iVertex[j]];
						Pts[j]->U = Tri.Tex[j].U * UScale;
						Pts[j]->V = Tri.Tex[j].V * VScale;
					}
					if( Frame->Mirror == -1 )
						Exchange( Pts[2], Pts[0] );
					RenderSubsurface( Frame, Info, SpanBuffer, Pts, PolyFlags, 0 );
				}
				else
				{
					// Remember the special coordinate system.
					FCoords C;
					C.Origin      = FVector(0,0,0);
					C.XAxis	      = (Samples[Tri.iVertex[1]].Point - Samples[Tri.iVertex[0]].Point).SafeNormal();
					C.YAxis	      = (C.XAxis ^ (Samples[Tri.iVertex[0]].Point - Samples[Tri.iVertex[2]].Point)).SafeNormal();
					C.ZAxis	      = C.YAxis ^ C.XAxis;
					FVector Mid   = 0.5*(Samples[Tri.iVertex[0]].Point + Samples[Tri.iVertex[2]].Point);
					SpecialCoords = GMath.UnitCoords * Mid * C;
					HasSpecialCoords = 1;
				}
			}

			// Its shadow.
			if( Owner->bProjectsShadows && ((!Owner->bMultiTextureOn && Pass==1) || (Owner->bMultiTextureOn && Pass==0)) )
				PrepareProjectedShadow( Sprite, Frame, Samples, NULL );
		}
		GLightManager->FinishActor();
		unguardSlow;

		for( INT i=0; i<Mesh->Textures.Num(); i++ )
			if( Textures[i] )
				Textures[i]->Unlock( TextureInfo[i] );
		EnvironmentMap->Unlock( EnvironmentInfo );
		unguardSlow;
	}

	STAT(GStat.MeshCount++);
	STAT(unclock(GStat.MeshTime));
	Mark.Pop();
	unguardf(( TEXT("(%s)"), Owner->Mesh->GetFullName() ));
}

/*------------------------------------------------------------------------------
	Meshes with levels of detail.
------------------------------------------------------------------------------*/

#include "UnMeshRnLOD.h"

/*------------------------------------------------------------------------------
	Projected shadows.
------------------------------------------------------------------------------*/

// The shadow being drawn.
static FSceneNode*	ShadowFrame;
static FVector		ShadowNormal;		// Of the floor, in the view.
static FVector		ShadowPoint;		// On the floor, in the view.
static FVector		ShadowLight;		// The light, in the view.
static FVector		ShadowColor;		// When it doesn't fade.
static FLOAT		ShadowPlaneDist;	// From the light to the floor.
static FLOAT		ShadowOwnerDist;	// From the light to the actor.
static FLOAT		ShadowStrength;
static bool			ShadowFades;		// With the distance to the actor.

// The shadows of the frame.
static INT			NumShadowsPrepared;
static INT			NumShadowsDrawn;
static UBOOL		PlayerHasShadow;
static UBOOL		ShadowsWereOff;

//
// Draws one triangle of a shadow.
//
void RenderShadowSubsurface
(
	FSceneNode*		Frame,
	FTextureInfo&	Texture,
	FTransTexture**	Pts,
	DWORD			PolyFlags
)
{
	guard(RenderShadowSubsurface);
	STAT(GStat.ShadowTriCount++);

	// Clip to the view.
	INT NumPts=3;
	BYTE AllCodes = Pts[0]->Flags | Pts[1]->Flags | Pts[2]->Flags;
	if( AllCodes & (FVF_OutXMin | FVF_OutXMax | FVF_OutYMin | FVF_OutYMax) )
	{
		if( AllCodes & FVF_OutXMin )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjXM * Pts[i]->Point.Z + Pts[i]->Point.X;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutXMax )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjXP * Pts[i]->Point.Z - Pts[i]->Point.X;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMin )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjYM * Pts[i]->Point.Z + Pts[i]->Point.Y;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
		if( AllCodes & FVF_OutYMax )
		{
			static FTransTexture* LocalPts[8];
			for( INT i=0; i<NumPts; i++ )
				Dot[i] = Frame->PrjYP * Pts[i]->Point.Z - Pts[i]->Point.Y;
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
	}
	if( Frame->NearClip.W != 0.0 )
	{
		UBOOL Clipped=0;
		for( INT i=0; i<NumPts; i++ )
		{
			Dot[i] = Frame->NearClip.PlaneDot(Pts[i]->Point);
			Clipped |= (Dot[i]<0.0);
		}
		if( Clipped )
		{
			static FTransTexture* LocalPts[8];
			NumPts = Clip( Frame, LocalPts, Pts, NumPts );
			if( NumPts==0 )
				return;
			Pts = LocalPts;
		}
	}

	// Keep rounding errors on the screen.
	for( INT i=0; i<NumPts; i++ )
	{
		ClipFloatFromZero(Pts[i]->ScreenX, Frame->FX);
		ClipFloatFromZero(Pts[i]->ScreenY, Frame->FY);
	}

	Frame->Viewport->RenDev->DrawGouraudPolygon( Frame, Texture, Pts, NumPts, PolyFlags | PF_Selected, NULL );

	unguard;
}

//
// Fades a shadow's corner, and puts it on the screen.
//
inline void FinishShadowVert( FTransTexture* V )
{
	FLOAT Dist  = Abs( SqrtApprox( (V->Point - ShadowLight).SizeSquared() ) - ShadowOwnerDist );
	FLOAT Light = 1.0 - Min( 1.f, ShadowStrength / Dist );
	V->Light.X = Light;
	V->Light.Y = Light;
	V->Light.Z = Light;
	V->ComputeOutcode( ShadowFrame );
	if( !V->Flags )
		V->Project( ShadowFrame );
}

//
// Moves a corner that has no shadow to the end of the shadow on the way to another.
//
inline void ClipShadowVert( FTransTexture* V, FTransTexture* To )
{
	FVector& From = V->Fog;
	FVector& Dest = To->Fog;
	V->Point = Dest + (From - Dest) * (To->Fog.W / (To->Fog.W - V->Fog.W));
	FinishShadowVert( V );
	V->Flags |= 2;
}

//
// Draws a triangle of a shadow.
//
inline void DrawShadowTri( FSceneNode* Frame, DWORD PolyFlags, FTransTexture* V1, FTransTexture* V2, FTransTexture* V3 )
{
	FTransTexture* Pts[6];
	Pts[0] = V1;
	Pts[1] = V2;
	Pts[2] = V3;
	if( Frame->Mirror == -1 )
		Exchange( Pts[2], Pts[0] );
	RenderShadowSubsurface( Frame, EnvironmentInfo, Pts, PolyFlags );
}

//
// Draws a triangle some of whose corners have no shadow.
//
inline void DrawClippedShadowTri( FSceneNode* Frame, DWORD PolyFlags, FTransTexture* V1, FTransTexture* V2, FTransTexture* V3 )
{
	INT Count = ((V3->Flags & 2) + (V2->Flags & 2) + (V1->Flags & 2)) / 2;
	if( Count==1 )
	{
		// What is left has four corners.
		FTransTexture Temp;
		if( V1->Flags & 2 )
		{
			ClipShadowVert( V1, V2 );
			if( !(V1->Flags & V2->Flags & V3->Flags) )
				DrawShadowTri( Frame, PolyFlags, V1, V2, V3 );
			Temp = *V1;
			ClipShadowVert( V1, V3 );
			if( !(V1->Flags & V2->Flags & V3->Flags) )
				DrawShadowTri( Frame, PolyFlags, V1, &Temp, V3 );
		}
		else if( V2->Flags & 2 )
		{
			ClipShadowVert( V2, V3 );
			if( !(V1->Flags & V2->Flags & V3->Flags) )
				DrawShadowTri( Frame, PolyFlags, V1, V2, V3 );
			Temp = *V2;
			ClipShadowVert( V2, V1 );
			if( !(V1->Flags & V2->Flags & Temp.Flags) )
				DrawShadowTri( Frame, PolyFlags, V1, V2, &Temp );
		}
		else
		{
			ClipShadowVert( V3, V1 );
			if( !(V1->Flags & V2->Flags & V3->Flags) )
				DrawShadowTri( Frame, PolyFlags, V1, V2, V3 );
			Temp = *V3;
			ClipShadowVert( V3, V2 );
			if( !(V1->Flags & V2->Flags & V3->Flags) )
				DrawShadowTri( Frame, PolyFlags, &Temp, V2, V3 );
		}
	}
	else
	{
		if( V1->Flags & V2->Flags & 2 )
		{
			ClipShadowVert( V1, V3 );
			ClipShadowVert( V2, V3 );
		}
		if( V1->Flags & V3->Flags & 2 )
		{
			ClipShadowVert( V1, V2 );
			ClipShadowVert( V3, V2 );
		}
		if( V2->Flags & V3->Flags & 2 )
		{
			ClipShadowVert( V2, V1 );
			ClipShadowVert( V3, V1 );
		}
		if( !(V1->Flags & V2->Flags & V3->Flags) )
			DrawShadowTri( Frame, PolyFlags, V1, V2, V3 );
	}
}

//
// Moves a vertex to where its shadow falls on the floor. Returns 1 if the
// light doesn't throw it there, 2 if its shadow is too far away.
//
inline BYTE ProjectShadowVert( FTransTexture* V )
{
	const FLOAT& Dist = ShadowPlaneDist;
	FVector Dir = V->Point - ShadowLight;
	FLOAT   D   = Dir | ShadowNormal;
	if( D >= 0.f )
		return 1;
	V->Point = ShadowLight - Dir * Dist / D;
	*(FVector*)&V->Fog = V->Point;
	V->Fog.W = ShadowPlaneDist + D;
	if( D < -ShadowPlaneDist )
		return 2;
	return 0;
}

//
// Sets up a vertex of a shadow that fades. Returns its flags.
//
inline BYTE SetupFadingShadowVert( FTransTexture* V )
{
	V->Flags = ProjectShadowVert( V );
	if( !V->Flags )
	{
		FLOAT Sqrt  = SqrtApprox( (V->Point - ShadowLight).SizeSquared() );
		FLOAT Dist  = Abs( Sqrt - ShadowOwnerDist );
		FLOAT Light = 1.0 - Min( 0.8f, ShadowStrength / Dist );
		V->Light.X = Light;
		V->Light.Y = Light;
		V->Light.Z = Light;
		V->ComputeOutcode( ShadowFrame );
		ShadowPlaneDist += 0.001f;
		if( !V->Flags )
			V->Project( ShadowFrame );
	}
	V->U = V->V = 0.f;
	return V->Flags;
}

//
// Sets up a vertex of a shadow of one color. Returns its flags.
//
inline BYTE SetupShadowVert( FTransTexture* V )
{
	V->Flags = ProjectShadowVert( V );
	if( !V->Flags )
	{
		V->Light = ShadowColor;
		V->ComputeOutcode( ShadowFrame );
		ShadowPlaneDist += 0.001f;
		if( !V->Flags )
			V->Project( ShadowFrame );
	}
	V->U = V->V = 0.f;
	return V->Flags;
}

//
// Draws the shadow of a mesh with levels of detail.
//
void RenderShadowLOD( FSceneNode* Frame, DWORD PolyFlags, FTransTexture* Samples, ULodMesh* Mesh, FMeshWedge* Wedges )
{
	guard(RenderShadowLOD);
	INT NumTris = 0;

	// Less detail will do.
	VertexSubset = VertexSubset * (0.9 - Mesh->ModelVerts*0.001);
	INT i;
	for( i=0; i<VertexSubset; i++ )
		Samples[i].U = -1.f;

	// Find the triangles that face the light.
	TArray<FMeshFaceSort> FacePool;
	for( i=0; i<Mesh->Faces.Num(); i++ )
	{
		if( Mesh->FaceLevel(i) <= VertexSubset )
		{
			FMeshFace& Face = Mesh->Faces(i);
			for( INT j=0; j<3; j++ )
			{
				INT iStart = Face.iWedge[j];
				if( Wedges[iStart].iVertex >= VertexSubset )
				{
					INT iWedge = iStart;
					FMeshWedge Wedge;
					do
					{
						iWedge = Mesh->CollapseWedgeThus(iWedge);
						Wedge  = Mesh->Wedges(iWedge);
					} while( Wedge.iVertex >= VertexSubset );
					Wedges[iStart] = Wedge;
				}
			}
			FTransTexture& V1 = Samples[Wedges[Face.iWedge[0]].iVertex];
			FTransTexture& V2 = Samples[Wedges[Face.iWedge[1]].iVertex];
			FTransTexture& V3 = Samples[Wedges[Face.iWedge[2]].iVertex];
			FVector FaceNormal = (V1.Point-V2.Point) ^ (V3.Point-V1.Point);
			if( ((V1.Point - ShadowLight) | FaceNormal) < 0.0 )
			{
				FacePool(FacePool.Add()).Face = &Face;
			}
		}
	}

	// Draw them.
	for( i=0; i<FacePool.Num(); i++ )
	{
		FMeshFace& Face = *FacePool(i).Face;
		FTransTexture* V1 = &Samples[Wedges[Face.iWedge[0]].iVertex];
		FTransTexture* V2 = &Samples[Wedges[Face.iWedge[1]].iVertex];
		FTransTexture* V3 = &Samples[Wedges[Face.iWedge[2]].iVertex];
		// Light the corners not done yet, and skip the triangle if all three
		// are off the same side of the view.
		BYTE AndCodes;
		if( ShadowFades )
		{
			BYTE Flags1, Flags2;
			if( V1->U < 0.f )
				Flags1 = SetupFadingShadowVert( V1 );
			else
				Flags1 = V1->Flags;
			if( V2->U < 0.f )
				Flags2 = SetupFadingShadowVert( V2 );
			else
				Flags2 = V2->Flags;
			BYTE Flags3 = V3->U < 0.f ? SetupFadingShadowVert( V3 ) : V3->Flags;
			AndCodes = Flags1 & Flags2 & Flags3;
		}
		else
		{
			BYTE Flags1, Flags2;
			if( V1->U < 0.f )
				Flags1 = SetupShadowVert( V1 );
			else
				Flags1 = V1->Flags;
			if( V2->U < 0.f )
				Flags2 = SetupShadowVert( V2 );
			else
				Flags2 = V2->Flags;
			BYTE Flags3 = V3->U < 0.f ? SetupShadowVert( V3 ) : V3->Flags;
			AndCodes = Flags1 & Flags2 & Flags3;
		}
		if( AndCodes )
			continue;
		BYTE AllCodes = V1->Flags | V2->Flags | V3->Flags;
		if( !(AllCodes & 1) )
		{
			if( AllCodes & 2 )
				DrawClippedShadowTri( Frame, PolyFlags, V1, V2, V3 );
			else
				DrawShadowTri( Frame, PolyFlags, V1, V2, V3 );
			Frame->Viewport->RenDev->SetDepthBias( ++NumTris );
		}
	}
	unguard;
}

//
// Normal meshes draw no shadow.
//
void RenderShadow( FSceneNode* Frame, DWORD PolyFlags, FTransTexture* Samples, UMesh* Mesh )
{
	guard(RenderShadow);
	unguard;
}

//
// Finds the highest floor below the corners of an actor.
//
UBOOL FindShadowFloor( FCheckResult& Hit, FVector Start, FVector End, AActor* Actor )
{
	FLOAT DX = Actor->CollisionRadius * 0.7;
	FLOAT DY = DX;
	UBOOL Found = 0;
	FLOAT BestZ = -100000000.f;
	FVector BestLocation, BestNormal;
	INT BestItem;
	for( INT i=0; i<4; i++ )
	{
		if( i & 1 )
			DX *= -1.f;
		if( !(i & 1) )
			DY *= -1.f;
		FVector Move( DX, DY, 0.f );
		FVector A = Start + Move;
		FVector B = End + Move;
		Actor->XLevel->SingleLineCheck( Hit, NULL, B, A, TRACE_VisBlocking );
		if( Hit.Item!=INDEX_NONE && Hit.Normal.Z>=0.7 && Hit.Location.Z>BestZ )
		{
			Found        = 1;
			BestLocation = Hit.Location;
			BestNormal   = Hit.Normal;
			BestItem     = Hit.Item;
			BestZ        = BestLocation.Z;
		}
	}
	if( Found )
	{
		Hit.Location = BestLocation;
		Hit.Normal   = BestNormal;
		Hit.Item     = BestItem;
	}
	return Found;
}

//
// Keeps what the shadow of a mesh that was just drawn needs.
//
void URender::PrepareProjectedShadow( FDynamicSprite* Sprite, FSceneNode* Frame, FTransTexture* Samples, FMeshWedge* Wedges )
{
	guard(URender::PrepareProjectedShadow);
	AActor* Owner = Sprite->Actor;
	Sprite->ShadowVerts = 0;

	// New frame?
	if( NumShadowsDrawn )
	{
		PlayerHasShadow    = 0;
		NumShadowsPrepared = 0;
		NumShadowsDrawn    = 0;
	}

	if( !Owner || Frame->Viewport->RenDev->SpanBased || (Owner->MultiMesh && !Owner->Texture) )
		return;

	// A device that traces shadows (PLAN.md M78) casts them itself, from
	// every light, in place of this one.
	if( Frame->Viewport->RenDev->TracesShadows() )
	{
		ShadowsWereOff = 1;
		return;
	}
	if( !((UClient*)Frame->Viewport->GetOuter())->ProjectedShadows )
	{
		ShadowsWereOff = 1;
		return;
	}

	FCoords& Coords = Frame->Coords;
	UMesh* Mesh = Owner->Mesh;

	// A weapon in someone's hands shares its owner's light.
	UBOOL bHeld = 0;
	if( Owner->IsA(AWeapon::StaticClass()) && ((AWeapon*)Owner)->bHeldItem && Owner->Owner )
	{
		bHeld = 1;
		Owner = Owner->Owner;
	}

	// Find the floor.
	FCheckResult Hit(1.f);
	FVector Start = Owner->Location;
	FVector End   = Start;
	End.Z -= Owner->CollisionHeight * 4.0;
	if( Owner->IsA(ACTVE_PlayerPawn::StaticClass()) )
	{
		if( !FindShadowFloor( Hit, Start, End, Owner ) )
			return;
	}
	else
	{
		Owner->XLevel->SingleLineCheck( Hit, NULL, End, Start, TRACE_VisBlocking );
		if( Hit.Item==INDEX_NONE || Hit.Normal.Z<0.7 )
			return;
	}
	FVector Normal   = Hit.Normal;
	FVector Location = Hit.Location;
	ShadowNormal = Normal.TransformVectorBy( Coords );
	ShadowPoint  = Location.TransformPointBy( Coords );

	// Lift it off the floor.
	FLOAT Lift = PlayerHasShadow ? 0.f : 2.f;
	Location += Normal * ((Lift + 0.5f) * Clamp( 0.5f - ShadowNormal.Z, 0.1f, 1.f ));
	if( Owner->IsA(ACTVE_PlayerPawn::StaticClass()) )
		PlayerHasShadow = 1;

	// It fades with the distance.
	FLOAT Fade = Min( 3.5f, 900.f / ShadowPoint.Z );
	if( Fade < 0.05f )
		return;

	// Is the floor seen from below?
	if( (ShadowPoint | ShadowNormal) > 0.0 )
		return;

	if( !bHeld )
	{
		// Find the light.
		AActor* Light = Owner->ShadowLightActor;
		FLOAT Brightness = GLightManager->FindBrightest( Location, Light );
		Fade = Min( Brightness * Fade, 1.f );

		// Change over slowly, unless the player stands still.
		FLOAT DeltaTime = (FLOAT)(Owner->XLevel->TimeSeconds - Owner->LastRenderTime);
		FLOAT Step = 0.f;
		if( !Owner->IsA(ACTVE_PlayerPawn::StaticClass()) || Owner->Velocity.SizeSquared()>0.f || Owner->GetStateName()==FName(TEXT("Frozen")) )
			Step = Clamp( DeltaTime * 1.3f, 0.f, 1.f );
		if
		(	ShadowsWereOff
		||	DeltaTime>3.f
		||	(Owner->ShadowLightActor && !Owner->ShadowLightActor->bStatic)
		||	(Light && !Light->bStatic) )
		{
			Owner->ShadowBrightness = Fade;
			Owner->ShadowLightActor = Light;
		}
		else if( Owner->ShadowLightActor!=Light )
		{
			Owner->ShadowBrightness = Max( 0.f, Owner->ShadowBrightness - Step );
			if( Owner->ShadowBrightness < 0.05f )
				Owner->ShadowLightActor = Light;
		}
		else
		{
			Owner->ShadowBrightness = Min( Fade, Owner->ShadowBrightness + Step );
		}
	}
	if( !Owner->ShadowLightActor || Owner->ShadowBrightness < 0.05f )
		return;

	// Keep the vertices.
	guard(SETUPSHADOW);
	NumShadowsPrepared++;
	Sprite->ShadowVerts    = Wedges ? VertexSubset : 1;
	Sprite->ShadowLocation = Location;
	Sprite->ShadowNormal   = Normal;
	INT NumSamples = Wedges ? VertexSubset : Mesh->FrameVerts;
	Sprite->ShadowSamples = (FTransTexture*)appMalloc( NumSamples*sizeof(FTransTexture), TEXT("Shadow") );
	appMemcpy( Sprite->ShadowSamples, Samples, NumSamples*sizeof(FTransTexture) );
	if( Wedges )
	{
		Sprite->ShadowWedges = (FMeshWedge*)appMalloc( ((ULodMesh*)Mesh)->Wedges.Num()*sizeof(FMeshWedge), TEXT("Shadow") );
		appMemcpy( Sprite->ShadowWedges, Wedges, ((ULodMesh*)Mesh)->Wedges.Num()*sizeof(FMeshWedge) );
	}
	unguardf(( TEXT("%8X %8X %d"), Sprite->ShadowSamples, Sprite->ShadowWedges, ((ULodMesh*)Mesh)->Wedges.Num() ));
	unguard;
}

//
// Frees what PrepareProjectedShadow kept.
//
void URender::CleanupProjectedShadow( FDynamicSprite* Sprite )
{
	guard(URender::CleanupProjectedShadow);
	Sprite->ShadowVerts = 0;
	if( Sprite->ShadowSamples )
		appFree( Sprite->ShadowSamples );
	if( Sprite->ShadowWedges )
		appFree( Sprite->ShadowWedges );
	unguard;
}

//
// Draws the shadow PrepareProjectedShadow made ready.
//
void URender::DrawProjectedShadow( FDynamicSprite* Sprite, FSceneNode* Frame )
{
	AActor* Owner = Sprite->Actor;
	FCoords& Coords = Frame->Coords;
	DWORD PolyFlags = (DWORD)(PF_Occlude | PF_Subtractive | PF_Flat);
	FVector FloorNormal = Sprite->ShadowNormal;
	FVector FloorLocation = Sprite->ShadowLocation;
	FLOAT Glow = 1.f;
	UMesh* Mesh = Owner->Mesh;
	VertexSubset = Sprite->ShadowVerts;
	ShadowFrame = Frame;
	ShadowsWereOff = 0;
	guard(URender::DrawProjectedShadow);

	// A weapon in someone's hands shares its owner's light.
	if( Owner->IsA(AWeapon::StaticClass()) && ((AWeapon*)Owner)->bHeldItem && Owner->Owner )
	{
		Glow  = Owner->ScaleGlow;
		Owner = Owner->Owner;
		if( !Owner->ShadowLightActor )
			return;
	}
	if( Owner->bMultiTextureOn && Owner->MultiTextureOneStyle==STY_Blended )
		Glow = Owner->MultiTextureOneScaleGlow;

	ShadowNormal = FloorNormal.TransformVectorBy( Coords );
	ShadowPoint  = FloorLocation.TransformPointBy( Coords );

	// Lift it off the floor, each above the ones drawn before.
	FLOAT Lift = (NumShadowsPrepared - NumShadowsDrawn)*0.1f + ShadowPoint.Z*0.005f;
	STAT(GStat.ShadowCount++);
	NumShadowsDrawn++;
	FloorLocation += FloorNormal * Lift;

	// Don't let the light come too near the actor's height.
	ShadowLight = Owner->ShadowLightActor->Location;
	ShadowPlaneDist = (ShadowLight - FloorLocation) | FloorNormal;
	FLOAT Height = ShadowPlaneDist - ((Owner->Location - FloorLocation) | FloorNormal);
	FLOAT Away = SqrtApprox( (ShadowLight - Owner->Location).SizeSquared() - Height*Height );
	FLOAT MinHeight = Max( Max( Owner->CollisionHeight, Owner->CollisionRadius )*2.f, Away*0.5f );
	if( Height < MinHeight )
	{
		ShadowLight += FloorNormal * (MinHeight - Height);
		ShadowPlaneDist += MinHeight - Height;
	}

	STAT(clock(GStat.ShadowTime));
	ShadowFades = 1;
	ShadowStrength = Min( 35.f, Owner->ShadowBrightness * Glow * 50.f );
	ShadowOwnerDist = (Owner->Location - ShadowLight).Size();
	ShadowLight = ShadowLight.TransformPointBy( Coords );

	UTexture* Texture = Frame->Viewport->Actor->Level->BlackTexture;
	Texture->Lock( EnvironmentInfo, Frame->Viewport->CurrentTime, -1, Frame->Viewport->RenDev );
	Frame->Viewport->RenDev->SetZBufferTest( ZTEST_Less );
	if( Sprite->ShadowWedges )
		RenderShadowLOD( Frame, PolyFlags, Sprite->ShadowSamples, (ULodMesh*)Mesh, Sprite->ShadowWedges );
	else
		RenderShadow( Frame, PolyFlags, Sprite->ShadowSamples, Mesh );
	Frame->Viewport->RenDev->SetDepthBias( 0.f );
	Frame->Viewport->RenDev->SetZBufferTest( ZTEST_LessEqual );
	Texture->Unlock( EnvironmentInfo );
	STAT(unclock(GStat.ShadowTime));
	unguardf(( TEXT("(%s)"), Mesh->GetFullName() ));
}

/*------------------------------------------------------------------------------
	The End.
------------------------------------------------------------------------------*/
