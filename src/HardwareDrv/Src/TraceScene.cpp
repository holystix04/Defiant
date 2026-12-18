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

	Most rays would find nothing, and those aren't traced (PLAN.md M91). A
	light whose light map has the Bsp's shadows in it loses light only to a
	mover or a mesh. Once a frame's meshes are known, each light map drawn
	in it is told which of its lights none of them can stand in the way of,
	from a box round the surface as it was drawn and a box round each of
	them (FindClearLights); the device's shader traces nothing to those.

	With bounce light (PLAN.md M80), each zone's surfaces are lit once a
	level, by the lights that stay put, to know how much light they reflect
	on average. The shader gives back up to that much, times the setting's
	strength, of what the shadows take off a light map or a mesh in the
	zone.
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
	Trace.BounceLevel = NULL;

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
	T->Bounds = FBox(0);
	for( INT i=0; i<T->Geometry.Verts.Num(); i++ )
		T->Bounds += T->Geometry.Verts(i);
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
	Trace.Surfaces.Empty( Trace.Surfaces.Num() );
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
// A thing that moves and stops light, this frame: a mover or a mesh, with a
// box round it in the world.
//
struct FTraceBlocker
{
	FBox	Box;
	AActor*	Actor;
	INT		Mover;		// A mover's index in the scene's Movers; INDEX_NONE for a mesh.
};

// Further than anything in a level is from anything else.
#define TRACE_ENDLESS	1.e9f

//
// Whether two boxes have a point in common.
//
static UBOOL BoxesMeet( const FBox& A, const FBox& B )
{
	return
		A.Min.X<=B.Max.X && B.Min.X<=A.Max.X
	&&	A.Min.Y<=B.Max.Y && B.Min.Y<=A.Max.Y
	&&	A.Min.Z<=B.Max.Z && B.Min.Z<=A.Max.Z;
}

//
// Whether something in the box Blocker could stand on the straight line
// between a light at Light and a point in the box Surface that the light
// reaches, Reach from it at most. (Endless: the light reaches as far as it
// likes, and only the first of these is asked.) It could only if
//   - it is in the box round the surface and the light, where every such
//     line is; and
//   - the surface comes into its shadow: the points beyond it from the
//     light, each further from the light than the point of it in between,
//     by no more than the light's reach over how near it comes to the
//     light; so all within the box round it and it scaled up that much
//     about the light.
//
static UBOOL CanShadow( const FBox& Blocker, const FVector& Light, FLOAT Reach, UBOOL Endless, const FBox& Surface )
{
	if( !BoxesMeet( Blocker, Surface + Light ) )
		return 0;
	if( Endless )
		return 1;
	FVector Nearest
	(
		Clamp( Light.X, Blocker.Min.X, Blocker.Max.X ),
		Clamp( Light.Y, Blocker.Min.Y, Blocker.Max.Y ),
		Clamp( Light.Z, Blocker.Min.Z, Blocker.Max.Z )
	);
	FLOAT Near = FDist( Nearest, Light );
	if( Near>=Reach )
		return 0;

	// With the light in it, or as good as, its shadow is everywhere.
	if( Near<=Reach*0.001f )
		return 1;
	FLOAT Scale = Reach/Near * 1.001f;
	FBox Shadow( Light + (Blocker.Min - Light)*Scale, Light + (Blocker.Max - Light)*Scale );
	Shadow += Blocker;
	return BoxesMeet( Shadow, Surface );
}

