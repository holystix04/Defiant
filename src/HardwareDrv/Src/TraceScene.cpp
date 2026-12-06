/*=============================================================================
	TraceScene.cpp: the scene ray-traced shadows are traced against (PLAN.md
	M78), as the hardware devices gather it from Render, whatever their API.

	The level's Bsp is taken once, in world space, the first time the level
	is drawn. Each mover's brush is taken once too, in the brush's own space,
	and placed again every frame. The meshes come every frame, as Render
	poses and draws them, and the lights with them. Only what stops light is
	kept: translucent, modulated and invisible surfaces, and the portals
	between zones, let it through. Masked surfaces (grates, fences, leaves)
	stop it where their textures are opaque: each is kept with where it is
	on its texture, and each masked texture with a bit for each texel, set
	where it is drawn.

	A device that traces builds what its API traces against from this, once
	a frame is drawn: nothing here depends on the API.

	Before a surface with a light map is drawn, Render gives its light map's
	lights. The shadows are taken off the light map where it is drawn, from
	the strongest of those (TRACE_SURFACE_LIGHTS), with the light model of
	UnLight.cpp, which the device's shader has.

	Before a mesh's triangles are drawn, Render gives the lights it lights
	the mesh's corners with. Each corner is lit again here, as UnLight.cpp's
	FLightManager::Light lights it, to know the share of the strongest
	(TRACE_ACTOR_LIGHTS) in its color, which the device's shader takes off
	pixel by pixel where something stands in front of them, and how far the
	color falls short of what all of them add up to.
=============================================================================*/

#include "HardwareDrv.h"

// The flags of a Bsp surface that let light through it. A masked one
// (PF_Masked) lets it through its texture's holes.
#define BSP_SEE_THROUGH		(PF_Invisible | PF_Translucent | PF_Modulated | PF_Portal)

// A mesh's, which has the game's own translucent styles too (PF_Blended
// takes PF_CloudWavy's bit, which means that only on the Bsp).
#define MESH_SEE_THROUGH	(PF_Invisible | PF_Translucent | PF_Modulated | PF_Blended | PF_Subtractive)

// The flags of a mesh's triangle whose color isn't its light, which has no
// shadows taken off it: unlit, or blended with what is behind.
#define MESH_UNSHADOWED		(PF_Invisible | PF_Unlit | PF_Translucent | PF_Modulated | PF_Blended | PF_Subtractive)

// How close the first corner of two meshes of one actor must be for them to
// be the same mesh, drawn twice (seen in a mirror, say).
#define SAME_MESH_DISTANCE	0.01f

//
// Whether a light's effect is one the shadows are traced for: those whose
// shape stays (UnLight.cpp's spatial_None, Spotlight, NonIncidence, Shell
// and Cylinder, and the effects that only flicker a little, TorchWaver and
// FireWaver). The animated ones, which sweep, wave or spin, stay unshadowed
// (PLAN.md M78).
//
static UBOOL TracedEffect( BYTE Effect )
{
	switch( Effect )
	{
		case LE_None:
		case LE_TorchWaver:
		case LE_FireWaver:
		case LE_CloudCast:
		case LE_StaticSpot:
		case LE_Warp:
		case LE_Spotlight:
		case LE_NonIncidence:
		case LE_Shell:
		case LE_Cylinder:
		case LE_Unused:
			return 1;
		default:
			return 0;
	}
}

/*-----------------------------------------------------------------------------
	Masked textures.
-----------------------------------------------------------------------------*/

//
// Whether a 4x4 block of DXT1 has its texel at X, Y opaque: it isn't where
// the block's first color isn't above its second and the texel takes the
// fourth, which is transparent black (as Direct3D's alpha test had it).
//
static UBOOL Dxt1Opaque( const BYTE* Block, INT X, INT Y )
{
	DWORD Color0 = Block[0] | (Block[1]<<8);
	DWORD Color1 = Block[2] | (Block[3]<<8);
	DWORD Texels = Block[4] | (Block[5]<<8) | (Block[6]<<16) | ((DWORD)Block[7]<<24);
	return Color0>Color1 || ((Texels >> (2*(Y*4+X))) & 3)!=3;
}

