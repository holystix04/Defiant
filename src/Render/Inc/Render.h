/*=============================================================================
	Render.h: what Render's own source files share.

	Every file of Render.dll includes this first; Render.cpp makes the
	project's precompiled header from it.
=============================================================================*/

#ifndef RENDER_API
	#define RENDER_API DLL_IMPORT
#endif

/*-----------------------------------------------------------------------------
	Dependencies.
-----------------------------------------------------------------------------*/

#include "Engine.h"
#include "UnRender.h"
#include "UnSpan.h"

/*-----------------------------------------------------------------------------
	Statistics.
-----------------------------------------------------------------------------*/

// What "stat" shows; cleared every frame. The names are those the messages
// of URender::DrawStats give them, as far as they are shown.
struct FRenderStats
{
	// Projected shadows.
	INT ShadowTime, ShadowTriCount, ShadowCount;

	// Distance fog.
	INT FogTime;

	// Misc.
	INT ExtraTime;

	// MeshStats.
	INT MeshTime;
	INT MeshGetFrameTime, MeshProcessTime, MeshLightSetupTime, MeshLightTime, MeshSubTime, MeshClipTime, MeshTmapTime;
	INT MeshCount, MeshPolyCount, MeshSubCount, MeshVertLightCount, MeshLightCount, MeshVtricCount;

	// ActorStats.
	INT NumActors;

	// FilterStats.
	INT FilterTime;

	// OcclusionStats.
	INT OcclusionTime, ClipTime, RasterTime, SpanTime;
	INT NodesDone, NodesTotal;
	INT NumRasterPolys, NumRasterBoxReject;
	INT NumTransform, NumClip;
	INT BoxTime, BoxChecks, BoxBacks, BoxIn, BoxOutOfPyramid, BoxSpanOccluded;
	INT NumPoints;

	// IllumStats.
	INT IllumTime;

	// PolyVStats.
	INT PolyVTime;

	// Dynamics.
	INT NumSprites;
	INT NumChunks;
	INT NumFinalChunks;
	INT NumMovingLights;
	INT ChunksDrawn;
	INT DynLightActors;

	// Span buffers.
	INT SpanTotalChurn;
	INT SpanRejig;

	// Clipping.
	INT ClipAccept;
	INT ClipOutcodeReject;
	INT ClipNil;

	// Memory.
	INT GMem;
	INT GDynMem;

	// ZoneStats.
	INT CurZone;
	INT NumZones;
	INT VisibleZones;
	INT MaskRejectZones;

	// Lighting.
	INT PalCycles;
	INT Lightage, LightMem, MeshPtsGen, MeshesGen, VolLightActors;

	// Textures.
	INT UniqueTextures, UniqueTextureMem, CodePatches;

	// Extra.
	INT Extra1, Extra2, Extra3, Extra4;

	// Routine timings.
	INT GetValidRangeCycles;
	INT BoxIsVisibleCycles;
	INT CopyFromRasterUpdateCycles;
	INT CopyFromRasterCycles;
	INT CopyIndexFromCycles;
	INT MergeWithCycles;
	INT CalcRectFromCycles;
	INT CalcLatticeFromCycles;
	INT GenerateCycles;
	INT CalcLatticeCycles;
	INT RasterSetupCycles;
	INT RasterGenerateCycles;
	INT TransformCycles;
	INT ClipCycles;
	INT AsmCycles;
};
extern FRenderStats GStat;

/*-----------------------------------------------------------------------------
	Links.
-----------------------------------------------------------------------------*/

// A light in a leaf's list, with its place in the view.
struct FVolActorLink
{
	FVector			Location;
	AActor*			Actor;
	FVolActorLink*	Next;
	UBOOL			Volumetric;

	FVolActorLink( FCoords& Coords, AActor* InActor, FVolActorLink* InNext, UBOOL InVolumetric )
	:	Location	( InActor->Location.TransformPointBy( Coords ) )
	,	Actor		( InActor )
	,	Next		( InNext )
	,	Volumetric	( InVolumetric )
	{}
	FVolActorLink( FVolActorLink& Other, FVolActorLink* InNext )
	:	Location	( Other.Location )
	,	Actor		( Other.Actor )
	,	Next		( InNext )
	,	Volumetric	( Other.Volumetric )
	{}
};