//
// The frame's meshes are known: each light map drawn with shadows in it is
// told which of its lights with the Bsp's shadows in them (Baked) no mover
// or mesh can stand in the way of, anywhere on the surface, so that the
// device traces no ray to them (PLAN.md M91). Whatever is left out here is
// only traced for nothing.
//
// A ray isn't quite the straight line between its pixel and its light: it
// starts a little way off the pixel (FTraceSurface::StartOff, at most), and
// with soft shadows ends up to TRACE_LIGHT_SIZE from the light's centre. No
// point of it is further from the line than the greater of those, so the
// boxes round the movers and meshes are grown by that much, and a little
// more for how exactly the shader finds its pixel.
//
void UHardwareRenderDevice::FindClearLights()
{
	guard(UHardwareRenderDevice::FindClearLights);
	Trace.ClearSurfaces = 0;
	if( !Trace.Surfaces.Num() || (TraceFlags & TRACEDEBUG_EveryRay) )
		return;

	// The movers that are shown, where they are, and the meshes.
	TArray<FTraceBlocker> Blockers;
	for( INT i=0; i<Trace.Movers.Num(); i++ )
	{
		const FTraceMover& T = Trace.Movers(i);
		if( !T.Visible )
			continue;

		// One without a box could be anywhere: nothing is clear of it.
		if( !T.Bounds.IsValid )
			return;
		FTraceBlocker* B = new(Blockers)FTraceBlocker;
		B->Box	 = FBox(0);
		B->Actor = T.Actor;
		B->Mover = i;
		for( INT c=0; c<8; c++ )
		{
			FVector P( T.Bounds.GetExtrema(c&1).X, T.Bounds.GetExtrema((c>>1)&1).Y, T.Bounds.GetExtrema((c>>2)&1).Z );
			B->Box += FVector
			(
				T.ToWorld[0][0]*P.X + T.ToWorld[0][1]*P.Y + T.ToWorld[0][2]*P.Z + T.ToWorld[0][3],
				T.ToWorld[1][0]*P.X + T.ToWorld[1][1]*P.Y + T.ToWorld[1][2]*P.Z + T.ToWorld[1][3],
				T.ToWorld[2][0]*P.X + T.ToWorld[2][1]*P.Y + T.ToWorld[2][2]*P.Z + T.ToWorld[2][3]
			);
		}
	}
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& M = Trace.Meshes(i);
		FTraceBlocker* B = new(Blockers)FTraceBlocker;
		B->Box	 = FBox(0);
		B->Actor = M.Actor;
		B->Mover = INDEX_NONE;
		for( INT j=0; j<M.NumVerts; j++ )
			B->Box += Trace.MeshGeometry.Verts(M.FirstVert+j);
	}

	// Each light's own few: those near enough to be in its way at all,
	// however much they are grown, found when a surface first asks.
	const FLOAT LightSize	= RayTracedSoftShadows ? TRACE_LIGHT_SIZE : 0.f;
	const FLOAT Spare		= 1.f;
	const FLOAT MostGrown	= Max( TRACE_MAX_START_OFF, LightSize ) + Spare;
	TArray<INT> First( Trace.Lights.Num() ), Count( Trace.Lights.Num() ), Near;
	for( INT i=0; i<First.Num(); i++ )
		First(i) = INDEX_NONE;

	for( INT s=0; s<Trace.Surfaces.Num(); s++ )
	{
		FTraceSurface& S = Trace.Surfaces(s);
		S.Clear = 0;
		if( !S.Bounds.IsValid || S.StartOff>TRACE_MAX_START_OFF )
			continue;
		FLOAT Grown = Max( S.StartOff, LightSize ) + Spare;
		for( INT k=0; k<S.NumLights; k++ )
		{
			INT iLight = S.Lights[k];
			if( !S.Baked[k] || iLight<0 || iLight>=Trace.Lights.Num() )
				continue;
			const FTraceLight& L = Trace.Lights(iLight);

			// How far it lights anything, as the shader's light model has
			// it (SceneTrace.frag, Illumination), and a little more; a
			// cylinder's light reaches up and down without end.
			UBOOL Endless	= L.Effect==LE_Cylinder;
			FLOAT Reach		= Max( L.Radius, 1.f ) * 1.001f + 0.1f;
			FVector Extent( Reach, Reach, Endless ? TRACE_ENDLESS : Reach );
			FBox Lit( L.Location - Extent, L.Location + Extent );
			if( First(iLight)==INDEX_NONE )
			{
				First(iLight) = Near.Num();
				for( INT j=0; j<Blockers.Num(); j++ )
					if( Blockers(j).Actor!=L.Actor && BoxesMeet( Blockers(j).Box.ExpandBy(MostGrown), Lit ) )
						Near.AddItem( j );
				Count(iLight) = Near.Num() - First(iLight);
			}

			// Clear, if it doesn't reach the surface at all, or nothing
			// can be in its way: not its own actor, which doesn't shadow
			// it, nor the mover the surface is part of.
			UBOOL Clear = 1;
			if( BoxesMeet( S.Bounds, Lit ) )
			{
				for( INT j=0; j<Count(iLight) && Clear; j++ )
				{
					const FTraceBlocker& B = Blockers( Near(First(iLight)+j) );
					if( B.Mover!=INDEX_NONE && B.Mover==S.Mover )
						continue;
					if( CanShadow( B.Box.ExpandBy(Grown), L.Location, Reach, Endless, S.Bounds ) )
						Clear = 0;
				}
			}
			if( Clear )
				S.Clear |= 1u << k;
		}
		Trace.ClearSurfaces += S.NumLights>0 && S.Clear==(1u << S.NumLights) - 1u;
	}
	unguard;
}

