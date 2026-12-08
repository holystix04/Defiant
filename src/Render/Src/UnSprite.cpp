/*=============================================================================
	UnSprite.cpp: actors in the Bsp: sprites, meshes and moving lights are
	filtered down the tree, and what is left of them in the leaves is drawn.
=============================================================================*/

#include "Render.h"

// The player's depth, for what the player carries; -1 when there is none.
static INT GPlayerZ;

/*-----------------------------------------------------------------------------
	Setting up.
-----------------------------------------------------------------------------*/

// Puts everything that moves at the root of the Bsp.
void URender::SetupDynamics( FSceneNode* Frame, AActor* Exclude )
{
	guard(URender::SetupDynamics);
	GPlayerZ = -1;
	if
	(	!Frame->Level->Model->Nodes.Num()
	||	(!(Frame->Viewport->Actor->ShowFlags & SHOW_Actors) && !GIsEditor) )
		return;
	if
	(	Cast<ASkyZoneInfo>( Frame->Level->Model->Zones[Frame->ZoneNumber].ZoneActor )
	&&	!Cast<ASkyZoneInfo>( Frame->Level->Model->Zones[Frame->ZoneNumber].ZoneActor )->bRenderActors )
		return;
	STAT(clock(GStat.FilterTime));
	UBOOL Software   = !GIsEditor && Frame->Viewport->RenDev->SpanBased;
	UBOOL HighDetail = GIsEditor || Frame->Level->GetLevelInfo()->bHighDetailMode;

	for( INT iActor=0; iActor<Frame->Level->Actors.Num(); iActor++ )
	{
		AActor* Actor = Frame->Level->Actors(iActor);
		if
		(	Actor
		&&	(HighDetail || Actor->RenderDetail==RD_Low || Actor->RenderDetail==RD_Low_HardWareOnly)
		&&	(!Software || (Actor->RenderDetail!=RD_Low_HardWareOnly && Actor->RenderDetail!=RD_High_HardwareOnly))
		&&	(Frame->Recursion!=0 || Frame->Viewport->Actor->bBehindView || Actor!=Frame->Viewport->Actor->ViewTarget) )
		{
			if
			(	Actor!=Exclude
			&&	((Frame->Level->GetLevelInfo()->UnHideFlag & 1)
				||	(GIsEditor ? (!Actor->bHiddenEd && ((Frame->Viewport->Actor->ShowFlags & SHOW_Actors) || !Actor->bHidden)) : !Actor->bHidden)
				||	((Frame->Viewport->Actor->ShowFlags & SHOW_Paths) && Actor->GetClass()->IsChildOf(ANavigationPoint::StaticClass())))
			&&	(!Frame->Parent || !Actor->bHiddenInReflections)
			&&	(!Actor->MultiMesh || Actor->MultiMesh->Next || Actor->bMultiMeshRenderInitial)
			&&	(!Actor->bOnlyOwnerSee || (Actor->IsOwnedBy(Frame->Viewport->Actor) && Frame->Viewport->Actor->bBehindView))
			&&	(!Actor->IsOwnedBy(Frame->Viewport->Actor) || !Actor->bOwnerNoSee || (Actor->IsOwnedBy(Frame->Viewport->Actor) && Frame->Viewport->Actor->bBehindView)) )
			{
				// Some are only seen from near by.
				FLOAT VisibilityRadius = Max( Actor->Region.Zone->ActorVisibilityRadius, Actor->ActorVisibilityRadius );
				if( VisibilityRadius<=0.f || (Actor->Location - Frame->Coords.Origin).Size()<VisibilityRadius )
				{
					if( !Actor->IsMovingBrush() )
					{
						if( Actor->MultiMesh && (Actor->MultiMesh->Next || Actor->bMultiMeshRenderInitial) && Actor->bMultiMeshSlowFilter )
						{
							// Each instance is filtered on its own.
							if( Actor->bMultiMeshRenderInitial )
								new(GDynMem)FDynamicSprite( Frame, 0, Actor, NULL );
							FLOAT     DrawScale = Actor->DrawScale;
							FVector   Location  = Actor->Location;
							FVector   AxisScale = Actor->AxisScale;
							FRotator  Rotation  = Actor->Rotation;
							UTexture* Texture   = Actor->Texture;
							for( UCTVE_MultiMesh* Mesh=(UCTVE_MultiMesh*)Actor->MultiMesh->Next; Mesh && !Mesh->bDeleted; Mesh=(UCTVE_MultiMesh*)Mesh->Next )
							{
								Actor->DrawScale = Mesh->DrawScale;
								Actor->Location  = Mesh->Location;
								Actor->AxisScale = Mesh->AxisScale;
								Actor->Rotation  = Mesh->Rotation;
								Actor->Texture   = Mesh->Texture;
								new(GDynMem)FDynamicSprite( Frame, 0, Actor, Mesh );
							}
							Actor->DrawScale = DrawScale;
							Actor->Location  = Location;
							Actor->AxisScale = AxisScale;
							Actor->Rotation  = Rotation;
							Actor->Texture   = Texture;
						}
						else new(GDynMem)FDynamicSprite( Frame, 0, Actor, NULL );
					}
					else if( Frame->Level->BrushTracker )
					{
						Frame->Level->BrushTracker->Update( Actor );
					}
				}
			}
			if
			(	(Actor->LightType)
			&&	(!(Actor->bStatic || Actor->bNoDelete) || Actor->bDynamicLight)
			&&	(Actor->LightBrightness)
			&&	(Actor->LightRadius) )
			{
				// A moving light, if any of it can be in view.
				FLOAT MaxRadius = Max( Actor->WorldLightRadius(), Actor->WorldVolumetricRadius() );
				int i;
				for( i=0; i<4; i++ )
					if( Frame->ViewPlanes[i].PlaneDot(Actor->Location) < -MaxRadius )
						break;
				if( i==4 )
				{
					UBOOL IsVolumetric = Actor->Region.Zone->bFogZone && Actor->VolumeRadius && Actor->VolumeBrightness;
					for( i=0; IsVolumetric && i<4; i++ )
						if( Frame->ViewPlanes[i].PlaneDot(Actor->Location) < -Actor->WorldVolumetricRadius() )
							IsVolumetric = 0;
					new(GDynMem)FDynamicLight( 0, Actor, IsVolumetric, 0 );
					STAT(GStat.DynLightActors++);
				}
			}
		}
	}
	STAT(unclock(GStat.FilterTime));
	unguard;
}