//
// The mask of a masked texture, by its index in the scene's Masks: taken
// the first time it is asked for, at the finest level of detail no bigger
// than TRACE_MASK_SIZE, in the format the device draws it in. A texel is
// opaque where the alpha test keeps it: a palette's first color is a hole,
// and so is any color whose alpha is under a half. Returns INDEX_NONE for a
// texture whose texels can't be had, which lets light through all of it.
//
INT UHardwareRenderDevice::TraceMask( UTexture* Texture )
{
	guard(UHardwareRenderDevice::TraceMask);
	if( !Texture )
		return INDEX_NONE;
	INT* Found = Trace.MaskIndex.Find( Texture );
	if( Found )
		return *Found;
	Trace.MaskIndex.Set( Texture, INDEX_NONE );

	FTextureInfo Info;
	Texture->Lock( Info, 0.0, 0, this );
	INT Level = 0;
	while( Level+1<Info.NumMips && (Info.Mips[Level]->USize>TRACE_MASK_SIZE || Info.Mips[Level]->VSize>TRACE_MASK_SIZE) )
		Level++;
	FMipmapBase* Mip = Info.NumMips>0 ? Info.Mips[Level] : NULL;
	UBOOL Known = Info.Format==TEXF_P8 ? Info.Palette!=NULL : (Info.Format==TEXF_DXT1 || Info.Format==TEXF_RGBA8);
	if( !Mip || !Mip->DataPtr || Mip->USize<=0 || Mip->VSize<=0 || !Known || Info.USize<=0 || Info.VSize<=0 )
	{
		Texture->Unlock( Info );
		return INDEX_NONE;
	}

	INT NewMask = Trace.Masks.Num();
	FTraceMask& M = *new(Trace.Masks)FTraceMask;
	M.Texture	= Texture;
	M.USize		= Mip->USize;
	M.VSize		= Mip->VSize;
	M.UTile		= Info.USize * (Info.UScale>0.f ? Info.UScale : 1.f);
	M.VTile		= Info.VSize * (Info.VScale>0.f ? Info.VScale : 1.f);
	M.Bits.AddZeroed( (M.USize*M.VSize + 31) / 32 );
	INT Opaque = 0;
	for( INT V=0; V<M.VSize; V++ )
	{
		for( INT U=0; U<M.USize; U++ )
		{
			UBOOL IsOpaque;
			if( Info.Format==TEXF_P8 )
			{
				BYTE Color	= Mip->DataPtr[V*M.USize + U];
				IsOpaque	= Color!=0 && Info.Palette[Color].A>127;
			}
			else if( Info.Format==TEXF_RGBA8 )
				IsOpaque = Mip->DataPtr[(V*M.USize + U)*4 + 3]>127;
			else
				IsOpaque = Dxt1Opaque( Mip->DataPtr + ((V/4)*((M.USize+3)/4) + U/4)*8, U&3, V&3 );
			if( IsOpaque )
			{
				INT Bit = V*M.USize + U;
				M.Bits(Bit/32) |= 1u << (Bit&31);
				Opaque++;
			}
		}
	}
	Texture->Unlock( Info );
	Trace.MaskIndex.Set( Texture, NewMask );
	debugf( NAME_Init, TEXT("%s: ray-traced shadows' mask of %s: %ix%i, %i%% opaque"),
		ApiName(), Texture->GetPathName(), M.USize, M.VSize, Opaque*100/(M.USize*M.VSize) );
	return NewMask;
	unguard;
}

// The most corners a polygon of the Bsp or a brush has (FBspNode's are the
// most).
#define TRACE_POLYGON_CORNERS	((INT)FBspNode::MAX_FINAL_VERTICES)

//
// Adds a polygon of the Bsp or a mover's brush, as a fan of its corners: a
// masked one to the masked triangles, each corner with where it is on the
// texture (or nowhere, letting light through, if its texture's mask can't
// be had), and any other to the rest. The texture's U and V are the
// distances along TextureU and TextureV from Base, panned, as Render maps
// it (UnRender.cpp, DrawFrame).
//
static void AddTracePolygon
(
	UHardwareRenderDevice* RenDev, FTraceGeometry& G, const DWORD* Corners, INT NumCorners,
	DWORD PolyFlags, UTexture* Texture, const FVector& Base, const FVector& TextureU, const FVector& TextureV, FLOAT PanU, FLOAT PanV
)
{
	INT Mask = (PolyFlags & PF_Masked) ? RenDev->TraceMask( Texture ) : INDEX_NONE;
	if( (PolyFlags & PF_Masked) && Mask==INDEX_NONE )
		return;
	if( Mask==INDEX_NONE )
	{
		for( INT j=2; j<NumCorners; j++ )
			G.AddTri( Corners[0], Corners[j-1], Corners[j], PolyFlags );
		return;
	}
	const FTraceMask& M = RenDev->Trace.Masks(Mask);
	FLOAT UV[TRACE_POLYGON_CORNERS][2];
	NumCorners = Min( NumCorners, TRACE_POLYGON_CORNERS );
	for( INT j=0; j<NumCorners; j++ )
	{
		FVector P = G.Verts(Corners[j]) - Base;
		UV[j][0] = ((P | TextureU) + PanU) / M.UTile;
		UV[j][1] = ((P | TextureV) + PanV) / M.VTile;
	}
	FTraceMaskedTri Tri;
	Tri.Mask = Mask;
	for( INT j=2; j<NumCorners; j++ )
	{
		const INT Fan[3] = { 0, j-1, j };
		for( INT k=0; k<3; k++ )
		{
			Tri.UV[k][0] = UV[Fan[k]][0];
			Tri.UV[k][1] = UV[Fan[k]][1];
		}
		G.AddMaskedTri( Corners[0], Corners[j-1], Corners[j], Tri );
	}
}