//
// The frame's scene is complete. The first of a level is logged, to show
// what Render gave.
//
void UHardwareRenderDevice::EndTraceFrame()
{
	guard(UHardwareRenderDevice::EndTraceFrame);
	FindClearLights();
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
	return Tracing();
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
		if( RayTracedBounce>0.f && Trace.BounceLevel!=Trace.Level )
			MakeZoneBounce();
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
// was made with, for the shadows on it (TraceSurfaceShadows), and the zone
// it is in, for bounce light.
//
void UHardwareRenderDevice::TraceSurface( FSceneNode* Frame, AActor* Owner, INT iZone, const FTraceSurfLight* Lights, INT NumLights )
{
	guard(UHardwareRenderDevice::TraceSurface);
	Trace.SurfTaken = InFrame && Trace.FrameTaken;
	Trace.SurfOwner = Owner;
	Trace.SurfZone	= iZone;
	Trace.SurfLights.Empty( NumLights );
	if( Trace.SurfTaken && NumLights>0 )
	{
		Trace.SurfLights.Add( NumLights );
		appMemcpy( &Trace.SurfLights(0), Lights, NumLights * sizeof(FTraceSurfLight) );
	}
	unguard;
}

//
// A box round wherever the pixels of a surface's polygons can be in the
// world, as the device's shader finds them (SceneTrace.frag, PixelInWorld):
// on the surface's plane, where the line from the eye through the pixel's
// centre meets it. That centre can be up to TRACE_PIXEL_MARGIN pixels
// outside the polygon, so the box has every corner of every polygon moved
// that far each way across the view. FarZ is how far ahead of the eye the
// furthest of them is.
//
// Returns 0, with no box, where that can't be said: where the plane is so
// nearly edge-on to the eye that a pixel just outside the polygon is many
// times further off than the polygon's corner, or never meets the plane.
//
static UBOOL SurfaceBounds( FSceneNode* Frame, const FSurfaceFacet& Facet, const FTraceView& View, FBox& Bounds, FLOAT& FarZ )
{
	Bounds	= FBox(0);
	FarZ	= 0.f;
	const FVector& N = Facet.MapCoords.ZAxis;
	const FLOAT ProjZ = Frame->Proj.Z;
	for( FSavedPoly* Poly=Facet.Polys; Poly; Poly=Poly->Next )
	{
		for( INT i=0; i<Poly->NumPts; i++ )
		{
			// The corner as the device draws it: across the view from its
			// centre, in pixels, and one over how far ahead it is.
			const FTransform& T = *Poly->Pts[i];
			FLOAT X  = T.ScreenX - Frame->FX15;
			FLOAT Y  = T.ScreenY - Frame->FY15;
			FLOAT RZ = T.RZ * Frame->RProj.Z;

			// On the plane, one over the distance ahead changes evenly
			// across the view: from the corner's, by this much of it a
			// pixel along X and along Y.
			FLOAT Facing = N.X*X + N.Y*Y + N.Z*ProjZ;
			if( !(RZ>0.f) || Abs(Facing)<=SMALL_NUMBER )
				return 0;
			for( INT c=0; c<4; c++ )
			{
				FLOAT DX	= (c&1) ? TRACE_PIXEL_MARGIN : -TRACE_PIXEL_MARGIN;
				FLOAT DY	= (c&2) ? TRACE_PIXEL_MARGIN : -TRACE_PIXEL_MARGIN;
				FLOAT Ratio	= 1.f + (N.X*DX + N.Y*DY) / Facing;
				if( !(Ratio>=0.1f) )
					return 0;
				FLOAT Z = 1.f / (RZ * Ratio);
				if( !(Z<TRACE_ENDLESS) )
					return 0;
				Bounds += View.Origin + View.XAxis * ((X+DX) * Z / ProjZ) + View.YAxis * ((Y+DY) * Z / ProjZ) + View.ZAxis * Z;
				FarZ = Max( FarZ, Z );
			}
		}
	}
	return Bounds.IsValid;
}

//
// The shadows on a surface's light map: what the device's shader needs for
// them, from the lights Render gave for it, or 0 if it has none to trace.
// The strongest lights on its plane are kept: those that reach it, as
// bright as their color says at the distance of the plane, whatever their
// effect (the shader has every one UnLight.cpp has, animated or not).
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
		if( Bright<=0.f || L.Radius<=0.f || (Dist>=L.Radius && L.Effect!=LE_Cylinder) )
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
	S.Bounce = ZoneBounce( Trace.SurfZone, FPlane(1,1,1,1) );

	// Where its pixels are, for FindClearLights, if any of its lights could
	// be clear: how far ahead the furthest is says how far off the surface
	// the shader starts its rays (SceneTrace.frag, Shadowed).
	S.Bounds	= FBox(0);
	S.StartOff	= 0.f;
	S.Clear		= 0;
	UBOOL AnyBaked = 0;
	for( INT i=0; i<S.NumLights; i++ )
		AnyBaked |= S.Baked[i];
	FLOAT FarZ;
	if( AnyBaked && SurfaceBounds( Frame, Facet, S.View, S.Bounds, FarZ ) )
		S.StartOff = 0.5f + FarZ * (1.f/2048.f);

	// Without lights to trace, ambient occlusion (PLAN.md M79) still wants it.
	QWORD Data = S.NumLights || RayTracedAO ? TraceSurfaceData( S ) : 0;
	if( Data )
		Trace.Surfaces.AddItem( S );
	return Data;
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
		const UBOOL Hidden = Trace.ActorLights(Trace.ActorTraced[k]).Hidden;
		S.Colors[k] = FPlane( Color.X * MaxColor.X, Color.Y * MaxColor.Y, Color.Z * MaxColor.Z, Hidden ? 1.f : 0.f );
	}
	S.Bounce = ZoneBounce( Trace.Actor.Actor->Region.ZoneNumber, MaxColor );
	Trace.ActorColor = MaxColor;
	Trace.ActorData	 = TraceActorData( S );
	return Trace.ActorData;
	unguard;
}

