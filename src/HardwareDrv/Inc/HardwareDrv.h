/*=============================================================================
	HardwareDrv.h: what the hardware render devices share (PLAN.md M54,
	M77): they draw what the Direct3D 7 device drew, the same way, through
	an API of their own.

	UHardwareRenderDevice keeps Direct3D 7's render states as Direct3D had
	them (FHardwareStates), set by the same calls in the same order, and
	makes the same vertices, texture conversions, texture stages, blending
	and fog. A device built on it (VulkanDrv, D3D12Drv) gives it textures,
	batches drawn with the states it asks for, and frames: an image of the
	frame's own, which ReadPixels reads as rendered, put on the window
	scaled to fit and with the player's brightness.

	It is a C++ class between URenderDevice and each device, not a class of
	its own to the engine: each device declares its class with this one as
	its Super, and its StaticConstructor calls this one's, which adds the
	settings they share to the device's class.
=============================================================================*/

#ifndef _INC_HARDWAREDRV
#define _INC_HARDWAREDRV

#include "SDLDrv.h"

/*-----------------------------------------------------------------------------
	The Collective's additions.
-----------------------------------------------------------------------------*/

// Poly flags of the game's own, as UnMeshRn.cpp sets them: the first takes
// PF_CloudWavy's bit, and the second has no name in Epic's code.
#define PF_Blended		0x00020000	/* STY_Blended: by the device's blend ratio. */
#define PF_Subtractive	0x20000000	/* STY_Subtractive. */

// Depth tests beyond the four UnRenDev.h names, which the game also asks for.
enum
{
	ZTEST_Greater	= 5,
	ZTEST_Always	= 6,
};

/*-----------------------------------------------------------------------------
	Direct3D 7's states.
-----------------------------------------------------------------------------*/

// The blend factors Direct3D used, as D3DBLEND_*. Its alpha blends with the
// same factors as the color.
enum EHardwareBlend
{
	HBLEND_Zero,
	HBLEND_One,
	HBLEND_SrcColor,
	HBLEND_InvSrcColor,
	HBLEND_SrcAlpha,
	HBLEND_InvSrcAlpha,
	HBLEND_DestColor,
};

// The depth tests, in the order Vulkan numbers them (Direct3D 12's are one
// more).
enum EHardwareCompare
{
	HCMP_Never,
	HCMP_Less,
	HCMP_Equal,
	HCMP_LessEqual,
	HCMP_Greater,
	HCMP_NotEqual,
	HCMP_GreaterEqual,
	HCMP_Always,
};

// Stage 0's color operation (D3DTSS_COLOROP).
enum EHardwareColorOp
{
	HCOLOROP_Modulate,			// Texture times diffuse.
	HCOLOROP_BlendDiffuseAlpha,	// Texture over diffuse by the diffuse alpha.
	HCOLOROP_Disable,			// The diffuse color alone.
};

//
// The render states the device sets, as Direct3D had them.
//
struct FHardwareStates
{
	UBOOL	AlphaBlendEnable;
	BYTE	SrcBlend;			// EHardwareBlend.
	BYTE	DestBlend;
	UBOOL	ZWriteEnable;
	BYTE	ZFunc;				// EHardwareCompare.
	UBOOL	AlphaTestEnable;	// Alpha greater than 127.
	UBOOL	SpecularEnable;
	UBOOL	FogEnable;			// Linear table fog.
	FColor	FogColor;
	FLOAT	FogStart;
	FLOAT	FogEnd;
	INT		ZBias;				// Direct3D 7's ZBIAS, 0 to 16.
	BYTE	ColorOp0;			// EHardwareColorOp.
	UBOOL	ColorOp1;			// Stage 1 multiplies by its texture.
	UBOOL	PointFilter0;		// Stage 0 samples without filtering.
};

/*-----------------------------------------------------------------------------
	Drawing.
-----------------------------------------------------------------------------*/

//
// A vertex as Direct3D 7 took it, transformed and lit (D3DFVF_XYZRHW): the
// devices' shaders read this layout. A mesh drawn with ray-traced shadows
// (PLAN.md M78) has what they take off its diffuse color after it.
//
struct FHardwareVertex
{
	FLOAT	SX, SY;			// On the screen, in pixels; centers are on whole numbers.
	FLOAT	SZ;				// Depth, 0 to 1.
	FLOAT	RHW;			// 1/W.
	FLOAT	U0, V0;			// Stage 0's texture coordinates.
	FLOAT	U1, V1;			// Stage 1's.
	DWORD	Diffuse;		// 0xAARRGGBB, as D3DCOLOR.
	DWORD	Specular;
	FLOAT	Shares[4];		// With SCENE_MeshShadows, each traced light's share of the diffuse color, by its color in the draw's record.
	FLOAT	Short[4];		// With SCENE_MeshShadows, how much less the diffuse color has, in red, green and blue, than its lights add up to, less what comes off it whatever the rays find; and that last, at most, in any of them.
	DWORD	Over;			// With SCENE_Overbright, the light past full that the diffuse color has as well, 0xAARRGGBB (PLAN.md M82).
};

