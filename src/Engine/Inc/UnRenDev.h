/*=============================================================================
	UnRenDev.h: 3D rendering device class.

	Copyright 1997-1999 Epic Games, Inc. All Rights Reserved.
	Compiled with Visual C++ 4.0. Best viewed with Tabs=4.

	Revision history:
		* Created by Tim Sweeney
=============================================================================*/

#ifndef _UNRENDEV_H_
#define _UNRENDEV_H_

/*------------------------------------------------------------------------------------
	URenderDevice.
------------------------------------------------------------------------------------*/

// Flags for locking a rendering device.
enum ELockRenderFlags
{
	LOCKR_ClearScreen	    = 1,
	LOCKR_LightDiminish     = 2,
};
enum EDescriptionFlags
{
	RDDESCF_Certified       = 1,
	RDDESCF_Incompatible    = 2,
	RDDESCF_LowDetailWorld  = 4,
	RDDESCF_LowDetailSkins  = 8,
	RDDESCF_LowDetailActors = 16,
};

// Depth tests a device can be set to.
enum EZBufferTest
{
	ZTEST_Less         = 1,
	ZTEST_LessEqual    = 2,
	ZTEST_Equal        = 3,
	ZTEST_GreaterEqual = 4,
};

/*------------------------------------------------------------------------------------
	The scene, for a device that traces shadows (PLAN.md M78).
------------------------------------------------------------------------------------*/

// How a light changes, as UnLight.cpp's FLightManager::AddLight sorts it.
// The light maps already hold the shadows the Bsp casts in the light of a
// light that stays where it is (static or dynamic), but not those of one
// that moves.
enum ETraceLightKind
{
	TRACELIGHT_Static	= 0,	// Neither moves nor changes.
	TRACELIGHT_Dynamic	= 1,	// Changes, but stays where it is.
	TRACELIGHT_Moving	= 2,	// Moves.
};

//
// A light as it is in the frame, in world space.
//
struct FTraceLight
{
	AActor*	Actor;
	FVector	Location;
	FVector	Direction;	// Where it points, for the effects that have a direction.
	FPlane	Color;		// Its color and brightness at the moment, as UnLight.cpp lights with them.
	FLOAT	Radius;		// WorldLightRadius.
	BYTE	Kind;		// ETraceLightKind.
	BYTE	Effect;		// ELightEffect.
	BYTE	Cone;		// LightCone.
	UBOOL	SpecialLit;	// It lights only special-lit surfaces and actors.
	FLOAT	Phase;		// Where an animated effect is at the moment (URender::TraceScene says how each counts it).
};

//
// A light of the surface about to be drawn, as its light map has it. A
// light with shadow bits had the Bsp's shadows baked into the map; the
// others (moving lights, and a mover's static ones) light it without any.
//
struct FTraceSurfLight
{
	AActor*	Actor;
	UBOOL	Baked;		// The light map holds the Bsp's shadows in its light.
};

//
// A light of a mesh about to be drawn, as UnLight.cpp's FLightManager::Light
// lights the mesh's vertices with it.
//
struct FTraceActorLight
{
	AActor*	Actor;
	FVector	Location;	// In the frame's space, as the mesh's points are.
	FPlane	Color;		// What its share at a point scales: its color now, fading in or out as it is.
	FLOAT	Radius;
	UBOOL	Hidden;		// The Bsp hides it from the mesh's centre: it lights the mesh only where traced rays find it, and if they aren't traced, not at all.
};

//
// A mesh about to be drawn, and how its vertices are lit: each light's share
// at a point, as FLightManager::Light works it out, times Scale, added up
// and to Ambient.
//
struct FTraceActor
{
	AActor*					Actor;		// The mesh's.
	FVector					Ambient;
	FLOAT					Scale;
	FLOAT					Specular;	// The lit actor's.
	const FTraceActorLight*	Lights;
	INT						NumLights;
};

//
// A mesh's triangle, by its vertices, with the flags it is drawn with. A
// masked one has the texture whose holes let light through it, and where
// its corners are on that texture, as fractions of it (1 is once across).
//
struct FTraceTri
{
	INT			iVertex[3];
	DWORD		PolyFlags;
	UTexture*	Texture;	// With PF_Masked, its texture; NULL lets light through all of it.
	FLOAT		U[3], V[3];
};

//
// A low-level 3D rendering device.
//
class ENGINE_API URenderDevice : public USubsystem
{
	DECLARE_ABSTRACT_CLASS(URenderDevice,USubsystem,CLASS_Config,Engine)