// A visible piece of a Bsp surface, ready to draw.
struct FBspDrawList
{
	INT 			iNode;
	INT				iSurf;
	INT				iZone;
	INT				Key;
	DWORD			PolyFlags;
	FSpanBuffer		Span;
	AZoneInfo*		Zone;
	FBspDrawList*	Next;
	FBspDrawList*	SurfNext;
	FActorLink*		Volumetrics;
	FSavedPoly*		Polys;
	FActorLink*		SurfLights;
};

/*-----------------------------------------------------------------------------
	FLightManagerBase.
-----------------------------------------------------------------------------*/

// The dynamic lighting subsystem.
class RENDER_API FLightManagerBase
{
public:
	virtual void Init()=0;
	virtual void Exit()=0;
	virtual DWORD SetupForActor( FSceneNode* Frame, AActor* Actor, FVolActorLink* LeafLights, FActorLink* Volumetrics )=0;
	virtual void SetupForSurf( FSceneNode* Frame, FCoords& FacetCoords, FBspDrawList* Draw, FTextureInfo*& LightMap, FTextureInfo*& FogMap, UBOOL Merged )=0;
	virtual void FinishSurf()=0;
	virtual void FinishActor()=0;
	virtual void TraceActor( AActor* Owner )=0;
	virtual FLOAT FindBrightest( FVector Location, AActor*& Last )=0;
	virtual FPlane Light( FTransSample& Point, DWORD PolyFlags )=0;
	virtual FPlane Fog( FTransSample& Point, DWORD PolyFlags )=0;
};

/*-----------------------------------------------------------------------------
	What moves through the Bsp.
-----------------------------------------------------------------------------*/

// Something that is filtered down the Bsp while a scene is drawn.
struct FDynamicItem
{
	FDynamicItem*	FilterNext;
	FLOAT			Z;

	FDynamicItem() {}
	FDynamicItem( INT iNode );
	virtual void Filter( UViewport* Viewport, FSceneNode* Frame, INT iNode, INT Outside ) {}
	virtual void PreRender( UViewport* Viewport, FSceneNode* Frame, FSpanBuffer* SpanBuffer, INT iNode, FVolActorLink* Volumetrics ) {}
};

// One instance of a multi-mesh sprite that passed Setup.
struct FDynamicMultiMesh
{
	FLOAT				ScreenX, ScreenY;
	FLOAT				Z;
	FLOAT				Persp;
	UCTVE_MultiMesh*	MultiMesh;
	FDynamicMultiMesh*	Next;
	FDynamicMultiMesh( FDynamicMultiMesh* InNext ) : Next( InNext ) {}
};

// An actor to draw.
struct FDynamicSprite : public FDynamicItem
{
	FSpanBuffer*		SpanBuffer;
	FDynamicSprite*		RenderNext;
	FTransform			ProxyVerts[4];
	AActor*				Actor;
	INT					X1, Y1;
	INT					X2, Y2;
	FLOAT 				ScreenX, ScreenY;
	FLOAT				Persp;
	FActorLink*			Volumetrics;
	FVolActorLink*		LeafLights;
	FMeshWedge*			ShadowWedges;	// Copies of what the mesh was drawn with, for its
	FTransTexture*		ShadowSamples;	// projected shadow, and their number.
	INT					ShadowVerts;
	FVector				ShadowLocation;	// Where the shadow falls, and the
	FVector				ShadowNormal;	// normal there.
	FDynamicMultiMesh*	MultiMeshes;
	UCTVE_MultiMesh*	MultiMesh;

	FDynamicSprite( FSceneNode* Frame, INT iNode, AActor* Actor, UCTVE_MultiMesh* InMultiMesh );
	FDynamicSprite( AActor* InActor ) : SpanBuffer( NULL ), Actor( InActor ), Volumetrics( NULL ), LeafLights( NULL ) {}
	UBOOL Setup( FSceneNode* Frame );
};

// The part of a sprite that is still inside one Bsp node.
struct FDynamicChunk : public FDynamicItem
{
	FRasterPoly*	Raster;
	FDynamicSprite* Sprite;