// What a draw does, as the scene shaders' flags.
enum ESceneFlags
{
	SCENE_Texture0			= 1,
	SCENE_BlendDiffuseAlpha	= 2,
	SCENE_Texture1			= 4,
	SCENE_Specular			= 8,
	SCENE_AlphaTest			= 16,
	SCENE_Fog				= 32,
	SCENE_Shadows			= 64,	// Traced shadows come off the light map: stage 1's texture, or stage 0's without one.
	SCENE_MeshShadows		= 128,	// Traced shadows come off a mesh's diffuse color.
	SCENE_AO				= 256,	// With either, traced ambient occlusion darkens it as well (PLAN.md M79).
	SCENE_SoftShadows		= 512,	// With either, its lights are spheres, and their shadows soft (PLAN.md M79).
	SCENE_HalfLight0		= 1024,	// Stage 0's texture is a light or fog map with half its light, to go past full (PLAN.md M82).
	SCENE_HalfLight1		= 2048,	// Stage 1's is.
	SCENE_Overbright		= 4096,	// The vertices' Over adds to the diffuse color (PLAN.md M82).
	SCENE_AlphaToCoverage	= 8192,	// With SCENE_AlphaTest, the alpha is sharpened into coverage rather than tested (PLAN.md M87).
};

// A pipeline key's bit (see UHardwareRenderDevice::PipelineKey) for the
// draws that trace shadows, whose shader traces rays (PLAN.md M78).
#define PIPELINE_Traced		0x100

// A pipeline key's bit for alpha-tested draws that don't blend, with
// SmoothMaskedEdges: alpha to coverage (PLAN.md M87).
#define PIPELINE_AlphaToCoverage	0x200

// A pipeline key's bit, with PIPELINE_Traced, for the shader that traces
// as it was compiled before M93, with a ray query of its own for every
// place that traces: RTOPT EACHQUERY's, for measuring, and never one of the
// keys a device makes ahead (PLAN.md M93).
#define PIPELINE_TracedEach	0x400

//
// The scene shaders' constants (VulkanDrv's Scene.glsl, D3D12Drv's
// Scene.hlsl).
//
struct FSceneConstants
{
	FLOAT	FogColor[4];
	FLOAT	ScreenScale[2];
	FLOAT	FogEnd;
	FLOAT	FogScale;
	DWORD	Flags;
	DWORD	Pad;
	DWORD	TraceData[2];	// With SCENE_Shadows or SCENE_MeshShadows, where the device finds what the shadows need (VulkanDrv: its address).
};

// The samplers: filtering, and whether the mipmaps are used.
enum
{
	SAMPLER_Point	= 1,
	SAMPLER_Mips	= 2,
	SAMPLER_MAX		= 4,
};

//
// A texture in the cache, by its cache ID. Each device keeps its own kind,
// with what its API made for it.
//
struct FHardwareTexture
{
	QWORD	CacheID;
	UBOOL	BC1;				// DXT1's blocks; else 8 bits a channel, as FColor.
	INT		USize, VSize;		// Of its first level.
	INT		Levels;
	INT		FirstMip;			// The engine's first mipmap it has.
	FLOAT	UScale, VScale;		// Texture coordinates from texels.
	FColor	MaxColor;
	UBOOL	HalfLight;			// A light or fog map with half its light, which the shader doubles: the channels go past 127, twice full (PLAN.md M82).
};

//
// The state a batch of geometry is drawn with: what changes it ends the
// batch.
//
struct FHardwareDrawState
{
	DWORD				PipelineKey;	// See UHardwareRenderDevice::PipelineKey.
	UBOOL				ZWrite;
	INT					ZFunc;			// EHardwareCompare.
	INT					ZBias;
	FHardwareTexture*	Textures[2];
	INT					Samplers[2];
	FSceneConstants		Constants;
};