/*-----------------------------------------------------------------------------
	FDynamicItem.
-----------------------------------------------------------------------------*/

// The first item of a node puts it on the list of nodes to clean up.
FDynamicItem::FDynamicItem( INT iNode )
{
	if( !GRender->DynamicsCache[iNode].Dynamics[0] && !GRender->DynamicsCache[iNode].Dynamics[1] )
		GRender->PostDynamics[GRender->NumPostDynamics++] = &GRender->DynamicsCache[iNode];
}

/*-----------------------------------------------------------------------------
	FDynamicSprite.
-----------------------------------------------------------------------------*/

// Works out an actor's place on the screen and starts filtering it.
FDynamicSprite::FDynamicSprite( FSceneNode* Frame, INT iNode, AActor* InActor, UCTVE_MultiMesh* InMultiMesh )
:	FDynamicItem	( iNode )
,	SpanBuffer		( NULL )
,	RenderNext		( NULL )
,	Actor			( InActor )
,	Volumetrics		( NULL )
,	LeafLights		( NULL )
,	ShadowWedges		( 0 )
,	ShadowSamples		( 0 )
,	ShadowVerts		( 0 )
,	MultiMeshes		( NULL )
,	MultiMesh		( InMultiMesh )
{
	guardSlow(FDynamicSprite::FDynamicSprite);

	UBOOL Visible = 0;
	if( Actor->MultiMesh && (Actor->MultiMesh->Next || Actor->bMultiMeshRenderInitial) && !Actor->bMultiMeshSlowFilter )
	{
		// All instances together: the box around those in view.
		INT       MinX = Frame->X;
		INT       MinY = Frame->Y;
		FLOAT     TotalZ    = 0.f;
		INT       MaxX = 0, MaxY = 0, Count = 0;
		FLOAT     DrawScale = Actor->DrawScale;
		FVector   Location  = Actor->Location;
		FVector   AxisScale = Actor->AxisScale;
		FRotator  Rotation  = Actor->Rotation;
		UTexture* Texture   = Actor->Texture;
		for( UCTVE_MultiMesh* Mesh=(UCTVE_MultiMesh*)Actor->MultiMesh->Next; Mesh && !Mesh->bDeleted; Mesh=(UCTVE_MultiMesh*)Mesh->Next )
		{
			Actor->DrawScale = Mesh->DrawScale;
			Actor->Location  = Mesh->Location;
			Actor->AxisScale = Mesh->AxisScale;
			Actor->Rotation  = Mesh->Rotation;
			Actor->Texture   = Mesh->Texture;
			if( Setup( Frame ) )
			{
				if( X1<MinX )
					MinX = X1;
				if( X2>MaxX )
					MaxX = X2;
				if( Y1<MinY )
					MinY = Y1;
				if( Y2>MaxY )
					MaxY = Y2;
				FDynamicMultiMesh* Instance = new(GDynMem)FDynamicMultiMesh( MultiMeshes );
				Instance->Persp     = Persp;
				Instance->ScreenX   = ScreenX;
				Instance->ScreenY   = ScreenY;
				Instance->Z         = Z;
				MultiMeshes         = Instance;
				Instance->MultiMesh = Mesh;
				TotalZ += Z;
				Visible = 1;
				Count++;
			}
		}
		Actor->DrawScale = DrawScale;
		Actor->Location  = Location;
		Actor->AxisScale = AxisScale;
		Actor->Rotation  = Rotation;
		Actor->Texture   = Texture;
		if( Actor->bMultiMeshRenderInitial && Setup( Frame ) )
		{
			if( X1<MinX )
				MinX = X1;
			if( X2>MaxX )
				MaxX = X2;
			if( Y1<MinY )
				MinY = Y1;
			if( Y2>MaxY )
				MaxY = Y2;
			TotalZ += Z;
			Visible = 1;
			Count++;
		}
		if( Visible )
		{
			X1 = MinX;
			X2 = MaxX;
			Y1 = MinY;
			Y2 = MaxY;
			if( Actor->MultiMesh->bAlwaysVisible )
				Z = 8.f;
			else
				Z = TotalZ / Count;
		}
	}
	else Visible = Setup( Frame );

	if( Visible )
	{
		// First in the node's list, to be filtered next.
		FilterNext = GRender->Dynamic( iNode, 0 );
		GRender->Dynamic( iNode, 0 ) = this;

		// The box on the screen, at the sprite's depth.
		FLOAT FloatX1 = X1;
		FLOAT FloatX2 = X2;
		FLOAT FloatY1 = Y1;
		FLOAT FloatY2 = Y2;

		FLOAT PlaneZRD = Z * Frame->RProj.Z;
		FLOAT PlaneX1  = PlaneZRD * (FloatX1 - Frame->FX2);
		FLOAT PlaneX2  = PlaneZRD * (FloatX2 - Frame->FX2);
		FLOAT PlaneY1  = PlaneZRD * (FloatY1 - Frame->FY2);
		FLOAT PlaneY2  = PlaneZRD * (FloatY2 - Frame->FY2);

		// Its corners in the world.
		ProxyVerts[0].Point = FVector(PlaneX1, PlaneY1, Z).TransformPointBy( Frame->Uncoords );
		ProxyVerts[1].Point = FVector(PlaneX2, PlaneY1, Z).TransformPointBy( Frame->Uncoords );
		ProxyVerts[2].Point = FVector(PlaneX2, PlaneY2, Z).TransformPointBy( Frame->Uncoords );
		ProxyVerts[3].Point = FVector(PlaneX1, PlaneY2, Z).TransformPointBy( Frame->Uncoords );

		ProxyVerts[0].ScreenX = FloatX1; ProxyVerts[0].ScreenY = FloatY1;
		ProxyVerts[1].ScreenX = FloatX2; ProxyVerts[1].ScreenY = FloatY1;
		ProxyVerts[2].ScreenX = FloatX2; ProxyVerts[2].ScreenY = FloatY2;
		ProxyVerts[3].ScreenX = FloatX1; ProxyVerts[3].ScreenY = FloatY2;

		// Rasterize it, to be cut up on the way down.
		check(Y1>=0);
		check(Y2<=Frame->Y);
		check(Y1<Y2);
		FRasterPoly* Raster = (FRasterPoly*)New<BYTE>(GDynMem,sizeof(FRasterPoly) + (Y2-Y1)*sizeof(FRasterSpan));
		Raster->StartY      = Y1;
		Raster->EndY        = Y2;

		FRasterSpan* Line = &Raster->Lines[0];
		for( INT i=Raster->StartY; i<Raster->EndY; i++ )
		{
			Line->X[0] = X1;
			Line->X[1] = X2;
			Line++;
		}

		// The first chunk goes on the list being filtered.
		new(GDynMem)FDynamicChunk( iNode, this, Raster );
	}
	STAT(GStat.NumSprites++);
	unguardSlow;
}