/*-----------------------------------------------------------------------------
	The level.
-----------------------------------------------------------------------------*/

//
// Takes the level's Bsp, but for its movers, and the movers' brushes.
//
void UHardwareRenderDevice::TakeTraceLevel( ULevel* Level )
{
	guard(UHardwareRenderDevice::TakeTraceLevel);
	Trace.Level = Level;
	Trace.Serial++;
	Trace.World.Empty();
	Trace.Movers.Empty();
	Trace.Masks.Empty();
	Trace.MaskIndex.Empty();
	Trace.Reported = 0;

	// The Bsp's polygons, but those the brush tracker added for the movers,
	// as fans. Each point the polygons use becomes one corner.
	UModel* Model = Level->Model;
	TArray<INT> Corner;
	Corner.Add( Model->Points.Num() );
	for( INT i=0; i<Corner.Num(); i++ )
		Corner(i) = INDEX_NONE;
	for( INT iNode=0; iNode<Model->Nodes.Num(); iNode++ )
	{
		FBspNode& Node = Model->Nodes(iNode);
		if( Node.NumVertices<3 || Node.iSurf<0 || Node.iSurf>=Model->Surfs.Num() )
			continue;
		if( Level->BrushTracker && Level->BrushTracker->SurfIsDynamic(Node.iSurf) )
			continue;
		const FBspSurf& Surf = Model->Surfs(Node.iSurf);
		DWORD PolyFlags = Surf.PolyFlags;
		if( PolyFlags & BSP_SEE_THROUGH )
			continue;
		FVert* Verts = &Model->Verts(Node.iVertPool);
		DWORD Corners[FBspNode::MAX_FINAL_VERTICES];
		INT NumCorners = Min<INT>( Node.NumVertices, ARRAY_COUNT(Corners) );
		for( INT j=0; j<NumCorners; j++ )
		{
			INT& Taken = Corner(Verts[j].pVertex);
			if( Taken==INDEX_NONE )
				Taken = Trace.World.Verts.AddItem( Model->Points(Verts[j].pVertex) );
			Corners[j] = Taken;
		}
		AddTracePolygon
		(
			this, Trace.World, Corners, NumCorners, PolyFlags, Surf.Texture,
			Model->Points(Surf.pBase), Model->Vectors(Surf.vTextureU), Model->Vectors(Surf.vTextureV), Surf.PanU, Surf.PanV
		);
	}

	// The movers.
	INT MoverTris = 0, MoverMasked = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe && Actor->IsMovingBrush() && Actor->IsA(AMover::StaticClass()) )
		{
			TakeTraceMover( (AMover*)Actor );
			MoverTris	+= Trace.Movers.Last().Geometry.NumTris();
			MoverMasked	+= Trace.Movers.Last().Geometry.NumMasked();
		}
	}

	debugf( NAME_Init, TEXT("%s: ray-traced shadows' scene for %s: %i triangles of Bsp and %i masked, %i movers with %i and %i masked, %i masked textures"),
		ApiName(), Level->GetPathName(), Trace.World.NumTris(), Trace.World.NumMasked(), Trace.Movers.Num(), MoverTris, MoverMasked, Trace.Masks.Num() );
	unguard;
}

//
// Takes a mover's brush, as fans of its polygons.
//
void UHardwareRenderDevice::TakeTraceMover( AMover* Mover )
{
	guard(UHardwareRenderDevice::TakeTraceMover);
	FTraceMover* T = new(Trace.Movers)FTraceMover;
	T->Actor	= Mover;
	T->Brush	= Mover->Brush;
	T->Visible	= 0;
	appMemzero( T->ToWorld, sizeof(T->ToWorld) );
	if( Mover->Brush->Polys )
	{
		for( INT i=0; i<Mover->Brush->Polys->Element.Num(); i++ )
		{
			FPoly& Poly = Mover->Brush->Polys->Element(i);
			if( Poly.NumVertices<3 || (Poly.PolyFlags & BSP_SEE_THROUGH) )
				continue;
			DWORD Corners[FPoly::MAX_VERTICES];
			INT NumCorners = Min<INT>( Poly.NumVertices, ARRAY_COUNT(Corners) );
			for( INT j=0; j<NumCorners; j++ )
				Corners[j] = T->Geometry.Verts.AddItem( Poly.Vertex[j] );
			AddTracePolygon
			(
				this, T->Geometry, Corners, NumCorners, Poly.PolyFlags, Poly.Texture,
				Poly.Base, Poly.TextureU, Poly.TextureV, Poly.PanU, Poly.PanV
			);
		}
	}
	unguard;
}

