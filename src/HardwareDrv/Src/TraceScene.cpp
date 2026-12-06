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
=============================================================================*/

#include "HardwareDrv.h"

// The flags of a Bsp surface that let light through it.
#define BSP_SEE_THROUGH		(PF_Invisible | PF_Translucent | PF_Modulated | PF_Portal)

// A mesh's, which has the game's own translucent styles too (PF_Blended
// takes PF_CloudWavy's bit, which means that only on the Bsp).
#define MESH_SEE_THROUGH	(PF_Invisible | PF_Translucent | PF_Modulated | PF_Blended | PF_Subtractive)

// How close the first corner of two meshes of one actor must be for them to
// be the same mesh, drawn twice (seen in a mirror, say).
#define SAME_MESH_DISTANCE	0.01f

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

		// The view, as Render projects with it: a point X, Y, Z ahead of the
		// eye lands at FX15 + X * Proj.Z/Z across the scene, XB pixels into
		// the frame, whose pixel centres a shader sees half a pixel on from
		// the device's vertices (as UHardwareRenderDevice places them).
		FTraceView& V = Trace.View;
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