	FDynamicChunk( INT iNode, FDynamicSprite* InSprite, FRasterPoly* InRaster );
	void Filter( UViewport* Viewport, FSceneNode* Frame, INT iNode, INT Outside );
};

// The part of a sprite that has reached its leaf.
struct FDynamicFinalChunk : public FDynamicItem
{
	FRasterPoly*	Raster;
	FDynamicSprite* Sprite;

	FDynamicFinalChunk( INT iNode, FDynamicSprite* InSprite, FRasterPoly* InRaster, INT IsBack );
	void PreRender( UViewport* Viewport,  FSceneNode* Frame, FSpanBuffer* SpanBuffer, INT iNode, FVolActorLink* Volumetrics );
};

// A moving light.
struct FDynamicLight : public FDynamicItem
{
	AActor*			Actor;
	UBOOL			IsVol;
	UBOOL			HitLeaf;

	FDynamicLight( INT iNode, AActor* Actor, UBOOL IsVol, UBOOL InHitLeaf );
	void Filter( UViewport* Viewport, FSceneNode* Frame, INT iNode, INT Outside );
};

/*-----------------------------------------------------------------------------
	Globals.
-----------------------------------------------------------------------------*/

RENDER_API extern FLightManagerBase* GLightManager;
RENDER_API extern FMemStack GDynMem, GSceneMem;

/*-----------------------------------------------------------------------------
	Random numbers.
-----------------------------------------------------------------------------*/

// Keeps a table of random numbers that change over time.
class FGlobalRandomsBase
{
public:
	virtual void Init()=0;
	virtual void Exit()=0;
	virtual void Tick( FLOAT TimeSeconds )=0;

	FLOAT RandomBase( int i ) {return RandomBases[i & RAND_MASK];}
	FLOAT Random( int i ) {return Randoms[i & RAND_MASK];}

protected:
	enum {RAND_CYCLE = 16       };	// Ticks of a whole cycle.
	enum {N_RANDS    = 256      };	// Numbers kept, a power of two.
	enum {RAND_MASK  = N_RANDS-1};

	static FLOAT RandomBases[N_RANDS];	// New each tick.
	static FLOAT Randoms[N_RANDS];		// Smoothed over the cycle.
};
extern FGlobalRandomsBase* GRandoms;

/*-----------------------------------------------------------------------------
	Approximate math.
-----------------------------------------------------------------------------*/

#define APPROX_MAN_BITS 10		/* Mantissa bits that index a table */
#define APPROX_EXP_BITS 9		/* Exponent bits, with the sign */

extern FLOAT SqrtManTbl[2<<APPROX_MAN_BITS];
extern FLOAT DivSqrtManTbl[1<<APPROX_MAN_BITS],DivManTbl[1<<APPROX_MAN_BITS];
extern FLOAT DivSqrtExpTbl[1<<APPROX_EXP_BITS],DivExpTbl[1<<APPROX_EXP_BITS];

// A power of F: the product of the powers of its mantissa and of its
// exponent (with the sign), each from a table.
inline FLOAT PowerApprox( FLOAT F, const FLOAT* ManTbl, const FLOAT* ExpTbl )
{
	DWORD Bits;
	appMemcpy( &Bits, &F, sizeof(Bits) );
	return ManTbl[(Bits >> ((32-APPROX_EXP_BITS)-APPROX_MAN_BITS)) & ((1<<APPROX_MAN_BITS)-1)]
		*  ExpTbl[Bits >> (32-APPROX_EXP_BITS)];
}
inline FLOAT DivSqrtApprox(FLOAT F) {return PowerApprox(F,DivSqrtManTbl,DivSqrtExpTbl);}
inline FLOAT DivApprox    (FLOAT F) {return PowerApprox(F,DivManTbl,    DivExpTbl    );}