//
// A texture stage's texture.
//
struct FHardwareStage
{
	QWORD				TextureCacheID;
	FHardwareTexture*	Texture;
	FPlane				MaxColor;
	FLOAT				UScale, VScale;
	UBOOL				UseMips;
	void Flush()
	{
		TextureCacheID	= 0;
		Texture			= NULL;
		MaxColor		= FPlane(1,1,1,1);
	}
};

/*-----------------------------------------------------------------------------
	The scene, for ray-traced shadows (PLAN.md M78).
-----------------------------------------------------------------------------*/

//
// A masked triangle: the mask of its texture, by its index in the scene's
// Masks, and where its corners are on the texture, as fractions of it (1 is
// once across), in the order of its corners' indices.
//
struct FTraceMaskedTri
{
	INT		Mask;
	FLOAT	UV[3][2];
};

//
// Triangles that stop light: their corners, three indices a triangle into
// them, and each triangle's poly flags; and the masked ones, which stop it
// only where their textures are opaque, after them, with three indices
// each into the same corners.
//
struct FTraceGeometry
{
	TArray<FVector>	Verts;
	TArray<DWORD>	Indices;
	TArray<DWORD>	PolyFlags;
	TArray<DWORD>	MaskedIndices;
	TArray<FTraceMaskedTri> Masked;

	INT NumTris() const
	{
		return PolyFlags.Num();
	}
	INT NumMasked() const
	{
		return Masked.Num();
	}
	void AddTri( DWORD A, DWORD B, DWORD C, DWORD Flags )
	{
		INT i = Indices.Add( 3 );
		Indices(i+0) = A;
		Indices(i+1) = B;
		Indices(i+2) = C;
		PolyFlags.AddItem( Flags );
	}
	void AddMaskedTri( DWORD A, DWORD B, DWORD C, const FTraceMaskedTri& Tri )
	{
		INT i = MaskedIndices.Add( 3 );
		MaskedIndices(i+0) = A;
		MaskedIndices(i+1) = B;
		MaskedIndices(i+2) = C;
		Masked.AddItem( Tri );
	}

	// Empties it, keeping the room it had, for a frame like the last.
	void Reset()
	{
		Verts.Empty( Verts.Num() );
		Indices.Empty( Indices.Num() );
		PolyFlags.Empty( PolyFlags.Num() );
		MaskedIndices.Empty( MaskedIndices.Num() );
		Masked.Empty( Masked.Num() );
	}
	void Empty()
	{
		Verts.Empty();
		Indices.Empty();
		PolyFlags.Empty();
		MaskedIndices.Empty();
		Masked.Empty();
	}
};

//
// Where a masked texture is opaque: a bit a texel, set where the texel is
// drawn (a palette's first color is a hole, as the alpha test has it), in
// rows of USize. The level of detail is the finest no bigger than
// TRACE_MASK_SIZE a side.
//
struct FTraceMask
{
	UTexture*		Texture;
	INT				USize, VSize;
	FLOAT			UTile, VTile;	// How far in the world the texture spans on the Bsp before it repeats, at its DrawScale.
	TArray<DWORD>	Bits;
};
#define TRACE_MASK_SIZE		1024

//
// A mover: its brush's triangles, in the brush's own space, and where the
// brush is this frame.
//
struct FTraceMover
{
	AMover*			Actor;
	UModel*			Brush;			// Actor's, when it was taken.
	FTraceGeometry	Geometry;
	FBox			Bounds;			// A box round its corners, in the brush's space.
	FLOAT			ToWorld[3][4];	// From the brush's space to the world's: three rows of x, y, z and a translation.
	UBOOL			Visible;		// It is in the level this frame, and not hidden.
};

//
// A mesh Render drew this frame, in the frame's mesh geometry: its corners,
// in world space, from FirstVert, and its triangles from FirstTri, whose
// indices count from FirstVert (its masked ones' too).
//
struct FTraceMesh
{
	AActor*	Actor;
	INT		FirstVert, NumVerts;
	INT		FirstTri, NumTris;
	INT		FirstMasked, NumMasked;	// Its masked triangles, from FirstMasked in the geometry's.
	INT		Instance;	// The index of its actor's first mesh in the frame's, which all its actor's meshes go by.
};

//
// The room a light has around it, when shadows are soft (PLAN.md M79): it
// is a sphere of TRACE_LIGHT_SIZE, cut off on each axis where the Bsp comes
// nearer, so that no part of it sits in a wall or a ceiling and shadows
// what it lights. Lo and Hi are how far it reaches towards -X, -Y, -Z and
// +X, +Y, +Z from Location, where it was when the room was measured.
//
struct FTraceLightRoom
{
	FVector	Location;
	FVector	Lo, Hi;
};
#define TRACE_LIGHT_SIZE	24.f

