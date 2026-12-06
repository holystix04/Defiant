/*=============================================================================
	TraceScene.cpp: the scene ray-traced shadows are traced against (PLAN.md
	M78), as the hardware devices gather it from Render, whatever their API.

	The level's Bsp is taken once, in world space, the first time the level
	is drawn. Each mover's brush is taken once too, in the brush's own space,
	and placed again every frame. The meshes come every frame, as Render
	poses and draws them, and the lights with them. Only what stops light is
	kept: translucent, modulated and invisible surfaces, and the portals
	between zones, let it through.

	A device that traces builds what its API traces against from this, once
	a frame is drawn: nothing here depends on the API.

	Before a surface with a light map is drawn, Render gives its light map's
	lights. The shadows are taken off the light map where it is drawn, from
	the strongest of those (TRACE_SURFACE_LIGHTS), with the light model of
	UnLight.cpp, which the device's shader has.
=============================================================================*/

#include "HardwareDrv.h"

// The flags of a Bsp surface that let light through it. Masked surfaces
// (grates, fences) do too, until their texture's holes are tested (PLAN.md
// M78, step 8): a grate's shadow without its holes is a solid patch of dark.
#define BSP_SEE_THROUGH		(PF_Invisible | PF_Translucent | PF_Modulated | PF_Portal | PF_Masked)

// A mesh's, which has the game's own translucent styles too (PF_Blended
// takes PF_CloudWavy's bit, which means that only on the Bsp).
#define MESH_SEE_THROUGH	(PF_Invisible | PF_Translucent | PF_Modulated | PF_Blended | PF_Subtractive | PF_Masked)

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
		DWORD PolyFlags = Model->Surfs(Node.iSurf).PolyFlags;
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
		for( INT j=2; j<NumCorners; j++ )
			Trace.World.AddTri( Corners[0], Corners[j-1], Corners[j], PolyFlags );
	}

	// The movers.
	INT MoverTris = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		AActor* Actor = Level->Actors(i);
		if( Actor && !Actor->bDeleteMe && Actor->IsMovingBrush() && Actor->IsA(AMover::StaticClass()) )
		{
			TakeTraceMover( (AMover*)Actor );
			MoverTris += Trace.Movers.Last().Geometry.NumTris();
		}
	}

	debugf( NAME_Init, TEXT("%s: ray-traced shadows' scene for %s: %i triangles of Bsp, %i movers with %i"),
		ApiName(), Level->GetPathName(), Trace.World.NumTris(), Trace.Movers.Num(), MoverTris );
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
			INT First = T->Geometry.Verts.Num();
			for( INT j=0; j<Poly.NumVertices; j++ )
				T->Geometry.Verts.AddItem( Poly.Vertex[j] );
			for( INT j=2; j<Poly.NumVertices; j++ )
				T->Geometry.AddTri( First, First+j-1, First+j, Poly.PolyFlags );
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
		T->Visible = !Mover->bHidden && T->Geometry.NumTris()>0;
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
	Trace.SurfTaken = 0;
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
		debugf( NAME_Init, TEXT("%s: ray-traced shadows' first frame of %s: %i lights, %i meshes with %i triangles, %i movers shown"),
			ApiName(), Trace.Level->GetPathName(), Trace.Lights.Num(), Trace.Meshes.Num(), Trace.MeshGeometry.NumTris(), Visible );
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
		MakeTraceView( Frame, Trace.View );
	}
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
	return S.NumLights ? TraceSurfaceData( S ) : 0;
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
	for( INT i=0; i<Trace.Meshes.Num(); i++ )
	{
		const FTraceMesh& Other = Trace.Meshes(i);
		if
		(	Other.Actor==Owner
		&&	Other.NumVerts==NumVerts
		&&	FDistSquared( Trace.MeshGeometry.Verts(Other.FirstVert), Verts[0] ) < Square(SAME_MESH_DISTANCE) )
			return;
	}

	// The triangles that stop light, if any do.
	FTraceGeometry& G = Trace.MeshGeometry;
	FTraceMesh M;
	M.Actor		= Owner;
	M.FirstVert	= G.Verts.Num();
	M.NumVerts	= NumVerts;
	M.FirstTri	= G.NumTris();
	for( INT i=0; i<NumTris; i++ )
	{
		const FTraceTri& Tri = Tris[i];
		if
		(	!(Tri.PolyFlags & MESH_SEE_THROUGH)
		&&	(DWORD)Tri.iVertex[0]<(DWORD)NumVerts
		&&	(DWORD)Tri.iVertex[1]<(DWORD)NumVerts
		&&	(DWORD)Tri.iVertex[2]<(DWORD)NumVerts )
			G.AddTri( Tri.iVertex[0], Tri.iVertex[1], Tri.iVertex[2], Tri.PolyFlags );
	}
	M.NumTris = G.NumTris() - M.FirstTri;
	if( M.NumTris==0 )
		return;
	G.Verts.Add( NumVerts );
	appMemcpy( &G.Verts(M.FirstVert), Verts, NumVerts * sizeof(FVector) );
	Trace.Meshes.AddItem( M );
	unguard;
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
		StartTraceFrame();
		if( RayTracing )
			ReleaseTraceLevel();
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