// The square root: the table, indexed by the mantissa and the exponent's
// lowest bit, gives the bits of the root's mantissa and exponent bias; the
// rest of the exponent is halved and added on.
inline FLOAT SqrtApprox( FLOAT F )
{
	DWORD Bits, Root;
	appMemcpy( &Bits, &F, sizeof(Bits) );
	appMemcpy( &Root, &SqrtManTbl[(Bits >> (23-APPROX_MAN_BITS)) & ((1<<(APPROX_MAN_BITS+1))-1)], sizeof(Root) );
	Root += (Bits & 0x7F000000) >> 1;
	appMemcpy( &F, &Root, sizeof(F) );
	return F;
}

/*-----------------------------------------------------------------------------
	URender.
-----------------------------------------------------------------------------*/

// Draws the scene: finds what is visible and hands it to the render device.
class RENDER_API URender : public URenderBase
{
	DECLARE_CLASS(URender,URenderBase,CLASS_Config,Render)

	friend struct FDynamicItem;
	friend struct FDynamicSprite;
	friend struct FDynamicChunk;
	friend struct FDynamicFinalChunk;
	friend struct FDynamicLight;
	friend class  FLightManager;

	// Constructors.
	URender();
	void StaticConstructor();

	// UObject interface.
	void Destroy();