//
// Where the frame's first master view looks from, for a pass that traces
// from the eye (RTDEBUG BVH): a pixel's centre on the frame, at (PX, PY) as
// a shader has it, looks along
//
//	XAxis * (PX-CenterX)/ProjZ + YAxis * (PY-CenterY)/ProjZ + ZAxis
//
// from Origin, as URender projects a point (UnRender.cpp, Project).
//
struct FTraceView
{
	FVector	Origin;
	FVector	XAxis, YAxis, ZAxis;	// The view's right, down and ahead, in world space.
	FLOAT	CenterX, CenterY;
	FLOAT	ProjZ;
	INT		X, Y, XL, YL;			// Where on the frame it is drawn, in pixels.
};

// What RTDEBUG shows in place of the frame, or over it.
enum ETraceDebug
{
	TRACEDEBUG_Off,
	TRACEDEBUG_Shadow,	// The light maps and the meshes' light alone, with what the shadows take off them in red.
	TRACEDEBUG_Lights,	// How many lights each pixel of a light map or a mesh traces, from none (grey) to four (red).
	TRACEDEBUG_BVH,		// What the eye's rays hit in the acceleration structures.
	TRACEDEBUG_AO,		// The ambient occlusion alone, from black (all of it) to white (none).
	TRACEDEBUG_Rays,	// How many rays each pixel of a light map or a mesh traces: black for none, and a step brighter for each.
};

// With the view, in what the shaders are told, for measuring (RTMODE,
// PLAN.md M92, M93): EVERYRAY has them trace the rays that can't change a
// pixel as well (M91); NORAYS, no ray at all, each answering that nothing
// was in its way; NOLIGHTS, no light looked at, so no ray either.
#define TRACEDEBUG_EveryRay		0x100
#define TRACEDEBUG_NoRays		0x200
#define TRACEDEBUG_NoLights		0x400

// The most lights a surface's shadows are traced from: the strongest of its
// light map's. Each pixel traces the four strongest of these where it is.
#define TRACE_SURFACE_LIGHTS	16

//
// What the shadows on a surface's light map need: where the surface is, and
// the lights they are traced from.
//
struct FTraceSurface
{
	FTraceView	View;		// The frame it is drawn in, to find each pixel in the world.
	FVector		Normal;		// Its plane's, in world space.
	INT			Mover;		// The mover it is part of, by its index in Movers, or INDEX_NONE; a mover doesn't shadow itself.
	UBOOL		Masked;		// It is masked: a sheet with holes, lit from both sides, whose rays start towards the light, not the eye.
	INT			NumLights;
	INT			Lights[TRACE_SURFACE_LIGHTS];	// By their index in the frame's Lights.
	UBOOL		Baked[TRACE_SURFACE_LIGHTS];	// The light map has the Bsp's shadows in this light.
	FVector		Bounce;		// The most bounce light gives back where the shadows take light off (PLAN.md M80); nothing without it.

	// What says which rays needn't be traced (PLAN.md M91).
	FBox		Bounds;		// A box round wherever its pixels can be in the world, as it is drawn; not valid where that isn't known.
	FLOAT		StartOff;	// How far from its pixel a ray starts, at most.
	DWORD		Clear;		// A bit a light: one with Baked that no mover or mesh can stand in the way of, anywhere in Bounds, this frame. Known once the frame's meshes are (FindClearLights).
};

// How far outside its polygon, in pixels, a pixel that traces can be: one
// that the polygon covers some samples of, or one of a 2x2 block that it
// covers part of, which soft shadows and ambient occlusion trace whole
// (PLAN.md M79). The shader finds such a pixel on the polygon's plane.
#define TRACE_PIXEL_MARGIN		2.f

// The furthest from its pixel a ray may start for FindClearLights to say
// anything about the surface: further (a surface very far away) and all its
// rays are traced.
#define TRACE_MAX_START_OFF		40.f

// The most lights a mesh's shadows are traced from: the strongest of those
// that light it, where it stands.
#define TRACE_ACTOR_LIGHTS		4

//
// What the shadows on a mesh need, as its draws with one texture have them:
// where it is drawn, its own instance, and the lights they are traced from.
//
struct FTraceActorShadows
{
	FTraceView	View;		// The frame it is drawn in, to find each pixel in the world.
	INT			Mesh;		// Its instance, by its first mesh's index in Meshes, or INDEX_NONE; a mesh doesn't shadow itself.
	INT			NumLights;
	INT			Lights[TRACE_ACTOR_LIGHTS];	// By their index in the frame's Lights.
	FPlane		Colors[TRACE_ACTOR_LIGHTS];	// What each one's share scales, as the draws' diffuse color has it; W is 1 if the original didn't light the mesh with it (FTraceActorLight::Hidden).
	FVector		Bounce;		// As FTraceSurface's, in the draws' diffuse color.
};