/*-----------------------------------------------------------------------------
	Bounce light (PLAN.md M80).
-----------------------------------------------------------------------------*/

//
// A texture's average color, as 0 to 1, from its smallest level of detail:
// how much of the light on it a surface with it reflects.
//
static FVector TextureAlbedo( UHardwareRenderDevice* RenDev, UTexture* Texture, TMap<UTexture*,FVector>& Known )
{
	if( !Texture )
		return FVector( 0.5f, 0.5f, 0.5f );
	FVector* Found = Known.Find( Texture );
	if( Found )
		return *Found;
	FVector Sum( 0, 0, 0 );
	INT Count = 0;
	FTextureInfo Info;
	Texture->Lock( Info, 0.0, 0, RenDev );
	FMipmapBase* Mip = Info.NumMips>0 ? Info.Mips[Info.NumMips-1] : NULL;
	if( Mip && Mip->DataPtr && Mip->USize>0 && Mip->VSize>0 )
	{
		INT Texels = Mip->USize * Mip->VSize;
		if( Info.Format==TEXF_P8 && Info.Palette )
		{
			for( INT i=0; i<Texels; i++ )
			{
				const FColor& C = Info.Palette[Mip->DataPtr[i]];
				Sum += FVector( C.R, C.G, C.B );
				Count++;
			}
		}
		else if( Info.Format==TEXF_RGBA8 )
		{
			// Blue, green, red and alpha, a byte each.
			for( INT i=0; i<Texels; i++ )
			{
				const BYTE* T = Mip->DataPtr + i*4;
				Sum += FVector( T[2], T[1], T[0] );
				Count++;
			}
		}
		else if( Info.Format==TEXF_DXT1 )
		{
			// The two 5:6:5 colors each block of 4x4 texels is made from.
			INT Blocks = ((Mip->USize+3)/4) * ((Mip->VSize+3)/4);
			for( INT i=0; i<Blocks; i++ )
			{
				const BYTE* Block = Mip->DataPtr + i*8;
				for( INT k=0; k<2; k++ )
				{
					_WORD C = Block[k*2] | (Block[k*2+1]<<8);
					Sum += FVector( ((C>>11)&31)*255.f/31.f, ((C>>5)&63)*255.f/63.f, (C&31)*255.f/31.f );
					Count++;
				}
			}
		}
	}
	Texture->Unlock( Info );
	FVector Albedo = Count ? Sum / (Count * 255.f) : FVector( 0.5f, 0.5f, 0.5f );
	Known.Set( Texture, Albedo );
	return Albedo;
}