// Finds the part of the screen the actor takes up, and its depth. Returns
// whether there is anything to draw.
UBOOL FDynamicSprite::Setup( FSceneNode* Frame )
{
	guardSlow(FDynamicSprite::Setup);

	if( Actor->DrawType==DT_Sprite || Actor->DrawType==DT_SpriteAnimOnce || (Frame->Viewport->Actor->ShowFlags & SHOW_ActorIcons) )
	{
		// A sprite.
		FLOAT     DrawScale = Actor->DrawScale;
		UTexture* Texture   = Actor->Texture;
		if( Frame->Viewport->Actor->ShowFlags & SHOW_ActorIcons )
		{
			DrawScale = 1.0;
			if( !Texture )
				Texture = GetDefault<AActor>()->Texture;
		}
		if( !Texture )
			return 0;

		Z = ((Actor->Location - Frame->Coords.Origin) | Frame->Coords.ZAxis) - 32.f;
		if( !Frame->Viewport->IsOrtho() )
		{
			if( Z<-64.f )
				return 0;
			if( Frame->FarPlane.W!=0.0 && 100.f-Frame->FarPlane.W<Z )
				return 0;
		}

		if( !GRender->Project( Frame, Actor->Location, ScreenX, ScreenY, &Persp ) )
			return 0;

		// X extent.
		FLOAT XSize = Persp * (DrawScale * Texture->USize);
		X1          = appRound(appCeil(ScreenX-XSize/2));
		X2          = appRound(appCeil(ScreenX+XSize/2));
		if( X1 > X2 )
		{
			Exchange( X1, X2 );
		}
		if( X1 < 0 )
		{
			X1 = 0;
			if( X2 < 0 )
				X2 = 0;
		}
		if( X2 > Frame->X )
		{
			X2 = Frame->X;
			if( X1 > Frame->X )
				X1 = Frame->X;
		}
		if( X2<=0 || X1>=Frame->X-1 )
			return 0;

		// Y extent.
		FLOAT YSize = Persp * (DrawScale * Texture->VSize);
		Y1          = appRound(appCeil(ScreenY-YSize/2));
		Y2          = appRound(appCeil(ScreenY+YSize/2));
		if( Y1 > Y2 )
		{
			Exchange( Y1, Y2 );
		}
		if( Y1 < 0 )
		{
			Y1 = 0;
			if( Y2 < 0 )
				Y2 = 0;
		}
		if( Y2 > Frame->Y )
		{
			Y2 = Frame->Y;
			if( Y1 > Frame->Y )
				Y1 = Frame->Y;
		}
		if( Y2<=0 || Y1>=Frame->Y || Y1>=Y2 )
			return 0;

		Z += 32.f;
		return 1;
	}
	else if( Actor->DrawType==DT_Mesh && Actor->Mesh )
	{
		// A mesh. A tall one's depth is that of its middle, or of the nearer
		// end when the middle is behind the viewer.
		if( Actor->CollisionHeight>100.f && !Frame->Viewport->IsOrtho() )
		{
			FVector Bottom = Actor->Location;
			FVector Top    = Actor->Location;
			Top.Z    += Actor->CollisionHeight;
			Bottom.Z -= Actor->CollisionHeight;
			FLOAT TopZ    = ((Top    - Frame->Coords.Origin) | Frame->Coords.ZAxis) - 32.f;
			FLOAT BottomZ = ((Bottom - Frame->Coords.Origin) | Frame->Coords.ZAxis) - 32.f;
			Z = (TopZ + BottomZ) * 0.5;
			if( Z<-64.f )
			{
				Z = Max( TopZ, BottomZ );
				if( Z<-64.f )
					return 0;
			}
		}
		else
		{
			Z = ((Actor->Location - Frame->Coords.Origin) | Frame->Coords.ZAxis) - 32.f;
			if( Z<-64.f && !Frame->Viewport->IsOrtho() )
				return 0;
		}
		if( Frame->FarPlane.W!=0.0 && 100.f-Frame->FarPlane.W<Z && !Frame->Viewport->IsOrtho() )
			return 0;

		// What the player carries is drawn right after the player.
		if( Actor->IsA(ACTVE_PlayerPawn::StaticClass()) )
		{
			if( Z<0.0 )
				Z = 1.f;
			GPlayerZ = (INT)Z;
		}
		else if( Actor->Owner && Actor->Owner->IsA(ACTVE_PlayerPawn::StaticClass()) && GPlayerZ!=-1 && !Frame->Viewport->RenDev->SpanBased )
		{
			Z = GPlayerZ - 1.0;
		}

		// Bounding box.
		FScreenBounds ScreenBounds;
		FBox Bounds = Actor->Mesh->GetRenderBoundingBox( Actor, 0 );
		if( !GRender->BoundVisible( Frame, &Bounds, NULL, ScreenBounds ) )
			return 0;

		X1 = (INT)ScreenBounds.MinX;
		X2 = (INT)ScreenBounds.MaxX;
		Y1 = (INT)ScreenBounds.MinY;
		Y2 = (INT)ScreenBounds.MaxY;
		return Y1<Y2;
	}
	else return 0;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FDynamicChunk.
-----------------------------------------------------------------------------*/

FDynamicChunk::FDynamicChunk( INT iNode, FDynamicSprite* InSprite, FRasterPoly* InRaster )
:	FDynamicItem	( iNode )
,	Raster			( InRaster )
,	Sprite			( InSprite )
{
	guardSlow(FDynamicChunk::FDynamicChunk);

	// First in the node's list, to be filtered next.
	FilterNext = GRender->Dynamic( iNode, 0 );
	GRender->Dynamic( iNode, 0 ) = this;

	STAT(GStat.NumChunks++);
	unguardSlow;
}

// Passes the chunk on to the sides of the node's plane it is on, cut in two
// if need be.
void FDynamicChunk::Filter( UViewport* Viewport, FSceneNode* Frame, INT iNode, INT Outside )
{
	guardSlow(FDynamicChunk::Filter);
	FBspNode& Node = Frame->Level->Model->Nodes(iNode);

	FRasterPoly *FrontRaster, *BackRaster;

	// Which sides the four corners are on.
	INT Front=0, Back=0;
	FLOAT Dist[4];
	for( INT i=0; i<4; i++ )
	{
		Dist[i] = Node.Plane.PlaneDot( Sprite->ProxyVerts[i].Point );
		Front  += Dist[i] > +0.01;
		Back   += Dist[i] < -0.01;
	}
	if( Front && Back )
	{
		// Where the plane crosses the sprite's edges on the screen.
		FTransform	Intersect[4];
		FTransform* I  = &Intersect         [0];
		FTransform* V1 = &Sprite->ProxyVerts[3];
		FTransform* V2 = &Sprite->ProxyVerts[0];
		FLOAT*      D1 = &Dist              [3];
		FLOAT*      D2 = &Dist              [0];
		INT         NumInt = 0;

		INT i;
		for( i=0; i<4; i++ )
		{
			if( (*D1)*(*D2) < 0.0 )
			{
				FLOAT Alpha = *D1 / (*D1 - *D2);
				I->ScreenX  = V1->ScreenX + Alpha * (V2->ScreenX - V1->ScreenX);
				I->ScreenY  = V1->ScreenY + Alpha * (V2->ScreenY - V1->ScreenY);

				I++;
				NumInt++;
			}
			V1 = V2++;
			D1 = D2++;
		}
		if( NumInt < 2 )
			goto NoSplit;

		INT Size    = sizeof(FRasterPoly) + (Raster->EndY - Raster->StartY) * sizeof(FRasterSpan);
		FrontRaster = (FRasterPoly*)New<BYTE>(GDynMem,Size);
		BackRaster  = (FRasterPoly*)New<BYTE>(GDynMem,Size);

		// The first crossing is the upper one.
		if( Intersect[0].ScreenY > Intersect[1].ScreenY )
			Exchange( Intersect[0], Intersect[1] );
		INT Y0 = Max( appFloor(Intersect[0].ScreenY), (INT)Raster->StartY );
		INT Y1 = Min( appFloor(Intersect[1].ScreenY), (INT)Raster->EndY   );
		if( Y0>Y1 )
			goto NoSplit;

		// Above the first crossing.
		FRasterPoly* TopRaster = NULL;
		if( Y0 > Raster->StartY )
		{
			if( Dist[0] >= 0 ) TopRaster = FrontRaster;
			else               TopRaster = BackRaster;
		}

		// Below the second.
		FRasterPoly* BottomRaster = NULL;
		if( Y1 < Raster->EndY )
		{
			if( Dist[2] >= 0 ) BottomRaster = FrontRaster;
			else               BottomRaster = BackRaster;
		}

		// Left and right between them.
		FRasterPoly *LeftRaster, *RightRaster;
		if( Intersect[1].ScreenX >= Intersect[0].ScreenX )
		{
			if( Dist[1] >= 0.0 ) {LeftRaster = BackRaster;  RightRaster = FrontRaster;}
			else                 {LeftRaster = FrontRaster; RightRaster = BackRaster; }
		}
		else
		{
			if( Dist[0] >= 0.0 ) {LeftRaster = FrontRaster; RightRaster = BackRaster; }
			else                 {LeftRaster = BackRaster;  RightRaster = FrontRaster;}
		}

		LeftRaster->StartY = Y0; RightRaster->StartY = Y0;
		LeftRaster->EndY   = Y1; RightRaster->EndY   = Y1;

		if( TopRaster )
		{
			TopRaster->StartY = Raster->StartY;

			FRasterSpan* SourceLine = &Raster->Lines   [0];
			FRasterSpan* Line       = &TopRaster->Lines[0];
			for( i=TopRaster->StartY; i<Y0; i++ )
				*Line++ = *SourceLine++;
		}

		if( BottomRaster )
		{
			BottomRaster->EndY = Raster->EndY;

			FRasterSpan* SourceLine = &Raster->Lines      [Y1 - Raster->StartY];
			FRasterSpan* Line       = &BottomRaster->Lines[Y1 - BottomRaster->StartY];
			for( i=Y1; i<BottomRaster->EndY; i++ )
				*Line++ = *SourceLine++;
		}

		if( Y1 != Y0 )
		{
			// Cut each line between the crossings.
			FLOAT FloatYAdjust = (FLOAT)Y0 + 1.0 - Intersect[0].ScreenY;
			FLOAT FloatFixDX   = 65536.0 * (Intersect[1].ScreenX - Intersect[0].ScreenX) / (Intersect[1].ScreenY - Intersect[0].ScreenY);
			INT   FixDX        = (INT)FloatFixDX;
			INT   FixX         = (INT)(65536.0 * Intersect[0].ScreenX + FloatFixDX * FloatYAdjust);

			if( Raster->StartY > Y0 )
			{
				FixX  += (Raster->StartY-Y0) * FixDX;
				Y0     = Raster->StartY;
			}
			if( Raster->EndY < Y1 )
			{
				Y1     = Raster->EndY;
			}

			FRasterSpan* SourceLine = &Raster->Lines     [Y0 - Raster->StartY];
			FRasterSpan* LeftLine   = &LeftRaster->Lines [Y0 - LeftRaster->StartY];
			FRasterSpan* RightLine  = &RightRaster->Lines[Y0 - RightRaster->StartY];

			while( Y0++ < Y1 )
			{
				*LeftLine  = *SourceLine;
				*RightLine = *SourceLine;

				INT X = Unfix(FixX);
				if( X < LeftLine ->X[1] ) LeftLine ->X[1] = X;
				if( X > RightLine->X[0] ) RightLine->X[0] = X;

				FixX       += FixDX;
				SourceLine ++;
				LeftLine   ++;
				RightLine  ++;
			}
		}

		// Nothing left of one of them?
		if( BackRaster->EndY <= BackRaster->StartY )
			BackRaster = NULL;
		if( FrontRaster->EndY <= FrontRaster->StartY )
			FrontRaster = NULL;
	}
	else
	{
		NoSplit:
		FrontRaster = BackRaster = Raster;
	}

	// Pass them on.
	INT CSG = Node.IsCsg();
	if( Front && FrontRaster )
	{
		if( Node.iFront != INDEX_NONE )
			new(GDynMem)FDynamicChunk( Node.iFront, Sprite, FrontRaster );
		else if( Outside || CSG )
			new(GDynMem)FDynamicFinalChunk( iNode, Sprite, FrontRaster, 0 );
	}
	if( Back && BackRaster )
	{
		if( Node.iBack != INDEX_NONE )
			new(GDynMem)FDynamicChunk( Node.iBack, Sprite, BackRaster );
		else if( Outside && !CSG )
			new(GDynMem)FDynamicFinalChunk( iNode, Sprite, BackRaster, 1 );
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FDynamicFinalChunk.
-----------------------------------------------------------------------------*/

// Adds the chunk to its leaf's list, the nearest first.
FDynamicFinalChunk::FDynamicFinalChunk( INT iNode, FDynamicSprite* InSprite, FRasterPoly* InRaster, INT IsBack )
:	FDynamicItem	( iNode )
,	Raster			( InRaster )
,	Sprite			( InSprite )
{
	guardSlow(FDynamicFinalChunk::FDynamicFinalChunk);

	Z = InSprite->Z;

	FDynamicItem** Item;
	for( Item=&GRender->Dynamic( iNode, IsBack ); *Item && (*Item)->Z<Z; Item=&(*Item)->FilterNext );
	FilterNext = *Item;
	*Item      = this;

	STAT(GStat.NumFinalChunks++);
	unguardSlow;
}

// Adds what can be seen of the chunk to its sprite's span buffer. The first
// piece puts the sprite on the list to draw.
void FDynamicFinalChunk::PreRender( UViewport* Viewport, FSceneNode* Frame, FSpanBuffer* SpanBuffer, INT iNode, FVolActorLink* Volumetrics )
{
	guardSlow(FDynamicFinalChunk::PreRender);
	UBOOL Drawn=0;
	if( !Sprite->SpanBuffer )
	{
		Sprite->SpanBuffer = New<FSpanBuffer>(GDynMem);
		Sprite->SpanBuffer->AllocIndex( Raster->StartY, Raster->EndY, &GDynMem );

		if( Sprite->SpanBuffer->CopyFromRaster( *SpanBuffer, Raster->StartY, Raster->EndY, (FRasterSpan*)Raster->Lines ) )
		{
			STAT(GStat.ChunksDrawn++);
			Drawn              = 1;
			Sprite->RenderNext = Frame->Sprite;
			Frame->Sprite      = Sprite;
		}
		else
		{
			Sprite->SpanBuffer->Release();
			Sprite->SpanBuffer = NULL;
		}
	}
	else
	{
		FMemMark Mark(GMem);
		FSpanBuffer* Span = New<FSpanBuffer>(GMem);
		Span->AllocIndex( Raster->StartY, Raster->EndY, &GMem );
		if( Span->CopyFromRaster( *SpanBuffer, Raster->StartY, Raster->EndY, (FRasterSpan*)Raster->Lines ) )
		{
			Drawn = 1;
			Sprite->SpanBuffer->MergeWith( *Span );
			STAT(GStat.ChunksDrawn++);
		}
		Mark.Pop();
	}

	// The fog lights of this leaf shine on the sprite.
	if( Drawn )
	{
		for( ; Volumetrics; Volumetrics=Volumetrics->Next )
		{
			if( Volumetrics->Volumetric )
			{
				FActorLink* Link;
				for( Link=Sprite->Volumetrics; Link; Link=Link->Next )
					if( Link->Actor==Volumetrics->Actor )
						break;
				if( !Link )
					Sprite->Volumetrics = new(GDynMem)FActorLink( Volumetrics->Actor, Sprite->Volumetrics );
			}
		}
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	FDynamicLight.
-----------------------------------------------------------------------------*/

FDynamicLight::FDynamicLight( INT iNode, AActor* InActor, UBOOL InIsVol, UBOOL InHitLeaf )
:	FDynamicItem	( iNode )
,	Actor			( InActor )
,	IsVol			( InIsVol )
,	HitLeaf			( InHitLeaf )
{
	guardSlow(FDynamicLight::FDynamicLight);

	// First in the node's list, to be filtered next.
	FilterNext = GRender->Dynamic( iNode, 0 );
	GRender->Dynamic( iNode, 0 ) = this;

	STAT(GStat.NumMovingLights++);
	unguardSlow;
}

// Lights the node's surfaces and leaves that are in reach, and passes the
// light on.
void FDynamicLight::Filter( UViewport* Viewport, FSceneNode* Frame, INT iNode, INT Outside )
{
	guardSlow(FDynamicLight::Filter);

	FBspNode& Node = Viewport->Actor->GetLevel()->Model->Nodes(iNode);
	FLOAT Dist   = Node.Plane.PlaneDot( Actor->Location );
	FLOAT Radius = Actor->WorldLightRadius();
	if( Dist > -Radius )
	{
		// The front.
		UBOOL ThisHitLeaf=HitLeaf;
		if( !HitLeaf )
		{
			INT iLeaf=Node.iLeaf[1];
			if( iLeaf!=INDEX_NONE )
			{
				if( !GRender->LeafLights[iLeaf] )
					GRender->DynLightLeaves[GRender->NumDynLightLeaves++] = iLeaf;
				GRender->LeafLights[iLeaf] = new(GMem)FVolActorLink( Frame->Coords, Actor, GRender->LeafLights[iLeaf], IsVol && Dist>-Actor->WorldVolumetricRadius() );
				ThisHitLeaf=1;
			}
		}
		if( Node.iFront!=INDEX_NONE )
			new(GDynMem)FDynamicLight( Node.iFront, Actor, IsVol && Dist>-Actor->WorldVolumetricRadius(), ThisHitLeaf );

		// The surfaces on the plane.
		if( Dist < Radius )
		{
			for( INT iPlane=iNode; iPlane!=INDEX_NONE; iPlane = Viewport->Actor->GetLevel()->Model->Nodes(iPlane).iPlane )
			{
				FBspNode&       Node  = Viewport->Actor->GetLevel()->Model->Nodes(iPlane);
				FBspSurf&       Surf  = Viewport->Actor->GetLevel()->Model->Surfs(Node.iSurf);
				FLightMapIndex* Index = Viewport->Actor->GetLevel()->Model->GetLightMapIndex(Node.iSurf);

				if
				(	(Index)
				&&	(GRender->NumDynLightSurfs < URender::MAX_DYN_LIGHT_SURFS)
				&&	(Actor->bSpecialLit ? (Surf.PolyFlags&PF_SpecialLit) : !(Surf.PolyFlags&PF_SpecialLit)) )
				{
					// Each light once.
					FActorLink* Link;
					for( Link=GRender->SurfLights[Node.iSurf]; Link; Link=Link->Next )
						if( Link->Actor == Actor )
							break;
					if( !Link )
					{
						if( !GRender->SurfLights[Node.iSurf] )
							GRender->DynLightSurfs[GRender->NumDynLightSurfs++] = Node.iSurf;
						GRender->SurfLights[Node.iSurf] = new(GMem)FActorLink( Actor, GRender->SurfLights[Node.iSurf] );
					}
				}
			}
		}
	}
	if( Dist < Radius )
	{
		// The back.
		UBOOL ThisHitLeaf=HitLeaf;
		if( !HitLeaf )
		{
			INT iLeaf=Node.iLeaf[0];
			if( iLeaf!=INDEX_NONE )
			{
				if( !GRender->LeafLights[iLeaf] )
					GRender->DynLightLeaves[GRender->NumDynLightLeaves++] = iLeaf;
				GRender->LeafLights[iLeaf] = new(GMem)FVolActorLink( Frame->Coords, Actor, GRender->LeafLights[iLeaf], IsVol && Dist<Actor->WorldVolumetricRadius() );
				ThisHitLeaf=1;
			}
		}
		if( Node.iBack!=INDEX_NONE )
			new(GDynMem)FDynamicLight( Node.iBack, Actor, IsVol && Dist<Actor->WorldVolumetricRadius(), ThisHitLeaf );
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

// The poly flags an actor's own settings stand for.
static DWORD GetPolyFlags( FSceneNode* Frame, AActor* Owner )
{
	guard(GetPolyFlags);
	DWORD PolyFlags=0;

	if     ( Owner->Style==STY_Masked      ) PolyFlags |= PF_Masked;
	else if( Owner->Style==STY_Translucent ) PolyFlags |= PF_Translucent;
	else if( Owner->Style==STY_Modulated   ) PolyFlags |= PF_Modulated;
	else if( Owner->Style==STY_Blended     ) PolyFlags |= PF_CloudWavy;
	else if( Owner->Style==STY_Subtractive ) PolyFlags |= 0x20000000;

	if     ( Owner->bNoSmooth              ) PolyFlags |= PF_NoSmooth;
	if     ( Owner->bSelected && GIsEditor ) PolyFlags |= PF_Selected;
	if     ( Owner->bMeshEnviroMap         ) PolyFlags |= PF_Environment;
	if     (!Owner->bMeshCurvy             ) PolyFlags |= PF_Flat;
	if     ( Owner->bUnlit || Owner->Region.ZoneNumber==0 || Frame->Viewport->Actor->RendMap!=REN_DynLight || Frame->Viewport->GetOuterUClient()->NoLighting ) PolyFlags |= PF_Unlit;

	return PolyFlags;
	unguard;
}

// Gives poly flags the blending of another style.
void GetPolyFlags2( DWORD& PolyFlags, INT Style )
{
	guard(GetPolyFlags2);
	PolyFlags &= ~(PF_Masked | PF_Translucent | PF_Modulated | PF_CloudWavy | 0x20000000);
	if     ( Style==STY_Masked      ) PolyFlags |= PF_Masked;
	else if( Style==STY_Translucent ) PolyFlags |= PF_Translucent;
	else if( Style==STY_Modulated   ) PolyFlags |= PF_Modulated;
	else if( Style==STY_Blended     ) PolyFlags |= PF_CloudWavy;
	else if( Style==STY_Subtractive ) PolyFlags |= 0x20000000;
	unguard;
}

// Draws one instance of a multi-mesh.
void URender::DrawActorSpriteMM( FSceneNode* Frame, FDynamicSprite* Sprite, UCTVE_MultiMesh* MultiMesh )
{
	guard(URender::DrawActorSpriteMM);
	AActor* Actor = Sprite->Actor;
	Actor->DrawScale   = MultiMesh->DrawScale;
	Actor->LifeSpan    = MultiMesh->LifeSpan;
	Actor->ScaleGlow   = MultiMesh->ScaleGlow;
	Actor->Location    = MultiMesh->Location;
	Actor->AxisScale   = MultiMesh->AxisScale;
	Actor->Rotation    = MultiMesh->Rotation;
	Actor->Texture     = MultiMesh->Texture;
	Actor->ColorFilter = MultiMesh->ColorFilter;
	Actor->Style       = MultiMesh->Style;
	DrawActorSprite( Frame, Sprite );
	unguard;
}

// Draws a sprite's actor.
void URender::DrawActorSprite( FSceneNode* Frame, FDynamicSprite* Sprite )
{
	guard(URender::DrawActorSprite);
	PUSH_HIT(Frame,HActor(Sprite->Actor));
	DWORD PolyFlags = GetPolyFlags(Frame,Sprite->Actor);

	if
	(	(Sprite->Actor->DrawType==DT_Sprite || Sprite->Actor->DrawType==DT_SpriteAnimOnce || (Frame->Viewport->Actor->ShowFlags & SHOW_ActorIcons))
	&&	(Sprite->Actor->Texture) )
	{
		// A sprite.
		guard(DrawSprite);
		FPlane    Color     = (GIsEditor && Sprite->Actor->bSelected) ? FPlane(.5f,.9f,.5f,0) : FPlane(Sprite->Actor->ColorFilter.X,Sprite->Actor->ColorFilter.Y,Sprite->Actor->ColorFilter.Z,0);
		UTexture* Texture   = Sprite->Actor->Texture;
		FLOAT     DrawScale = Sprite->Actor->DrawScale;
		UTexture* SavedNext = NULL;
		UTexture* SavedCur  = NULL;
		if( Sprite->Actor->ScaleGlow!=1.0 )
		{
			Color *= Sprite->Actor->ScaleGlow;
			if( Color.X>1.0 ) Color.X=1.0;
			if( Color.Y>1.0 ) Color.Y=1.0;
			if( Color.Z>1.0 ) Color.Z=1.0;
		}
		if( Sprite->Actor->DrawType==DT_SpriteAnimOnce )
		{
			// One frame of the animation, which must not run on by itself.
			INT Count=1;
			for( UTexture* Test=Texture->AnimNext; Test && Test!=Texture; Test=Test->AnimNext )
				Count++;
			INT Num = Clamp( appFloor(Sprite->Actor->LifeFraction()*Count), 0, Count-1 );
			while( Num-- > 0 )
				Texture = Texture->AnimNext;
			SavedNext         = Texture->AnimNext;
			SavedCur          = Texture->AnimCur;
			Texture->AnimNext = NULL;
			Texture->AnimCur  = NULL;
		}
		if( Frame->Viewport->Actor->ShowFlags & SHOW_ActorIcons )
		{
			DrawScale = 1.0;
			if( !Texture )
				Texture = GetDefault<AActor>()->Texture;
		}
		FLOAT XScale = Sprite->Persp * DrawScale * Texture->USize;
		FLOAT YScale = Sprite->Persp * DrawScale * Texture->VSize;
		if( Texture ) Frame->Viewport->Canvas->DrawIcon
		(
			Texture->Get( Frame->Viewport->CurrentTime ),
			Sprite->ScreenX - XScale/2,
			Sprite->ScreenY - YScale/2,
			XScale,
			YScale,
			Sprite->SpanBuffer,
			Sprite->Z,
			Color,
			FPlane(0,0,0,0),
			PolyFlags | PF_TwoSided | Texture->PolyFlags
		);
		if( Sprite->Actor->DrawType==DT_SpriteAnimOnce )
		{
			Texture->AnimNext = SavedNext;
			Texture->AnimCur  = SavedCur;
		}
		unguard;
	}
	else if
	(	Sprite->Actor->DrawType==DT_Mesh
	&&	Sprite->Actor->Mesh )
	{
		// A mesh.
		guard(DrawMesh);
		if( Frame->Viewport->Actor->RendMap==REN_Polys || Frame->Viewport->Actor->RendMap==REN_PolyCuts || Frame->Viewport->Actor->RendMap==REN_Zones || Frame->Viewport->Actor->RendMap==REN_Wire )
			PolyFlags |= PF_FlatShaded;
		DrawMesh
		(
			Sprite,
			Frame,
			Sprite->Actor,
			Sprite->Actor,
			Sprite->SpanBuffer,
			Sprite->Actor->Region.Zone,
			Frame->Coords,
			Sprite->LeafLights,
			Sprite->Volumetrics,
			PolyFlags
		);
		unguard;
	}
	if( !Sprite->Actor->bHidden )
		Sprite->Actor->LastRenderTime = Frame->Level->TimeSeconds;
	POP_HIT(Frame);
	unguard;
}

// Draws an actor on its own, without occlusion and without its shadow.
void URender::DrawActor( FSceneNode* Frame, AActor* Actor )
{
	guard(URender::DrawActor);
	FDynamicSprite Sprite( Actor );
	if( Sprite.Setup( Frame ) )
	{
		UBOOL bProjectsShadows = Actor->bProjectsShadows;
		Actor->bProjectsShadows = 0;
		Actor->C3DGetActorAnimState();
		DrawingLoneActor = 1;
		DrawActorSprite( Frame, &Sprite );
		DrawingLoneActor = 0;
		Actor->bProjectsShadows = bProjectsShadows;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