//
// What shadows are traced against: the level's Bsp and movers, taken when
// the level is first drawn, and the meshes and lights of the frame.
//
struct FTraceScene
{
	ULevel*				Level;		// Whose the Bsp and the movers are; NULL for none.
	INT					Serial;		// Counts the levels taken and let go, so a device knows its own copy is stale.
	FTraceGeometry		World;		// The Bsp in world space, without the movers.
	TArray<FTraceMover>	Movers;

	// The masked textures the level's triangles and the meshes' have, which
	// are kept with the level, by their index in Masks.
	TArray<FTraceMask>	Masks;
	TMap<UTexture*,INT>	MaskIndex;

	// The frame's.
	UBOOL				FrameTaken;	// The lights, the view and the movers' places are this frame's.
	FTraceView			View;
	FTraceGeometry		MeshGeometry;
	TArray<FTraceMesh>	Meshes;
	TArray<FTraceLight>	Lights;
	TMap<AActor*,INT>	LightIndex;	// Each light's index in Lights, by its actor.
	TArray<FTraceLightRoom> LightRooms;	// With soft shadows, each light's room, as Lights has them.
	TMap<AActor*,FTraceLightRoom> RoomCache;	// The rooms measured in the level, by the light's actor.
	UBOOL				Reported;	// The first frame of the level has been logged.

	// The light maps drawn with shadows this frame, in the order the device
	// was given them (TraceSurfaceData): their Clear is known at its end.
	TArray<FTraceSurface> Surfaces;
	INT					ClearSurfaces;	// How many of them had lights, all clear, in the last frame: those traced no shadows.

	// The surface about to be drawn: its light map's lights, as Render gave
	// them (TraceSurface), and the mover it is part of.
	UBOOL				SurfTaken;
	AActor*				SurfOwner;
	TArray<FTraceSurfLight> SurfLights;

	// The mesh being drawn: how Render lights it (TraceActor), which of its
	// lights are traced, and what the device gave for the draws, for the
	// texture whose MaxColor ActorColor is.
	UBOOL				ActorTaken;
	FTraceActor			Actor;		// Its Lights are ActorLights.
	TArray<FTraceActorLight> ActorLights;
	INT					ActorTraced[TRACE_ACTOR_LIGHTS];	// The traced ones, by their index in ActorLights.
	FTraceActorShadows	ActorShadows;
	QWORD				ActorData;
	FPlane				ActorColor;

	// The zone the surface about to be drawn is in, as Render lights it.
	INT					SurfZone;

	// With bounce light (PLAN.md M80), each zone's: what its surfaces
	// reflect on average, made on the level's first frame.
	ULevel*				BounceLevel;	// Whose zones ZoneBounce has, or NULL.
	FVector				ZoneBounce[FBspNode::MAX_ZONES];
};

/*-----------------------------------------------------------------------------
	Pipelines made ahead (PLAN.md M88).
-----------------------------------------------------------------------------*/

//
// The file a device keeps its pipelines in, in System/: the pipeline keys
// the game has used, which the device makes as it starts, and its API's
// cache of them. A file made for other keys or another driver, or damaged,
// is set aside (renamed to .old) and the device starts with none.
//
struct FPipelineFile
{
	DWORD			KeyVersion;		// What the device's keys mean: it changes this when they change.
	TArray<BYTE>	Identity;		// The driver's, as the device knows it.
	TArray<DWORD>	Keys;			// In the order they were first used.
	TArray<BYTE>	Blob;			// The API's cache.

	// Reads the file into Keys and Blob, for KeyVersion and Identity.
	// Returns 0, with them empty, if there is none or it was set aside.
	UBOOL Load( const TCHAR* Filename, const TCHAR* ApiName );

	// Writes the file, through a temporary one renamed over it.
	UBOOL Save( const TCHAR* Filename, const TCHAR* ApiName );
};

/*-----------------------------------------------------------------------------
	UHardwareRenderDevice.
-----------------------------------------------------------------------------*/

class UHardwareRenderDevice : public URenderDevice
{
public:
	// What DECLARE_CLASS would give, for CPP_PROPERTY and the devices'
	// Super; StaticClass stays URenderDevice's.
	typedef URenderDevice Super;
	typedef UHardwareRenderDevice ThisClass;