//
// What a light that stays put puts in a light map at P, on a plane facing
// N, where the Bsp doesn't stand in its way, as 0 to 1 (to 2 past the
// original's ceiling, PLAN.md M82, where its palette stops at Top, 255
// rather than 127): SceneTrace.frag's Illumination and Share, from shadow
// bits.
//
static FVector BakedShare( const FTraceLight& L, const FVector& P, const FVector& N, FLOAT Top )
{
	const FLOAT Src	= 254.f;
	FVector V		= P - L.Location;
	FLOAT SizeSq	= V.SizeSquared();
	FLOAT RRadius	= 1.f / Max( L.Radius, 1.f );
	FLOAT Illum;
	if( L.Effect==LE_Cylinder )
		Illum = Src * Max( 1.f - (V.X*V.X + V.Y*V.Y) * RRadius*RRadius, 0.f );
	else
	{
		FLOAT Index = SizeSq * RRadius*RRadius * 4093.f;
		if( Index>=4096.f )
			return FVector( 0, 0, 0 );
		if( L.Effect==LE_NonIncidence )
			Illum = Src * (1.02f - appSqrt(SizeSq) * RRadius);
		else if( L.Effect==LE_Shell )
		{
			FLOAT D = appSqrt( SizeSq ) * RRadius;
			Illum = D<1.f && D>0.8f ? Src * (1.f - 10.f*Abs(D - 0.9f)) : 0.f;
		}
		else
		{
			FLOAT S			= appSqrt( (Index + 1.f) / 4096.f );
			FLOAT Falloff	= (2.f*S*S*S - 3.f*S*S + 1.f) / S;
			FLOAT Diffuse	= Abs( (L.Location - P) | N ) * RRadius;
			Illum = Src * Falloff * Diffuse;
			if( L.Effect==LE_Spotlight || L.Effect==LE_StaticSpot )
			{
				FLOAT VDotV	= V | L.Direction;
				FLOAT Sine	= 1.f - L.Cone/256.f;
				if( !(VDotV>0.f && VDotV*VDotV>Sine*Sine*SizeSq) )
					return FVector( 0, 0, 0 );
				FLOAT RSine = 1.f / (1.f - Sine);
				FLOAT Scale = VDotV * RSine / appSqrt(SizeSq) - Sine * RSine;
				Illum *= Scale*Scale;
			}
		}
	}
	FLOAT Index = Clamp( Illum, 0.f, 255.f );
	return FVector
	(
		Min( Index * L.Color.X, Top ) * (2.f/255.f),
		Min( Index * L.Color.Y, Top ) * (2.f/255.f),
		Min( Index * L.Color.Z, Top ) * (2.f/255.f)
	);
}