	// Variables.
	BYTE			DecompFormat GCC_BASE(USubsystem);
	INT				RecommendedLOD;
	UViewport*		Viewport;
	FString			Description;
	DWORD			DescFlags;
	BITFIELD		SpanBased;
	BITFIELD		FullscreenOnly;
	BITFIELD		SupportsFogMaps;
	BITFIELD		SupportsDistanceFog;
	BITFIELD		VolumetricLighting;
	BITFIELD		ShinySurfaces;
	BITFIELD		Coronas;
	BITFIELD		HighDetailActors;
	BITFIELD		SupportsTC;
	BITFIELD		PrecacheOnFlip;
	BITFIELD		SupportsLazyTextures;
	BITFIELD		PrefersDeferredLoad;
	BITFIELD		DetailTextures;
	BITFIELD		Pad1[8];
	DWORD			Pad0[8];

	// Constructors.
	void StaticConstructor();

	// URenderDevice low-level functions that drivers must implement.
	virtual void Placeholder() {}
	virtual UBOOL Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )=0;
	virtual UBOOL SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen )=0;
	virtual void Exit()=0;
	virtual void Flush()=0;
	virtual UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
	virtual void Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize )=0;
	virtual void Unlock( UBOOL Blit )=0;
	virtual void DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet )=0;
	virtual void DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span )=0;
	virtual void DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, class FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags )=0;
	virtual void Draw3DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector OrigP, FVector OrigQ );
	virtual void Draw2DClippedLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 );
	virtual void Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 )=0;
	virtual void Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z )=0;
	virtual void ClearZ( FSceneNode* Frame )=0;
	virtual void PushHit( const BYTE* Data, INT Count )=0;
	virtual void PopHit( INT Count, UBOOL bForce )=0;
	virtual void GetStats( TCHAR* Result )=0;
	virtual void ReadPixels( FColor* Pixels, INT BitCount )=0;
	virtual void EndFlash() {}
	virtual void SetFogActive( UBOOL bActive, UBOOL bBlack )=0;
	virtual UBOOL SetFogDistance( FLOAT Distance, FColor Color )=0;
	virtual UBOOL SetBlendRatio( FLOAT Ratio )=0;
	virtual UBOOL SetDepthBias( FLOAT Bias )=0;
	virtual UBOOL SetZBufferTest( EZBufferTest Test )=0;
	virtual void DrawStats( FSceneNode* Frame ) {}
	virtual void SetSceneNode( FSceneNode* Frame ) {}
	virtual void PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags ) {}

	// Ray-traced shadows (PLAN.md M78). A device that traces them says so,
	// and Render then gives it the scene, in world space; to any other device
	// these are never called. They add no variables, so the class's layout,
	// which script shares, stays as it was.
	//
	// TraceScene comes before each master frame is drawn, with the level's
	// lights as they are in it. TraceMesh comes with each mesh drawn in the
	// level, once Render has posed it: its vertices and the triangles they
	// make. TraceSurface comes before a surface with a light map is drawn
	// (DrawComplexSurface), with the lights its light map was made with, the
	// mover it belongs to, if any, and the zone it is drawn in. TraceActor
	// comes once Render has found the lights of a mesh it draws in the
	// level, before its triangles (DrawGouraudPolygon), with them; and with
	// NULL once they are drawn.
	// TraceLevelGone comes as a level is destroyed (ULevel::Destroy), to
	// every device, whether it traces or not.
	virtual UBOOL TracesShadows() { return 0; }
	virtual void TraceScene( FSceneNode* Frame, const FTraceLight* Lights, INT NumLights ) {}
	virtual void TraceSurface( FSceneNode* Frame, AActor* Owner, INT iZone, const FTraceSurfLight* Lights, INT NumLights ) {}
	virtual void TraceMesh( FSceneNode* Frame, AActor* Owner, const FVector* Verts, INT NumVerts, const FTraceTri* Tris, INT NumTris ) {}
	virtual void TraceActor( FSceneNode* Frame, const FTraceActor* Actor ) {}
	virtual void TraceLevelGone( ULevel* Level ) {}

	// Whether the device draws light past the original's ceiling (PLAN.md
	// M82): Render then builds light maps whose channels go on to 255,
	// twice the 127 they stopped at, and lights meshes up to 2 rather than
	// 1, and the device draws them so.
	virtual UBOOL UnclampedLighting() { return 0; }
};

#endif
/*------------------------------------------------------------------------------------
	The End.
------------------------------------------------------------------------------------*/