	// Options, which each device's class has under its own name in the ini.
	BITFIELD		UseMipmapping GCC_BASE(URenderDevice);
	BITFIELD		UseTrilinear;
	BITFIELD		UseMultitexture;
	BITFIELD		UseVertexFog;		// Fogged gouraud polygons in one pass, by the specular color.
	BITFIELD		UseDistanceFog;
	BITFIELD		UsePrecache;
	BITFIELD		UseVSync;
	INT				MultiSamples;		// Samples a pixel, for smoother edges; 1 draws as the original did.
	INT				Anisotropy;			// Anisotropic texture filtering up to this; 1 filters as the original did.
	BITFIELD		RayTracedShadows;	// Shadows traced against the scene, on top of the original lighting (PLAN.md M78).
	BITFIELD		RayTracedAO;		// With them, ambient occlusion traced as well (PLAN.md M79).
	BITFIELD		RayTracedSoftShadows;	// With them, soft shadows: each light a small sphere (PLAN.md M79).
	FLOAT			RayTracedBounce;	// With them, bounce light given back where the shadows darken, this strong; 0 for none (PLAN.md M80).
	BITFIELD		UnclampedLightMaps;	// Light maps and meshes lit past the original's ceiling, up to twice it (PLAN.md M82).
	BITFIELD		SmoothMaskedEdges;	// With multisampling, masked textures' edges smoothed by alpha to coverage (PLAN.md M87).

	// The window.
	SDL_Window*		Window;
	UBOOL			SwapchainStale;		// The window changed; its swapchain is made again.

	// The frame, drawn in an image of its own.
	INT				FrameX, FrameY;
	UBOOL			ColorReady;			// That image holds a frame, ready for sampling.
	UBOOL			InFrame;			// Between Lock and Unlock.
	UBOOL			Uploading;			// Texture uploads are being recorded, for before the frame's drawing.
	UBOOL			SupportsBC;			// The device takes DXT1 textures as they are.
	UBOOL			RayTracing;			// RayTracedShadows is on, and the device started with what tracing needs.
	UBOOL			AlphaToCoverage;	// SmoothMaskedEdges is on, and the device started with more than one sample a pixel.
	TCHAR			NoRayTracing[256];	// Why the device can't trace rays, or empty if it can (the settings overlay's GetRayTracing).

	// Textures.
	TMap<QWORD,FHardwareTexture*> Textures;
	TArray<FHardwareTexture*> RetiredTextures;	// To destroy once the frame that uses them is done.
	FHardwareTexture*	WhiteTexture;			// Stands in for a stage without one.
	DWORD			AlphaPalette[NUM_PAL_COLORS];

	// What is being drawn.
	FHardwareStates	States;
	FHardwareStage	Stages[2];
	DWORD			CurrentPolyFlags;
	FLOAT			ProjectionZ33, ProjectionZ43;	// Direct3D's projection: depth from 1/W.
	FPlane			FlashScale;
	FPlane			FlashFog;
	DWORD			LockFlags;
	BYTE*			HitData;
	INT*			HitSize;
	TArray<FHardwareVertex>	BatchVerts;		// Room for the batch; the first NumBatchVerts are in it.
	TArray<DWORD>	BatchIndices;
	INT				NumBatchVerts;
	INT				NumBatchIndices;
	FHardwareDrawState BatchState;
	UBOOL			BatchStateValid;	// BatchState is what the device has set.

	// Blending and fog.
	FLOAT			BlendRatio;
	FLOAT			FogDistance;
	FColor			FogColor;
	UBOOL			FogColorIsBlack;
	UBOOL			FogIsBlack;
	FLOAT			Gamma;

	// Stats.
	INT				StatSurfs, StatPolys, StatTiles, StatBatches, StatUploads;