//
// Each zone's bounce light: what its surfaces reflect, on average over
// their area. A point of each triangle of the Bsp is lit by the lights that
// don't move, where the Bsp doesn't stand between, and by its zone's
// ambient light, as its light map would be, up to what a light map holds;
// times its texture's average color. In a room that is closed all round,
// one bounce of light reaches everywhere about that much. The lights are as
// bright as they are on the level's first frame.
//
void UHardwareRenderDevice::MakeZoneBounce()
{
	guard(UHardwareRenderDevice::MakeZoneBounce);
	ULevel* Level = Trace.Level;
	UModel* Model = Level->Model;
	FVector Sum[FBspNode::MAX_ZONES];
	FLOAT Area[FBspNode::MAX_ZONES];
	FVector Ambient[FBspNode::MAX_ZONES];
	for( INT z=0; z<FBspNode::MAX_ZONES; z++ )
	{
		// The ambient light as UnLight.cpp puts it in a light map: a quarter
		// of the zone's color in 7 bits, which the texture doubles.
		AZoneInfo* Zone = Level->GetZoneActor( z );
		FPlane HSV	= Zone ? FGetHSV( Zone->AmbientHue, Zone->AmbientSaturation, Zone->AmbientBrightness ) : FPlane( 0, 0, 0, 0 );
		Ambient[z]	= FVector( HSV.X, HSV.Y, HSV.Z ) * 0.5f;
		Sum[z]		= FVector( 0, 0, 0 );
		Area[z]		= 0.f;
	}
	TArray<INT> Lights;
	for( INT i=0; i<Trace.Lights.Num(); i++ )
	{
		const FTraceLight& L = Trace.Lights(i);
		if( L.Kind!=TRACELIGHT_Moving && !L.SpecialLit && L.Radius>0.f )
			Lights.AddItem( i );
	}

	// Every surface that has a light map and reflects light; not the sky,
	// nor what lets light through or is unlit.
	TMap<UTexture*,FVector> Albedos;
	INT Samples = 0, Zones = 0;
	for( INT iNode=0; iNode<Model->Nodes.Num(); iNode++ )
	{
		FBspNode& Node = Model->Nodes(iNode);
		if( Node.NumVertices<3 || Node.iSurf<0 || Node.iSurf>=Model->Surfs.Num() || Node.iZone[1]>=FBspNode::MAX_ZONES )
			continue;
		if( Level->BrushTracker && Level->BrushTracker->SurfIsDynamic(Node.iSurf) )
			continue;
		const FBspSurf& Surf = Model->Surfs(Node.iSurf);
		if( Surf.PolyFlags & (BSP_SEE_THROUGH | PF_FakeBackdrop | PF_Unlit) )
			continue;
		INT iZone		= Node.iZone[1];
		FVector N		= Model->Vectors( Surf.vNormal );
		FVector Albedo	= TextureAlbedo( this, Surf.Texture, Albedos );
		FVert* Verts	= &Model->Verts( Node.iVertPool );
		const FVector& A = Model->Points( Verts[0].pVertex );
		for( INT j=2; j<Node.NumVertices; j++ )
		{
			// A point in the middle of each triangle of its fan.
			const FVector& B = Model->Points( Verts[j-1].pVertex );
			const FVector& C = Model->Points( Verts[j].pVertex );
			FLOAT TriArea = ((B - A) ^ (C - A)).Size() * 0.5f;
			if( TriArea<=0.f )
				continue;
			FVector P = (A + B + C) / 3.f;
			FVector Light = Ambient[iZone];
			for( INT k=0; k<Lights.Num(); k++ )
			{
				const FTraceLight& L = Trace.Lights(Lights(k));
				if( ((L.Location - P) | N)<=0.f && L.Effect!=LE_NonIncidence )
					continue;
				FVector Share = BakedShare( L, P, N, UnclampedLightMaps ? 255.f : 127.f );
				if( Share.X>0.f || Share.Y>0.f || Share.Z>0.f )
					if( Model->FastLineCheck( L.Location, P + N ) )
						Light += Share;
			}
			FLOAT Full = UnclampedLightMaps ? 2.f : 1.f;
			Light = FVector( Min(Light.X, Full), Min(Light.Y, Full), Min(Light.Z, Full) );
			Sum[iZone]  += FVector( Light.X * Albedo.X, Light.Y * Albedo.Y, Light.Z * Albedo.Z ) * TriArea;
			Area[iZone] += TriArea;
			Samples++;
		}
	}
	for( INT z=0; z<FBspNode::MAX_ZONES; z++ )
	{
		Trace.ZoneBounce[z] = Area[z]>0.f ? Sum[z] / Area[z] : FVector( 0, 0, 0 );
		Zones += Area[z]>0.f;
	}
	Trace.BounceLevel = Level;
	debugf( NAME_Init, TEXT("%s: bounce light for %s: %i zones, from %i points, %i lights and %i textures"),
		ApiName(), Level->GetPathName(), Zones, Samples, Lights.Num(), Albedos.Num() );
	unguard;
}

//
// The most bounce light gives back in a zone, times Scale and the setting's
// strength; nothing without bounce light.
//
FVector UHardwareRenderDevice::ZoneBounce( INT iZone, const FPlane& Scale )
{
	if( !(RayTracedBounce>0.f) || Trace.BounceLevel!=Trace.Level || iZone<0 || iZone>=FBspNode::MAX_ZONES )
		return FVector( 0, 0, 0 );
	const FVector& B = Trace.ZoneBounce[iZone];
	return FVector( B.X * Scale.X, B.Y * Scale.Y, B.Z * Scale.Z ) * RayTracedBounce;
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
	V.Short[3] = Max( Gone.X * MaxColor.X, Max(Gone.Y * MaxColor.Y, Gone.Z * MaxColor.Z) );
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

	// The map is left: the pipelines it needed are kept, if any were new,
	// so that a crash later doesn't lose them (PLAN.md M88).
	if( NewPipelines )
		SavePipelines();
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