	// URenderBase interface.
	void Init( UEngine* InEngine );
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar=*GLog );
	void PreRender( FSceneNode* Frame );
	void PostRender( FSceneNode* Frame );
	FSceneNode* CreateMasterFrame( UViewport* Viewport, FVector Location, FRotator Rotation, FScreenBounds* Bounds );
	FSceneNode* CreateChildFrame( FSceneNode* Parent, FSpanBuffer* Span, ULevel* Level, INT iSurf, INT iZone, FLOAT Mirror, const FPlane& NearClip, const FCoords& Coords, FScreenBounds* Bounds );
	void FinishMasterFrame();
	void DrawWorld( FSceneNode* Frame );
	void DrawActor( FSceneNode* Frame, AActor* Actor );
	void SetDistanceClipping( FSceneNode* Frame );
	void SetDistanceFogging( FSceneNode* Frame );
	AZoneInfo* GetFogZone( ULevel* Level, INT iZone );
	void DrawPaths( FSceneNode* Frame );
	UBOOL Project( FSceneNode* Frame, const FVector& V, FLOAT& ScreenX, FLOAT& ScreenY, FLOAT* Scale );
	UBOOL Deproject( FSceneNode* Frame, INT ScreenX, INT ScreenY, FVector& V );
	UBOOL BoundVisible( FSceneNode* Frame, FBox* Bound, FSpanBuffer* SpanBuffer, FScreenBounds& Results );
	void GetVisibleSurfs( UViewport* Viewport, TArray<INT>& iSurfs );
	void GlobalLighting( UBOOL Realtime, AActor* Owner, FLOAT& Brightness, FPlane& Color );
	void Precache( UViewport* Viewport );
	void DrawCircle( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector& Location, FLOAT Radius );
	void DrawBox( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector Min, FVector Max );

	// Dynamics.
	FVolActorLink* FirstVolumetric GCC_BASE(URenderBase);

	// Scene frames.
	enum {MAX_FRAME_RECURSION=4};

	// Dynamic lighting.
	enum {MAX_DYN_LIGHT_SURFS=2048};
	enum {MAX_DYN_LIGHT_LEAVES=1024};
	static INT				NumDynLightSurfs;
	static INT				NumDynLightLeaves;
	static INT				MaxSurfLights;
	static INT				MaxLeafLights;
	static INT				DynLightSurfs[MAX_DYN_LIGHT_SURFS];
	static INT				DynLightLeaves[MAX_DYN_LIGHT_LEAVES];
	static FActorLink**		SurfLights;
	static FVolActorLink**	LeafLights;

	// Variables.
	UBOOL					Toggle;
	UBOOL					LeakCheck;
	FLOAT					GlobalMeshLOD;
	FLOAT					GlobalShapeLOD;
	FLOAT					GlobalShapeLODAdjust;
	INT						ShapeLODMode;
	FLOAT					ShapeLODFix;

	// Timing.
	FTime					LastEndTime;
	FTime					StartTime;
	FTime					EndTime;
	DWORD					NodesDraw;
	DWORD					PolysDraw;

	// Scene.
	FMemMark				SceneMark, MemMark, DynMark;
	INT						SceneCount;

	// Which statistics to show.
	UBOOL NetStats;
	UBOOL FpsStats;
	UBOOL GlobalStats;
	UBOOL MeshStats;
	UBOOL ActorStats;
	UBOOL FilterStats;
	UBOOL RejectStats;
	UBOOL SpanStats;
	UBOOL ZoneStats;
	UBOOL LightStats;
	UBOOL OcclusionStats;
	UBOOL GameStats;
	UBOOL SoftStats;
	UBOOL CacheStats;
	UBOOL PolyVStats;
	UBOOL PolyCStats;
	UBOOL IllumStats;
	UBOOL HardwareStats;
	UBOOL Extra1Stats;
	UBOOL Extra2Stats;
	UBOOL Extra3Stats;
	UBOOL ShadowStats;
	UBOOL FogStats;

	// Each node's dynamic contents.
	struct FDynamicsCache
	{
		FDynamicItem* Dynamics[2];
	};
	INT						NumPostDynamics;
	FDynamicsCache**		PostDynamics;
	static FDynamicsCache*	DynamicsCache;
	struct FStampedPoint
	{
		FTransform* Point;
		DWORD		Stamp;
	};
	static FStampedPoint*	PointCache;
	static FMemStack		VectorMem;
	static DWORD			Stamp;
	FDynamicItem*& Dynamic( INT iNode, INT i )
	{
		return DynamicsCache[iNode].Dynamics[i];
	}

	// Implementation.
	void OccludeBsp( FSceneNode* Frame );
	void SetupDynamics( FSceneNode* Frame, AActor* Exclude );
	void OccludeFrame( FSceneNode* Frame );
	void DrawFrame( FSceneNode* Frame );
	void LeafVolumetricLighting( FSceneNode* Frame, UModel* Model, INT iLeaf );
	INT ClipBspSurf( INT iNode, FTransform**& OutPts );
	void DrawActorSprite( FSceneNode* Frame, FDynamicSprite* Sprite );
	void DrawActorSpriteMM( FSceneNode* Frame, FDynamicSprite* Sprite, UCTVE_MultiMesh* MultiMesh );
	void DrawMesh( FDynamicSprite* Sprite, FSceneNode* Frame, AActor* Owner, AActor* LightSink, FSpanBuffer* SpanBuffer, AZoneInfo* Zone, const FCoords& Coords, FVolActorLink* LeafLights, FActorLink* Volumetrics, DWORD PolyFlags );
	void DrawLodMesh( FDynamicSprite* Sprite, FSceneNode* Frame, AActor* Owner, AActor* LightSink, FSpanBuffer* SpanBuffer, AZoneInfo* Zone, const FCoords& Coords, FVolActorLink* LeafLights, FActorLink* Volumetrics, DWORD PolyFlags );
	void PrepareProjectedShadow( FDynamicSprite* Sprite, FSceneNode* Frame, FTransTexture* Samples, FMeshWedge* Wedges );
	void DrawProjectedShadow( FDynamicSprite* Sprite, FSceneNode* Frame );
	void CleanupProjectedShadow( FDynamicSprite* Sprite );
	void ShowStat( FSceneNode* Frame, const TCHAR* Fmt, ... );
	void DrawStats( FSceneNode* Frame );
	void DrawMetrics( FSceneNode* Frame );
	INT ClipDecal( FSceneNode* Frame, FDecal* Decal, UModel* Model, FBspSurf* Surf, FSavedPoly* Poly, FTransTexture**& DecalPoints, INT& NumPts );

	// Ray-traced shadows (PLAN.md M78): what a device that traces them is
	// given. DrawingLoneActor is set while DrawActor draws an actor on its
	// own (the weapon in the view, a model in a menu), which is no part of
	// the level's scene.
	static UBOOL DrawingLoneActor;
	void TraceScene( FSceneNode* Frame );

	// Whether a device traces shadows against what is being drawn: the
	// level's scene, but not an actor drawn on its own.
	static UBOOL TracingScene( FSceneNode* Frame )
	{
		return Frame->Viewport->RenDev->TracesShadows() && !DrawingLoneActor;
	}
};
extern RENDER_API URender* GRender;

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