//
// Places the movers where they are this frame, as the brush tracker places
// their polygons, taking any that came since the level was taken.
//
void UHardwareRenderDevice::PlaceTraceMovers()
{
	guard(UHardwareRenderDevice::PlaceTraceMovers);
	for( INT i=0; i<Trace.Movers.Num(); i++ )
		Trace.Movers(i).Visible = 0;
	ULevel* Level = Trace.Level;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( !Actor || Actor->bDeleteMe || !Actor->IsMovingBrush() || !Actor->IsA(AMover::StaticClass()) )
			continue;
		AMover* Mover = (AMover*)Actor;
		FTraceMover* T = NULL;
		for( INT j=0; j<Trace.Movers.Num() && !T; j++ )
			if( Trace.Movers(j).Actor==Mover && Trace.Movers(j).Brush==Mover->Brush )
				T = &Trace.Movers(j);
		if( !T )
		{
			TakeTraceMover( Mover );
			T = &Trace.Movers.Last();
		}

		// A point P of the brush is at (P - PrePivot) through the axes of
		// PointXform, then Location.
		FModelCoords Coords;
		Mover->BuildCoords( &Coords, NULL );
		const FCoords& C  = Coords.PointXform;
		FVector Translate = Mover->Location - Mover->PrePivot.TransformVectorBy( C );
		const FVector* Rows[3] = { &C.XAxis, &C.YAxis, &C.ZAxis };
		const FLOAT Moves[3]   = { Translate.X, Translate.Y, Translate.Z };
		for( INT r=0; r<3; r++ )
		{
			T->ToWorld[r][0] = Rows[r]->X;
			T->ToWorld[r][1] = Rows[r]->Y;
			T->ToWorld[r][2] = Rows[r]->Z;
			T->ToWorld[r][3] = Moves[r];
		}
		T->Visible = !Mover->bHidden && T->Geometry.NumTris()+T->Geometry.NumMasked()>0;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Frames.
-----------------------------------------------------------------------------*/

//
// A frame starts with no meshes or lights.
//
void UHardwareRenderDevice::StartTraceFrame()
{
	Trace.FrameTaken = 0;
	Trace.MeshGeometry.Reset();
	Trace.Meshes.Empty( Trace.Meshes.Num() );
	Trace.Lights.Empty( Trace.Lights.Num() );
	Trace.LightIndex.Empty();
	Trace.LightRooms.Empty( Trace.LightRooms.Num() );
	Trace.SurfTaken = 0;
	Trace.ActorTaken = 0;
	Trace.ActorData = 0;
}

//
// Where a frame looks from, as Render projects with it: a point X, Y, Z
// ahead of the eye lands at FX15 + X * Proj.Z/Z across the scene, XB pixels
// into the frame, whose pixel centres a shader sees half a pixel on from the
// device's vertices (as UHardwareRenderDevice places them).
//
void UHardwareRenderDevice::MakeTraceView( FSceneNode* Frame, FTraceView& V )
{
	V.Origin	= Frame->Coords.Origin;
	V.XAxis		= FVector(1,0,0).TransformVectorBy( Frame->Uncoords );
	V.YAxis		= FVector(0,1,0).TransformVectorBy( Frame->Uncoords );
	V.ZAxis		= FVector(0,0,1).TransformVectorBy( Frame->Uncoords );
	V.CenterX	= Frame->XB + Frame->FX15;
	V.CenterY	= Frame->YB + Frame->FY15;
	V.ProjZ		= Frame->Proj.Z;
	V.X			= Frame->XB;
	V.Y			= Frame->YB;
	V.XL		= Frame->X;
	V.YL		= Frame->Y;
}

//
// The frame's scene is complete. The first of a level is logged, to show
// what Render gave.
//
void UHardwareRenderDevice::EndTraceFrame()
{
	guard(UHardwareRenderDevice::EndTraceFrame);
	if( Trace.Level && Trace.FrameTaken && !Trace.Reported )
	{
		INT Visible = 0;
		for( INT i=0; i<Trace.Movers.Num(); i++ )
			Visible += Trace.Movers(i).Visible;
		debugf( NAME_Init, TEXT("%s: ray-traced shadows' first frame of %s: %i lights, %i meshes with %i triangles and %i masked, %i movers shown"),
			ApiName(), Trace.Level->GetPathName(), Trace.Lights.Num(), Trace.Meshes.Num(), Trace.MeshGeometry.NumTris(), Trace.MeshGeometry.NumMasked(), Visible );
		Trace.Reported = 1;
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	URenderDevice's hooks.
-----------------------------------------------------------------------------*/

UBOOL UHardwareRenderDevice::TracesShadows()
{
	return RayTracing;
}

//
// A master frame of the level is about to be drawn: the level is taken if it
// is new, and the first in a frame places the movers and takes the lights.
// (A frame can have more than one, through UCanvas::DrawPortal.)
//
void UHardwareRenderDevice::TraceScene( FSceneNode* Frame, const FTraceLight* Lights, INT NumLights )
{
	guard(UHardwareRenderDevice::TraceScene);
	if( !InFrame )
		return;
	if( Frame->Level!=Trace.Level )
		TakeTraceLevel( Frame->Level );
	if( !Trace.FrameTaken )
	{
		Trace.FrameTaken = 1;
		PlaceTraceMovers();
		Trace.Lights.Add( NumLights );
		if( NumLights )
			appMemcpy( &Trace.Lights(0), Lights, NumLights * sizeof(FTraceLight) );
		for( INT i=0; i<NumLights; i++ )
			Trace.LightIndex.Set( Lights[i].Actor, i );
		if( RayTracedSoftShadows )
		{
			Trace.LightRooms.AddZeroed( NumLights );
			for( INT i=0; i<NumLights; i++ )
				MeasureLightRoom( Lights[i], Trace.LightRooms(i) );
		}
		MakeTraceView( Frame, Trace.View );
	}
	unguard;
}

//
// The room a light has around it for soft shadows (PLAN.md M79): up to
// TRACE_LIGHT_SIZE along each axis, less where the Bsp is nearer, with a
// little to spare, so that no part of the light is in a wall. A light that
// stays where it was keeps the room it had.
//
void UHardwareRenderDevice::MeasureLightRoom( const FTraceLight& Light, FTraceLightRoom& Room )
{
	guard(UHardwareRenderDevice::MeasureLightRoom);
	FTraceLightRoom* Known = Light.Actor ? Trace.RoomCache.Find( Light.Actor ) : NULL;
	if( Known && Known->Location==Light.Location )
	{
		Room = *Known;
		return;
	}
	const FLOAT Spare = 2.f;
	Room.Location = Light.Location;
	for( INT Axis=0; Axis<3; Axis++ )
	{
		for( INT Side=0; Side<2; Side++ )
		{
			FVector Dir( 0.f, 0.f, 0.f );
			(&Dir.X)[Axis] = Side ? 1.f : -1.f;
			FLOAT Reach = TRACE_LIGHT_SIZE + Spare;
			FCheckResult Hit( 1.f );
			if( Trace.Level && Trace.Level->Model && !Trace.Level->Model->LineCheck( Hit, NULL, Light.Location + Dir * Reach, Light.Location, FVector(0,0,0), 0 ) )
				Reach *= Hit.Time;
			(&(Side ? Room.Hi : Room.Lo).X)[Axis] = Clamp( Reach - Spare, 0.f, TRACE_LIGHT_SIZE );
		}
	}
	if( Light.Actor )
		Trace.RoomCache.Set( Light.Actor, Room );
	unguard;
}

//
// A surface with a light map is about to be drawn: the lights its light map
// was made with, for the shadows on it (TraceSurfaceShadows).
//
void UHardwareRenderDevice::TraceSurface( FSceneNode* Frame, AActor* Owner, const FTraceSurfLight* Lights, INT NumLights )
{
	guard(UHardwareRenderDevice::TraceSurface);
	Trace.SurfTaken = InFrame && Trace.FrameTaken;
	Trace.SurfOwner = Owner;
	Trace.SurfLights.Empty( NumLights );
	if( Trace.SurfTaken && NumLights>0 )
	{
		Trace.SurfLights.Add( NumLights );
		appMemcpy( &Trace.SurfLights(0), Lights, NumLights * sizeof(FTraceSurfLight) );
	}
	unguard;
}

//
// The shadows on a surface's light map: what the device's shader needs for
// them, from the lights Render gave for it, or 0 if it has none to trace.
// The strongest lights on its plane are kept: those that reach it, with an
// effect that is traced, as bright as their color says at the distance of
// the plane.
//
QWORD UHardwareRenderDevice::TraceSurfaceShadows( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )
{
	guard(UHardwareRenderDevice::TraceSurfaceShadows);
	UBOOL Taken = Trace.SurfTaken;
	Trace.SurfTaken = 0;
	if( !Taken || !InFrame || !Trace.FrameTaken || !Surface.LightMap || (Surface.PolyFlags & PF_FlatShaded) )
		return 0;

	// The plane, back in world space (Render has put its axes in the
	// frame's).
	FTraceSurface S;
	MakeTraceView( Frame, S.View );
	FVector Origin	= Facet.MapCoords.Origin.TransformPointBy( Frame->Uncoords );
	S.Normal		= Facet.MapCoords.ZAxis.TransformVectorBy( Frame->Uncoords ).SafeNormal();
	S.Mover			= INDEX_NONE;
	S.Masked		= (Surface.PolyFlags & PF_Masked)!=0;
	for( INT i=0; i<Trace.Movers.Num() && Trace.SurfOwner; i++ )
		if( Trace.Movers(i).Actor==Trace.SurfOwner )
			S.Mover = i;

	// The strongest lights, strongest first.
	FLOAT Strength[TRACE_SURFACE_LIGHTS];
	S.NumLights = 0;
	for( INT i=0; i<Trace.SurfLights.Num(); i++ )
	{
		const FTraceSurfLight& SurfLight = Trace.SurfLights(i);
		INT* Found = Trace.LightIndex.Find( SurfLight.Actor );
		if( !Found )
			continue;
		const FTraceLight& L = Trace.Lights(*Found);
		FLOAT Bright = Max( L.Color.X, Max(L.Color.Y, L.Color.Z) );
		FLOAT Dist	 = Abs( (L.Location - Origin) | S.Normal );
		if( !TracedEffect(L.Effect) || Bright<=0.f || L.Radius<=0.f || (Dist>=L.Radius && L.Effect!=LE_Cylinder) )
			continue;
		FLOAT Power = Bright * Max( 1.f - Dist/L.Radius, 0.01f );
		INT j = Min( S.NumLights, TRACE_SURFACE_LIGHTS-1 );
		if( S.NumLights==TRACE_SURFACE_LIGHTS && Power<=Strength[j] )
			continue;
		for( ; j>0 && Strength[j-1]<Power; j-- )
		{
			Strength[j]	= Strength[j-1];
			S.Lights[j]	= S.Lights[j-1];
			S.Baked[j]	= S.Baked[j-1];
		}
		Strength[j]	= Power;
		S.Lights[j]	= *Found;
		S.Baked[j]	= SurfLight.Baked;
		S.NumLights	= Min( S.NumLights+1, TRACE_SURFACE_LIGHTS );
	}
	// Without lights to trace, ambient occlusion (PLAN.md M79) still wants it.
	return S.NumLights || RayTracedAO ? TraceSurfaceData( S ) : 0;
	unguard;
}

//
// A mesh as Render posed it, in world space. The same mesh drawn again in
// the frame, as a mirror shows it, is taken once.
//
void UHardwareRenderDevice::TraceMesh( FSceneNode* Frame, AActor* Owner, const FVector* Verts, INT NumVerts, const FTraceTri* Tris, INT NumTris )
{
	guard(UHardwareRenderDevice::TraceMesh);
	if( !InFrame || !Trace.FrameTaken || NumVerts<=0 || NumTris<=0 )
		return;
	INT Instance = Trace.Meshes.Num();
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& Other = Trace.Meshes(i);
		if( Other.Actor!=Owner )
			continue;
		if
		(	Other.NumVerts==NumVerts
		&&	FDistSquared( Trace.MeshGeometry.Verts(Other.FirstVert), Verts[0] ) < Square(SAME_MESH_DISTANCE) )
			return;
		Instance = Min( Instance, Other.Instance );
	}

	// The triangles that stop light, if any do. An actor drawn as more than
	// one mesh goes by its first.
	FTraceGeometry& G = Trace.MeshGeometry;
	FTraceMesh M;
	M.Actor		= Owner;
	M.FirstVert	= G.Verts.Num();
	M.NumVerts	= NumVerts;
	M.FirstTri	= G.NumTris();
	M.FirstMasked = G.NumMasked();
	M.Instance	= Instance;
	for( INT i=0; i<NumTris; i++ )
	{
		const FTraceTri& Tri = Tris[i];
		if
		(	(Tri.PolyFlags & MESH_SEE_THROUGH)
		||	(DWORD)Tri.iVertex[0]>=(DWORD)NumVerts
		||	(DWORD)Tri.iVertex[1]>=(DWORD)NumVerts
		||	(DWORD)Tri.iVertex[2]>=(DWORD)NumVerts )
			continue;
		if( !(Tri.PolyFlags & PF_Masked) )
		{
			G.AddTri( Tri.iVertex[0], Tri.iVertex[1], Tri.iVertex[2], Tri.PolyFlags );
			continue;
		}

		// A masked one, where its texture is opaque; without one that can be
		// had, it lets light through.
		FTraceMaskedTri Masked;
		Masked.Mask = TraceMask( Tri.Texture );
		if( Masked.Mask==INDEX_NONE )
			continue;
		for( INT k=0; k<3; k++ )
		{
			Masked.UV[k][0] = Tri.U[k];
			Masked.UV[k][1] = Tri.V[k];
		}
		G.AddMaskedTri( Tri.iVertex[0], Tri.iVertex[1], Tri.iVertex[2], Masked );
	}
	M.NumTris	= G.NumTris() - M.FirstTri;
	M.NumMasked	= G.NumMasked() - M.FirstMasked;
	if( M.NumTris==0 && M.NumMasked==0 )
		return;
	G.Verts.Add( NumVerts );
	appMemcpy( &G.Verts(M.FirstVert), Verts, NumVerts * sizeof(FVector) );
	Trace.Meshes.AddItem( M );
	unguard;
}

//
// A mesh is about to be drawn, with the lights Render lights its corners
// with (NULL once it is drawn). Its shadows are traced from the strongest of
// those where it stands that the frame has, whatever their effect: a mesh is
// lit without their shapes.
//
void UHardwareRenderDevice::TraceActor( FSceneNode* Frame, const FTraceActor* Actor )
{
	guard(UHardwareRenderDevice::TraceActor);
	Trace.ActorTaken = 0;
	Trace.ActorData	 = 0;
	if( !Actor || !Actor->Actor || !InFrame || !Trace.FrameTaken )
		return;
	Trace.Actor = *Actor;
	Trace.ActorLights.Empty( Actor->NumLights );
	if( Actor->NumLights>0 )
	{
		Trace.ActorLights.Add( Actor->NumLights );
		appMemcpy( &Trace.ActorLights(0), Actor->Lights, Actor->NumLights * sizeof(FTraceActorLight) );
	}
	Trace.Actor.Lights = Trace.ActorLights.Num() ? &Trace.ActorLights(0) : NULL;

	// The strongest, strongest first.
	FTraceActorShadows& S = Trace.ActorShadows;
	FLOAT Strength[TRACE_ACTOR_LIGHTS];
	S.NumLights = 0;
	FVector Where = Actor->Actor->Location;
	for( INT i=0; i<Actor->NumLights; i++ )
	{
		const FTraceActorLight& Light = Actor->Lights[i];
		INT* Found = Trace.LightIndex.Find( Light.Actor );
		if( !Found )
			continue;
		const FTraceLight& L = Trace.Lights(*Found);
		FLOAT Bright = Max( Light.Color.X, Max(Light.Color.Y, Light.Color.Z) );
		if( Bright<=0.f || L.Radius<=0.f )
			continue;
		FLOAT Power = Bright * Max( 1.f - FDist(L.Location, Where)/L.Radius, 0.01f );
		INT j = Min( S.NumLights, TRACE_ACTOR_LIGHTS-1 );
		if( S.NumLights==TRACE_ACTOR_LIGHTS && Power<=Strength[j] )
			continue;
		for( ; j>0 && Strength[j-1]<Power; j-- )
		{
			Strength[j]			 = Strength[j-1];
			S.Lights[j]			 = S.Lights[j-1];
			Trace.ActorTraced[j] = Trace.ActorTraced[j-1];
		}
		Strength[j]			 = Power;
		S.Lights[j]			 = *Found;
		Trace.ActorTraced[j] = i;
		S.NumLights			 = Min( S.NumLights+1, TRACE_ACTOR_LIGHTS );
	}
	if( S.NumLights==0 && !RayTracedAO )
		return;

	// Where it is drawn, and its own instance.
	MakeTraceView( Frame, S.View );
	S.Mesh = INDEX_NONE;
	for( INT i=0; i<Trace.Meshes.Num() && S.Mesh==INDEX_NONE; i++ )
		if( Trace.Meshes(i).Actor==Actor->Actor )
			S.Mesh = Trace.Meshes(i).Instance;
	Trace.ActorTaken = 1;
	unguard;
}

//
// The shadows on the mesh's triangles about to be drawn with the first
// stage's texture, and with PolyFlags: what the device's shader needs for
// them, or 0 if none are traced. Each texture's draws have their own, since
// its MaxColor scales the diffuse color.
//
QWORD UHardwareRenderDevice::TraceActorShadows( DWORD PolyFlags )
{
	guard(UHardwareRenderDevice::TraceActorShadows);
	if( !Trace.ActorTaken || !InFrame || (PolyFlags & MESH_UNSHADOWED) || States.ColorOp0==HCOLOROP_Disable )
		return 0;
	const FPlane& MaxColor = Stages[0].MaxColor;
	if( Trace.ActorData && Trace.ActorColor==MaxColor )
		return Trace.ActorData;
	FTraceActorShadows& S = Trace.ActorShadows;
	for( INT k=0; k<S.NumLights; k++ )
	{
		const FPlane& Color = Trace.ActorLights(Trace.ActorTraced[k]).Color;
		S.Colors[k] = FPlane( Color.X * MaxColor.X, Color.Y * MaxColor.Y, Color.Z * MaxColor.Z, 0.f );
	}
	Trace.ActorColor = MaxColor;
	Trace.ActorData	 = TraceActorData( S );
	return Trace.ActorData;
	unguard;
}

//
// A light's share of a mesh's point, P, with the plane N through it, as
// UnLight.cpp's FLightManager::Light adds it up: how it faces the light, a
// highlight where it mirrors the light to the eye (the frame's origin), and
// less further from the light.
//
static FLOAT LightShare( const FTraceActorLight& Light, const FVector& P, const FPlane& N, FLOAT Specular )
{
	FVector LightVector	= Light.Location - P;
	FLOAT LightSquared	= LightVector.SizeSquared();
	FLOAT LightSize		= appSqrt( LightSquared );
	if( LightSize<=0.f )
		return 0.f;
	FLOAT G = Square( (LightVector | N)/LightSize + 1.f ) - 1.5f;
	if( G<0.f )
		G = 0.f;
	FLOAT PointSquared = P.SizeSquared();
	FLOAT S = ((Light.Location.MirrorByPlane(N) | P) - PointSquared) * Specular;
	if( S>0.f && PointSquared>0.f )
		G += S*S*6.f/(LightSquared*PointSquared);
	G *= 1.f - LightSize / Max( 1.f, Light.Radius );
	return Max( G, 0.f );
}

//
// A mesh's corner, drawn with shadows: the shares of the traced lights in
// its diffuse color, and how far that falls short of what its lights add up
// to (where a channel stops at full, or the color was scaled down after),
// less the shares of the lights hidden from the mesh's centre that aren't
// traced, which come off whole, as they never lit the original's mesh.
//
void UHardwareRenderDevice::LightTraceVertex( FHardwareVertex& V, const FTransTexture& P )
{
	FLOAT Size = FVector(P.Normal).Size();
	if( Size<=0.f )
		return;
	FPlane N( P.Normal.X/Size, P.Normal.Y/Size, P.Normal.Z/Size, P.Normal.W/Size );
	const FTraceActor& A = Trace.Actor;
	FVector Sum( 0.f, 0.f, 0.f ), Gone( 0.f, 0.f, 0.f );
	for( INT i=0; i<Trace.ActorLights.Num(); i++ )
	{
		const FTraceActorLight& Light = Trace.ActorLights(i);
		FLOAT G = LightShare( Light, P.Point, N, A.Specular );
		Sum += FVector(Light.Color) * G;
		UBOOL Traced = 0;
		for( INT k=0; k<Trace.ActorShadows.NumLights; k++ )
			if( Trace.ActorTraced[k]==i )
			{
				V.Shares[k] = G * A.Scale;
				Traced = 1;
			}
		if( Light.Hidden && !Traced )
			Gone += FVector(Light.Color) * G;
	}
	const FPlane& MaxColor = Stages[0].MaxColor;
	FVector Full = A.Ambient + Sum * A.Scale;
	Gone *= A.Scale;
	V.Short[0] = (Max( Full.X - P.Light.X, 0.f ) - Gone.X) * MaxColor.X;
	V.Short[1] = (Max( Full.Y - P.Light.Y, 0.f ) - Gone.Y) * MaxColor.Y;
	V.Short[2] = (Max( Full.Z - P.Light.Z, 0.f ) - Gone.Z) * MaxColor.Z;
}

//
// The level is being destroyed: what was taken from it goes, since another
// may come in its place.
//
void UHardwareRenderDevice::TraceLevelGone( ULevel* Level )
{
	guard(UHardwareRenderDevice::TraceLevelGone);
	if( Level==Trace.Level )
	{
		Trace.Level = NULL;
		Trace.Serial++;
		Trace.World.Empty();
		Trace.Movers.Empty();
		Trace.Masks.Empty();
		Trace.MaskIndex.Empty();
		Trace.RoomCache.Empty();
		StartTraceFrame();
		if( RayTracing )
			ReleaseTraceLevel();
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