	// What shadows are traced against, while RayTracing.
	FTraceScene		Trace;
	BYTE			TraceDebug;			// ETraceDebug, from the RTDEBUG command.
	UBOOL			TraceMuted;			// RTMODE OFF: nothing is traced, though the device could.
	DWORD			TraceFlags;			// RTMODE's EVERYRAY, NORAYS and NOLIGHTS, as TRACEDEBUG_ bits.
	UBOOL			TraceRebuild;		// RTOPT REBUILD: every acceleration structure of a frame is built or refitted, changed or not, as before M93.
	UBOOL			TraceAllTraced;		// RTOPT ALLTRACED: a light map with nothing to trace is drawn with the shader that traces all the same, as before M93.
	UBOOL			TraceOneFrame;		// RTOPT ONEFRAME: a frame isn't recorded until the device has drawn the last one, as before M93.
	UBOOL			TraceEachQuery;		// RTOPT EACHQUERY: the shader that traces has a ray query for every place that does, as before M93.
	FLOAT			TraceBounce;		// RayTracedBounce as the settings have it, which RTMODE FULL puts back.
	FLOAT			FrameGpuMs;			// How long the last finished frame's commands took the GPU, in milliseconds; less than 0 if the device can't say.
	FLOAT			FrameBuildMs;		// How much of that went before its drawing: its uploads, and the acceleration structures' builds.
	FLOAT			FrameWaitMs;		// How long the CPU waited for that frame to finish before it could start the next.
	QWORD			ShadowData;			// What the device gave for the shadows of the light map or mesh being drawn, or 0.
	DWORD			ShadowKind;			// SCENE_Shadows or SCENE_MeshShadows, which ShadowData is for.
	UBOOL			OverbrightDraw;		// The vertices being drawn have light past full in Over (PLAN.md M82).

	// Pipelines made ahead (PLAN.md M88): the keys of the pipelines the game
	// has used, from the file and since, and whether any came since the file
	// was written.
	TArray<DWORD>	PipelineKeys;
	UBOOL			NewPipelines;

	// Constructors.
	void StaticConstructor();

	// UObject interface.
	void ShutdownAfterError();

	// URenderDevice interface.
	UBOOL Init( UViewport* InViewport, INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	UBOOL SetRes( INT NewX, INT NewY, INT NewColorBytes, UBOOL Fullscreen );
	void Exit();
	void Flush();
	UBOOL Exec( const TCHAR* Cmd, FOutputDevice& Ar );
	void Lock( FPlane FlashScale, FPlane FlashFog, FPlane ScreenClear, DWORD RenderLockFlags, BYTE* HitData, INT* HitSize );
	void Unlock( UBOOL Blit );
	void DrawComplexSurface( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet );
	void DrawGouraudPolygon( FSceneNode* Frame, FTextureInfo& Info, FTransTexture** Pts, int NumPts, DWORD PolyFlags, FSpanBuffer* Span );
	void DrawTile( FSceneNode* Frame, FTextureInfo& Info, FLOAT X, FLOAT Y, FLOAT XL, FLOAT YL, FLOAT U, FLOAT V, FLOAT UL, FLOAT VL, class FSpanBuffer* Span, FLOAT Z, FPlane Color, FPlane Fog, DWORD PolyFlags );
	void Draw2DLine( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FVector P1, FVector P2 );
	void Draw2DPoint( FSceneNode* Frame, FPlane Color, DWORD LineFlags, FLOAT X1, FLOAT Y1, FLOAT X2, FLOAT Y2, FLOAT Z );
	void ClearZ( FSceneNode* Frame );
	void PushHit( const BYTE* Data, INT Count );
	void PopHit( INT Count, UBOOL bForce );
	void GetStats( TCHAR* Result );
	void ReadPixels( FColor* Pixels, INT BitCount );
	void EndFlash();
	void SetFogActive( UBOOL bActive, UBOOL bBlack );
	UBOOL SetFogDistance( FLOAT Distance, FColor Color );
	UBOOL SetBlendRatio( FLOAT Ratio );
	UBOOL SetDepthBias( FLOAT Bias );
	UBOOL SetZBufferTest( EZBufferTest Test );
	void PrecacheTexture( FTextureInfo& Info, DWORD PolyFlags );
	UBOOL TracesShadows();
	UBOOL Tracing() const { return RayTracing && !TraceMuted; }
	void TraceScene( FSceneNode* Frame, const FTraceLight* Lights, INT NumLights );
	void TraceSurface( FSceneNode* Frame, AActor* Owner, INT iZone, const FTraceSurfLight* Lights, INT NumLights );
	void TraceMesh( FSceneNode* Frame, AActor* Owner, const FVector* Verts, INT NumVerts, const FTraceTri* Tris, INT NumTris );
	void TraceActor( FSceneNode* Frame, const FTraceActor* Actor );
	void TraceLevelGone( ULevel* Level );
	UBOOL UnclampedLighting();

	// UHardwareRenderDevice interface: the drawing.
	void SetBlending( DWORD PolyFlags );
	void SetTexture( INT Stage, FTextureInfo& Info, DWORD PolyFlags, UBOOL Precache );
	FHardwareVertex* AddFan( INT NumPts );
	FHardwareVertex* AddLineStrip( INT NumPts );
	void CommitState( UBOOL Lines );
	void FlushBatch();
	void RetireTextures( INT Count=MAXINT );
	void ReleaseTextures();
	static DWORD PipelineKey( const FHardwareStates& S, UBOOL Lines );
	void NotePipeline( DWORD Key );

	// UHardwareRenderDevice interface: the scene shadows are traced against
	// (TraceScene.cpp).
	void TakeTraceLevel( ULevel* Level );
	void MeasureLightRoom( const FTraceLight& Light, FTraceLightRoom& Room );
	void TakeTraceMover( AMover* Mover );
	INT TraceMask( UTexture* Texture );
	void PlaceTraceMovers();
	void StartTraceFrame();
	void EndTraceFrame();
	void FindClearLights();
	void MakeTraceView( FSceneNode* Frame, FTraceView& View );
	QWORD TraceSurfaceShadows( FSceneNode* Frame, FSurfaceInfo& Surface, FSurfaceFacet& Facet );
	QWORD TraceActorShadows( DWORD PolyFlags );
	void LightTraceVertex( FHardwareVertex& V, const FTransTexture& P );
	void MakeZoneBounce();
	FVector ZoneBounce( INT iZone, const FPlane& Scale );

	// UHardwareRenderDevice interface: what a device that traces shadows
	// does with its API. Only a device that sets RayTracing is asked.

	// The frame's scene is complete, its drawing done but for this: builds
	// what the API traces against, from Trace, and draws what TraceDebug
	// asks for over the frame.
	virtual void TraceFrame() {}

	// What was built from the level is no longer needed: the level is gone.
	virtual void ReleaseTraceLevel() {}

	// A surface's light map is about to be drawn with shadows: what the
	// draws' shaders need is put where they find it, and FSceneConstants'
	// TraceData says where. Returns that, or 0 for no shadows.
	virtual QWORD TraceSurfaceData( const FTraceSurface& Surface ) { return 0; }

	// The same, for a mesh's draws with one texture.
	virtual QWORD TraceActorData( const FTraceActorShadows& Actor ) { return 0; }

	// UHardwareRenderDevice interface: what each device does with its API.

	// Writes the pipelines the device made to its file, if new ones were
	// made since it was last written (PLAN.md M88).
	virtual void SavePipelines() {}

	// The API's name, for the log.
	virtual const TCHAR* ApiName()=0;

	// The viewport's blit flag for the device's windows (BLIT_Vulkan, BLIT_D3D12).
	virtual DWORD BlitFlag()=0;

	// Starts the device on the window, or returns 0 with the reason logged;
	// stops it, letting go of everything it made. (Stopping a device that
	// didn't start, or only partly, is fine.)
	virtual UBOOL StartDevice()=0;
	virtual void StopDevice()=0;
	virtual UBOOL DeviceStarted()=0;

	// Waits until the device is done with every frame it was given.
	virtual void WaitIdle()=0;

	// A frame: begun with the depth cleared, and the color cleared to
	// ScreenClear if asked; ended, and shown on the window if Blit.
	virtual void BeginFrame( FPlane ScreenClear )=0;
	virtual void EndFrame( UBOOL Blit )=0;

	// Clears the depth of the whole frame, in the middle of it.
	virtual void ClearDepth()=0;

	// Sets what the next batch is drawn with: S, where BatchState (if
	// BatchStateValid) is what was set before.
	virtual void ApplyState( const FHardwareDrawState& S )=0;

	// Draws the batch's NumBatchIndices indices of NumBatchVerts vertices,
	// with what ApplyState last set.
	virtual void DrawBatch( UBOOL Lines )=0;

	// The last frame's pixels, FrameX by FrameY, as FColor's bytes. Returns 0
	// if they can't be had.
	virtual UBOOL ReadFrame( TArray<DWORD>& Pixels )=0;

	// Textures: made, then their levels written between StartUpload and
	// FinishUpload, before the frame that uses them is drawn. UploadLevel
	// returns where to write Rows rows of RowSize bytes each, Pitch bytes
	// apart. DestroyTexture lets go of one no frame uses any more.
	virtual FHardwareTexture* CreateTexture( QWORD CacheID, UBOOL BC1, INT USize, INT VSize, INT Levels )=0;
	virtual void StartUpload( FHardwareTexture* Tex )=0;
	virtual BYTE* UploadLevel( FHardwareTexture* Tex, INT Level, INT RowSize, INT Rows, INT& Pitch )=0;
	virtual void FinishUpload( FHardwareTexture* Tex )=0;
	virtual void DestroyTexture( FHardwareTexture* Tex )=0;
};

#endif

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
