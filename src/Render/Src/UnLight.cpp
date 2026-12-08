/*=============================================================================
	UnLight.cpp: the lighting of surfaces and actors.
=============================================================================*/

#include "Render.h"
#include <math.h>

/*-----------------------------------------------------------------------------
	Approximate math.
-----------------------------------------------------------------------------*/

FLOAT SqrtManTbl[2<<APPROX_MAN_BITS];
FLOAT DivSqrtManTbl[1<<APPROX_MAN_BITS];
FLOAT DivManTbl[1<<APPROX_MAN_BITS];
FLOAT DivSqrtExpTbl[1<<APPROX_EXP_BITS];
FLOAT DivExpTbl[1<<APPROX_EXP_BITS];


/*-----------------------------------------------------------------------------
	FLightManager.
-----------------------------------------------------------------------------*/

// Generates one light's illumination map from its shadow map.
typedef void (*LIGHT_SPATIAL_FUNC)( FTextureInfo& Tex, class FLightInfo* Info, BYTE* Src, BYTE* Dest );

// A light effect.
struct FLocalEffectEntry
{
	LIGHT_SPATIAL_FUNC	SpatialFxFunc;		// Applies the effect's shape.
	INT					IsSpatialDynamic;	// Whether the shape changes over time.
	INT					IsMergeDynamic;		// Whether merging changes over time.
};

// The kinds of lights.
enum ELightKind
{
	ALO_StaticLight		= 0,	// Doesn't move or change.
	ALO_DynamicLight	= 1,	// Changes, doesn't move.
	ALO_MovingLight		= 2,	// Moves.
	ALO_NotLight		= 3,	// Only volumetric.
};

// A light, as it applies to the current surface or actor.
class FLightInfo
{
public:
	// All lights.
	AActor*		Actor;					// The light itself.
	ELightKind	Opt;
	FVector		Location;				// In screenspace.
	FLOAT		Radius;
	FLOAT		RRadius;				// 1/Radius.
	FLOAT		RRadiusMult;			// Squared distance to table index.
	FLOAT		Brightness;				// At the moment.
	FLOAT		Diffuse;				// Multiplies the table's value.
	BYTE*		IlluminationMap;
	BYTE*		ShadowBits;
	UBOOL		IsVolumetric;
	UBOOL		IsDistanceFog;			// Its illumination scales what is there.
	UBOOL		HiddenFromActor;		// The Bsp hides it from the actor's centre; it lights the actor in full for a device that traces its shadows.

	// Where on the map it can be.
	INT			MinU, MaxU, MinV, MaxV;

	// Volumetric lights.
	FLOAT		VolRadius;
	FLOAT		VolRadiusSquared;
	FLOAT		VolBrightness;
	FLOAT		LocationSizeSquared;
	FLOAT		RVolRadius;
	FLOAT		RVolRadiusSquared;
	UBOOL		VolInside;				// The viewer is inside.

	// Effect.
	FLocalEffectEntry Effect;

	// Colors.
	FPlane		FloatColor;
	FPlane		VolumetricColor;
	FColor*		Palette;				// FloatColor by illumination.
	FColor*		VolPalette;				// VolumetricColor by fog.

	// Functions.
	void ComputeFromActor( FTextureInfo* Map, FSceneNode* Frame );
};

// The lighting subsystem.
class FLightManager : public FLightManagerBase
{
public:
	// FLightManagerBase interface.
	void Init();
	void Exit();
	DWORD SetupForActor( FSceneNode* Frame, AActor* Actor, FVolActorLink* LeafLights, FActorLink* Volumetrics );
	void SetupForSurf( FSceneNode* Frame, FCoords& FacetCoords, FBspDrawList* Draw, FTextureInfo*& LightMap, FTextureInfo*& FogMap, UBOOL Merged );
	void FinishSurf();
	void FinishActor();
	void TraceActor( AActor* Owner );
	FLOAT FindBrightest( FVector Location, AActor*& Last );
	FPlane Light( FTransSample& Point, DWORD PolyFlags );
	FPlane Fog( FTransSample& Point, DWORD PolyFlags );

	// Types.
	enum {MAX_LIGHTS=256};
	typedef DWORD FILTER_TAB[4];

	// Effects.
	static void spatial_None		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_DistanceFog	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_SearchLight	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Rotor		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_SlowWave	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_FastWave	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_CloudCast	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Shock		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Disco		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Cylinder	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Interference( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Spotlight	( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Test		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_NonIncidence( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );
	static void spatial_Shell		( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest );

	// Implementation.
	static void Merge( FTextureInfo& Tex, BYTE LightEffect, INT Key, FLightInfo* Light, DWORD* Stream, DWORD* Dest );
	static void MergeDistanceFog( FTextureInfo& Tex, BYTE LightEffect, INT Key, FLightInfo* Light, DWORD* Stream, DWORD* Dest );
	static FLOAT Volumetric( FLightInfo* Info, FVector& Vertex );
	void ShadowMapGen( FTextureInfo& Tex, BYTE* SrcBits, BYTE* Dest1 );
	UBOOL AddLight( AActor* Actor, AActor* Other );

	// Variables.
	static FCoords			*MapCoords, MapUncoords;
	static FVector			VertexBase, VertexDU, VertexDV;
	static FSceneNode*		Frame;
	static ULevel*			Level;
	static FMemMark			Mark;
	static INT				ShadowMaskU, ShadowMaskSpace, ShadowSkip;
	static INT				StaticLights, DynamicLights, MovingLights, StaticLightingChanged;
	static FTextureInfo		LightMap, FogMap;
	static FMipmap			LightMip, FogMip;
	static FLightInfo*		LastLight, **LastVtric;
	static FLightInfo*const FinalLight;
	static FLightInfo		FirstLight[MAX_LIGHTS], *FirstVtric[MAX_LIGHTS];
	static ALevelInfo*		LevelInfo;
	static AZoneInfo*		Zone;
	static FPlane			AmbientVector;
	static FLOAT			Diffuse;
	static INT				iSurf;
	static FLOAT			SurfTime;
	static INT				TemporaryTablesBuilt;
	static FLOAT			LightDist[4096];
	static FILTER_TAB		FilterTab[128];
	static BYTE				ByteFog[0x4000];
	static AActor*			Actor;
	static UBOOL			TracingActor;	// A device traces the shadows on the mesh being drawn (TraceActor).
	static UBOOL			Unclamped;		// The device draws light past the original's ceiling (PLAN.md M82).
	static const FLocalEffectEntry Effects[LE_MAX];

	// Cache items in use.
	enum {MAX_UNLOCKED_ITEMS=256};
	static FMemCache::FCacheItem* ItemsToUnlock[MAX_UNLOCKED_ITEMS];
	static FMemCache::FCacheItem** TopItemToUnlock;
};

FCoords*						FLightManager::MapCoords;
FCoords							FLightManager::MapUncoords;
FVector							FLightManager::VertexBase;
FVector							FLightManager::VertexDU;
FVector							FLightManager::VertexDV;
FSceneNode*						FLightManager::Frame;
ULevel*							FLightManager::Level;
FMemMark						FLightManager::Mark;
INT								FLightManager::ShadowMaskU;
INT								FLightManager::ShadowMaskSpace;
INT								FLightManager::ShadowSkip;
INT								FLightManager::StaticLights;
INT								FLightManager::DynamicLights;
INT								FLightManager::MovingLights;
INT								FLightManager::StaticLightingChanged;
FTextureInfo					FLightManager::LightMap;
FTextureInfo					FLightManager::FogMap;
FMipmap							FLightManager::LightMip;
FMipmap							FLightManager::FogMip;
FLightInfo*						FLightManager::LastLight;
FLightInfo**					FLightManager::LastVtric;
FLightInfo*const				FLightManager::FinalLight = &FirstLight[MAX_LIGHTS];
FLightInfo						FLightManager::FirstLight[MAX_LIGHTS];
FLightInfo*						FLightManager::FirstVtric[MAX_LIGHTS];
FLightManager::FILTER_TAB		FLightManager::FilterTab[128];
ALevelInfo*						FLightManager::LevelInfo;
AZoneInfo*						FLightManager::Zone;
FPlane							FLightManager::AmbientVector;
FLOAT							FLightManager::Diffuse;
INT								FLightManager::iSurf;
FLOAT							FLightManager::SurfTime;
BYTE							FLightManager::ByteFog[0x4000];
AActor*							FLightManager::Actor;
UBOOL							FLightManager::TracingActor;
UBOOL							FLightManager::Unclamped;
INT								FLightManager::TemporaryTablesBuilt;
FLOAT							FLightManager::LightDist[4096];
FMemCache::FCacheItem*			FLightManager::ItemsToUnlock[MAX_UNLOCKED_ITEMS];
FMemCache::FCacheItem**			FLightManager::TopItemToUnlock;

const FLocalEffectEntry FLightManager::Effects[LE_MAX] =
{
// LE_ tag			Function				Spatial	Merge
/* None         */	{spatial_None,			0,		0},
/* TorchWaver   */	{spatial_None,			0,		1},
/* FireWaver    */	{spatial_None,			0,		1},
/* WateryShimmer*/	{spatial_None,			0,		1},
/* Searchlight  */	{spatial_SearchLight,	1,		0},
/* SlowWave     */	{spatial_SlowWave,		1,		0},
/* FastWave     */	{spatial_FastWave,		1,		0},
/* CloudCast    */	{spatial_CloudCast,		1,		0},
/* StaticSpot   */	{spatial_Spotlight,		0,		0},
/* Shock        */	{spatial_Shock,			1,		0},
/* Disco        */	{spatial_Disco,			1,		0},
/* Warp         */	{spatial_None,			0,		0},
/* Spotlight    */	{spatial_Spotlight,		0,		0},
/* NonIncidence */	{spatial_NonIncidence,	0,		0},
/* Shell        */	{spatial_Shell,			0,		0},
/* OmniBumpMap  */	{spatial_None,			0,		0},
/* Interference */	{spatial_Interference,	1,		0},
/* Cylinder     */	{spatial_Cylinder,		0,		0},
/* Rotor        */	{spatial_Rotor,			1,		0},
/* Unused       */	{spatial_None,			0,		0},
/* DistanceFog  */	{spatial_DistanceFog,	1,		1},
};

/*-----------------------------------------------------------------------------
	Init & Exit.
-----------------------------------------------------------------------------*/

// Fills the tables of a power of a number's mantissa and of its exponent.
static void SetupTable( FLOAT* ManTbl, FLOAT* ExpTbl, FLOAT Power )
{
	union {FLOAT F; DWORD D;} Temp;

	Temp.F = 1.f;
	DWORD i;
	for( i=0; i<(1<<APPROX_EXP_BITS); i++ )
	{
		Temp.D = (Temp.D & 0x007fffff ) + (i << (32-APPROX_EXP_BITS));
		ExpTbl[ i ] = appPow( Abs(Temp.F), Power );
		if( appIsNan(ExpTbl[ i ]) )
			ExpTbl[ i ]=0.f;
	}

	Temp.F = 1.f;
	for( i=0; i<(1<<APPROX_MAN_BITS); i++ )
	{
		Temp.D = (Temp.D & 0xff800000 ) + (i << (32-APPROX_EXP_BITS-APPROX_MAN_BITS));
		ManTbl[ i ] = appPow( Abs(Temp.F), Power );
		if( appIsNan(ManTbl[ i ]) )
			ManTbl[ i ]=0.f;
	}
}

// Builds the tables.
void FLightManager::Init()
{
	guard(FLightManager::Init);
	appMemset( &LightMap, 0, sizeof(LightMap) );
	appMemset( &FogMap,   0, sizeof(FogMap  ) );

	// What is left of one fog under another.
	INT i;
	for( i=0; i<128; i++ )
		for( INT j=0; j<128; j++ )
			ByteFog[i*128+j] = (127-i)*j/127;

	// How shadow bits spread.
	INT FilterWeight[8][8] = 
	{
		{ 0,24,40,24,0,0,0,0},
		{ 0,40,64,40,0,0,0,0},
		{ 0,24,40,24,0,0,0,0},
		{ 0, 0, 0, 0,0,0,0,0},
		{ 0, 0, 0, 0,0,0,0,0},
		{ 0, 0, 0, 0,0,0,0,0},
		{ 0, 0, 0, 0,0,0,0,0},
		{ 0, 0, 0, 0,0,0,0,0}
	};

	// Square roots and reciprocals.
	for( DWORD D=0; D<(1<<APPROX_MAN_BITS); D++ )
	{
		union {FLOAT F; DWORD D;} Temp;
		Temp.F = 1.f;
		Temp.D = (Temp.D & 0xff800000 ) + (D << (23 - APPROX_MAN_BITS));
		Temp.F = appSqrt(Temp.F);
		Temp.D = (Temp.D - ( 64 << 23 ) );
		SqrtManTbl[ D ] = (FLOAT)(Temp.F * appSqrt(2.0));
		SqrtManTbl[ D + (1 << APPROX_MAN_BITS) ] =  (FLOAT) (Temp.F * 2.0);
	}
	SetupTable(DivSqrtManTbl,DivSqrtExpTbl,-0.5f);
	SetupTable(DivManTbl,    DivExpTbl,    -1.f);

	// Illumination by squared distance, over distance.
	for( i=0; i<ARRAY_COUNT(LightDist); i++ )
	{
		FLOAT S = appSqrt((FLOAT)(i+1) * (1.0/ARRAY_COUNT(LightDist)));
		FLOAT Temp = (2*S*S*S-3*S*S+1);
		LightDist[i] = Temp/S;
	}

	// Shadow filter.
	INT FilterSum=0;
	for( i=0; i<8; i++ )
		for( int j=0; j<8; j++ )
			FilterSum += FilterWeight[i][j];
	for( i=0; i<128; i++ )
	{
		for( int j=0; j<4; j++ )
		{
			FilterTab[i][j] = 0;
			for( INT Pack=0; Pack<4; Pack++ )
			{
				INT Acc = 0;
				for( INT Bit=0; Bit<8; Bit++ )
					if( i & (1<<(Pack + Bit)) )
						Acc += FilterWeight[j][Bit];
				DWORD Result = (Acc * 255) / FilterSum;
				check(Result>=0 && Result<=255);
				FilterTab[i][j] += (Result << (Pack*8));
			}
		}
	}

	// Cache items.
	TopItemToUnlock = &ItemsToUnlock[0];

	// Success.
	debugf( NAME_Init, TEXT("Lighting subsystem initialized") );
	unguard;
}

// Shuts down.
void FLightManager::Exit()
{
	guard(FLightManager::Exit);
	debugf( NAME_Exit, TEXT("Lighting subsystem shut down") );
	unguard;
}

/*-----------------------------------------------------------------------------
	Shadow maps.
-----------------------------------------------------------------------------*/

// Turns a surface's shadow bits for one light into a smooth shadow map.
void FLightManager::ShadowMapGen( FTextureInfo& Tex, BYTE* SrcBits, BYTE* Dest1 )
{
	guardSlow(FLightManager::ShadowMapGen);

	// No shadows.
	if( !SrcBits )
	{
		appMemset( Dest1, 127, ShadowMaskSpace*8 );
		return;
	}

	// Spread each bit over three lines.
	INT Size4 = (ShadowMaskU*8)/4;
	appMemzero( Dest1, ShadowMaskSpace*8 );
	DWORD* Dests[3] = { (DWORD*)Dest1, (DWORD*)Dest1, (DWORD*)Dest1 + Size4 };
	for( INT V=0; V<Tex.VClamp; V++ )
	{
		BYTE* Src = SrcBits;
		DWORD D = (DWORD)*Src++ << (8+2);
		if( D & 0x400 ) D |= 0x300;
		for( INT U=0; U<ShadowMaskU; U++ )
		{
			D = D >> 8;
			D += (U<ShadowMaskU-1) ? (((DWORD)*Src++) << (8+2)) : (D&0x200) ? 0xC00 : 0;

			FILTER_TAB& Tab1 = FilterTab[D & 0x7f];
			*Dests[0]++     += Tab1[0];
			*Dests[1]++     += Tab1[1];
			*Dests[2]++     += Tab1[2];

			FILTER_TAB& Tab2 = FilterTab[(D>>4) & 0x7f];
			*Dests[0]++     += Tab2[0];
			*Dests[1]++     += Tab2[1];
			*Dests[2]++     += Tab2[2];
		}
		SrcBits += ShadowMaskU;
		if( V == 0            ) Dests[0] -= Size4;
		if( V == Tex.VClamp-2 ) Dests[2] -= Size4;
	}
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Points.
-----------------------------------------------------------------------------*/

// Finds the light that is brightest at a place. Last, the light it found the
// time before, stays unless the other is noticeably brighter.
FLOAT FLightManager::FindBrightest( FVector Location, AActor*& Last )
{
	guard(FLightManager::FindBrightest);
	FLOAT   Brightest      = 0.01;
	FLOAT   LastBrightness = 0.01;
	AActor* Best           = NULL;
	for( FLightInfo* Info=FirstLight; Info<LastLight; Info++ )
	{
		if( Info->Opt!=ALO_NotLight && Info->Actor->bActorShadows )
		{
			FLOAT Dist       = SqrtApprox( FDistSquared(Location,Info->Actor->Location) );
			FLOAT Brightness = (1.0 - Dist*Info->RRadius) * Info->Brightness / (Zone->AmbientBrightness/255.f + 1.f);
			if( Brightness>Brightest || Info->Actor==Last )
			{
				if( Brightness > Brightest )
				{
					Brightest = Brightness;
					Best      = Info->Actor;
				}
				if( Info->Actor == Last )
					LastBrightness = Brightness;
			}
		}
	}
	if( Last && Best!=Last && Brightest-LastBrightness<0.02 )
		return LastBrightness;
	Last = Best;
	return Brightest;
	unguard;
}

// The light on a mesh's point.
FPlane FLightManager::Light( FTransSample& Point, DWORD PolyFlags )
{
	guard(FLightManager::Light);
	STAT(clock(GStat.MeshLightTime));
	FPlane Color(0,0,0,0);

	if( !(PolyFlags & PF_Unlit) )
	{
		STAT(GStat.MeshVertLightCount += LastLight-FirstLight);
		FLOAT PointSquared = Point.Point.SizeSquared();
		FLightInfo* DistanceFog = NULL;
		// (The distance fog below reads the radius of Light, which the
		// loop leaves at LastLight, one past the lights in use: the
		// original's slip for DistanceFog, kept as it was.)
		FLightInfo* Light;
		for( Light=FirstLight; Light<LastLight; Light++ )
		{
			if( Light->Effect.SpatialFxFunc == spatial_DistanceFog )
			{
				DistanceFog = Light;
				continue;
			}
			if( Light->Opt != ALO_NotLight )
			{
				// Diffuse.
				FVector LightVector  = Light->Location - Point.Point;
				FLOAT   LightSquared = LightVector.SizeSquared();
				FLOAT   LightSize    = SqrtApprox( LightSquared );
				FLOAT   G            = Square( (LightVector | Point.Normal)/LightSize + 1.0 ) - 1.5;
				if( G < 0.0 )
					G = 0.0;

				// Specular.
				FLOAT S = ((Light->Location.MirrorByPlane(Point.Normal) | Point.Point) - PointSquared) * Actor->Specular;
				if( S > 0.0 )
					G += S*S*6.0/(LightSquared*PointSquared);

				// Distance.
				G *= 1.0 - LightSize*Light->RRadius;
				if( G > 0.0 )
					Color += Light->FloatColor * G;
			}
		}
		if( DistanceFog )
		{
			FLOAT Dist = Point.Point.Z;
			if( Dist > Light->Radius )
				Color = FPlane(0,0,0,0);
			else
			{
				FLOAT Scale = (Light->Radius - Dist) / Light->Radius;
				Color.X *= Scale;
				Color.Y *= Scale;
				Color.Z *= Scale;
				Color.W *= Scale;
			}
		}
	}
	else Color = FPlane(0.5,0.5,0.5,0);

	// Ambient, up to full, or with light past the original's ceiling
	// (PLAN.md M82) twice that.
	FLOAT Scale = Diffuse * 1.4;
	FLOAT Top	= Unclamped ? 2.f : 1.f;
	Color.X = Min( Color.X * Scale + AmbientVector.X, Top );
	Color.Y = Min( Color.Y * Scale + AmbientVector.Y, Top );
	Color.Z = Min( Color.Z * Scale + AmbientVector.Z, Top );

	// Highlight it in the editor.
	if( (PolyFlags & PF_Selected) && GIsEditor )
		Color = Color*0.5f + FVector(0.5f,0.5f,0.5f);

	STAT(unclock(GStat.MeshLightTime));
	return Color;
	unguard;
}

// The fog between the viewer and a mesh's point.
FPlane FLightManager::Fog( FTransSample& Point, DWORD PolyFlags )
{
	guard(FLightManager::Fog);
	if( PolyFlags & PF_RenderFog )
	{
		STAT(clock(GStat.MeshLightTime));
		FPlane Fog(0,0,0,0);
		for( FLightInfo** Ptr=FirstVtric; Ptr<LastVtric; Ptr++ )
		{
			FLightInfo* LightInfo = *Ptr;
			FLOAT VolumeValue = 2.f * Volumetric( LightInfo, Point.Point );
			if( *(DWORD*)&VolumeValue )
			{
				FLOAT A = MinPositiveFloat( LightInfo->VolumetricColor.W * VolumeValue, 1.f );
				Fog.X   = MinPositiveFloat( LightInfo->VolumetricColor.X * VolumeValue + Fog.X*(1-A), 1.f );
				Fog.Y   = MinPositiveFloat( LightInfo->VolumetricColor.Y * VolumeValue + Fog.Y*(1-A), 1.f );
				Fog.Z   = MinPositiveFloat( LightInfo->VolumetricColor.Z * VolumeValue + Fog.Z*(1-A), 1.f );
				Fog.W   = MinPositiveFloat( A + Fog.W, 1.f );
			}
		}
		STAT(unclock(GStat.MeshLightTime));
		return Fog;
	}
	else return FPlane(0,0,0,0);
	unguard;
}

/*-----------------------------------------------------------------------------
	Merging.
-----------------------------------------------------------------------------*/

#ifdef _MSC_VER
#pragma warning( disable : 4799 )
#endif

// The four bytes of two colors added as signed bytes, each sum held to
// -128..127 (MMX's paddsb).
static inline DWORD AddSaturatedSigned( DWORD A, DWORD B )
{
	DWORD Result = 0;
	for( INT Shift=0; Shift<32; Shift+=8 )
	{
		INT Sum = (INT)(SBYTE)(A >> Shift) + (INT)(SBYTE)(B >> Shift);
		Result |= (DWORD)(BYTE)Clamp( Sum, -128, 127 ) << Shift;
	}
	return Result;
}

// The same, each sum held to 0..255, for light past the original's ceiling
// (PLAN.md M82): the light map's channels go on to twice what they stopped
// at.
static inline DWORD AddSaturatedUnsigned( DWORD A, DWORD B )
{
	DWORD Result = 0;
	for( INT Shift=0; Shift<32; Shift+=8 )
	{
		INT Sum = (INT)((A >> Shift) & 255) + (INT)((B >> Shift) & 255);
		Result |= (DWORD)Min( Sum, 255 ) << Shift;
	}
	return Result;
}

// A color scaled by a fog color, channel by channel, as the original's MMX
// did it: each byte widened to 16 bits by repeating it (x*257), the two
// multiplied as signed words keeping the high word, shifted down by 6 and
// held to 0..255.
static inline DWORD ScaleByFog( DWORD Color, DWORD Fog )
{
	DWORD Result = 0;
	for( INT Shift=0; Shift<32; Shift+=8 )
	{
		SWORD A    = (SWORD)(((Color >> Shift) & 255) * 257);
		SWORD B    = (SWORD)(((Fog   >> Shift) & 255) * 257);
		_WORD High = (_WORD)(((INT)A * (INT)B) >> 16);
		Result |= (DWORD)Min( High >> 6, 255 ) << Shift;
	}
	return Result;
}

// The same for a light map whose channels go past 127 (PLAN.md M82), which
// the signed words would take as negative: the color's bytes are taken
// whole. Where they are 127 or less, it gives what ScaleByFog gives.
static inline DWORD ScaleByFogUnsigned( DWORD Color, DWORD Fog )
{
	DWORD Result = 0;
	for( INT Shift=0; Shift<32; Shift+=8 )
	{
		INT A	 = (INT)(((Color >> Shift) & 255) * 257);
		SWORD B	 = (SWORD)(((Fog >> Shift) & 255) * 257);
		INT High = (INT)(((SQWORD)A * (INT)B) >> 16);
		Result |= (DWORD)Clamp( (INT)(_WORD)High >> 6, 0, 255 ) << Shift;
	}
	return Result;
}

// Adds a light's illumination to a light map.
void FLightManager::Merge( FTextureInfo& Tex, BYTE Effect, INT Key, FLightInfo* Info, DWORD* Stream, DWORD* Dest )
{
	guardSlow(FLightManager::Merge);
	STAT(clock(GStat.FogTime));

	static INT Skip, Count;
	BYTE*   Src     = Info->IlluminationMap;
	FColor* Palette = Info->Palette;
	Skip            = Info->MinU;
	Count           = Info->MaxU - Info->MinU;
	if( Count<=0 )
		return;

	UBOOL FXDetect = ( (Effect==LE_TorchWaver) || (Effect==LE_FireWaver) || (Effect==LE_WateryShimmer) );

	Src    += Info->MinV * Tex.UClamp;
	Dest   += Info->MinV * Tex.USize;
	Stream += Info->MinV * Tex.USize;

	for( INT i=Info->MinV; i<Info->MaxV; i++ )
	{
		// Apply the effects that change over time.
		BYTE* NewSrc = Src;
		if( FXDetect )
		{
			BYTE Temp[1024];
			NewSrc = Temp;
			if( Effect==LE_TorchWaver )
			{
				for( INT i=Info->MinU; i<Info->MaxU; i++ )
					Temp[i] = appFloor((FLOAT)Src[i] * (0.95 + 0.05 * GRandoms->RandomBase(Key++)));
			}
			else if( Effect==LE_FireWaver )
			{
				for( INT i=Info->MinU; i<Info->MaxU; i++ )
					Temp[i] = appFloor((FLOAT)Src[i] * (0.80 + 0.20 * GRandoms->RandomBase(Key++)));
			}
			else if( Effect==LE_WateryShimmer )
			{
				for( INT i=Info->MinU; i<Info->MaxU; i++ )
					Temp[i] = appFloor((FLOAT)Src[i] * (0.60 + 0.40 * GRandoms->Random(Key++)));
			}
		}

		// Add the colors, channel by channel with signed saturation. The
		// original added them in pairs from the end of the row (MMX), and
		// took the second color of each pair from the palette entry after
		// the right one; that is kept, as the look depends on it, but held
		// to the palette's last entry, where the original read past it.
		INT First = Count & 1;
		for( INT j=0; j<Count; j++ )
		{
			INT   Index = NewSrc[Skip+j];
			if( j>=First && ((j-First) & 1) )
				Index = Min( Index+1, 255 );
			Dest[Skip+j] = Unclamped
				?	AddSaturatedUnsigned( GET_COLOR_DWORD(Palette[Index]), Stream[Skip+j] )
				:	AddSaturatedSigned( GET_COLOR_DWORD(Palette[Index]), Stream[Skip+j] );
		}

		Src    += Tex.UClamp;
		Stream += Tex.USize;
		Dest   += Tex.USize;
	}

	STAT(unclock(GStat.FogTime));
	unguardSlow;
}

// Scales a light map by a distance fog's illumination.
void FLightManager::MergeDistanceFog( FTextureInfo& Tex, BYTE Effect, INT Key, FLightInfo* Info, DWORD* Stream, DWORD* Dest )
{
	guardSlow(FLightManager::MergeDistanceFog);
	STAT(clock(GStat.FogTime));

	static INT Count;
	BYTE*   Src     = Info->IlluminationMap;
	FColor* Palette = Info->Palette;
	Count           = Info->MaxU - Info->MinU;
	if( Count<=0 )
		return;

	Src    += Info->MinV * Tex.UClamp;
	Dest   += Info->MinV * Tex.USize;
	Stream += Info->MinV * Tex.USize;

	for( INT i=Info->MinV; i<Info->MaxV; i++ )
	{
		for( INT j=Info->MinU; j<Info->MaxU; j++ )
		{
			Dest[j] = Unclamped
				?	ScaleByFogUnsigned( Stream[j], GET_COLOR_DWORD(Palette[Src[j]]) )
				:	ScaleByFog( Stream[j], GET_COLOR_DWORD(Palette[Src[j]]) );
		}
		Src    += Tex.UClamp;
		Stream += Tex.USize;
		Dest   += Tex.USize;
	}
	STAT(unclock(GStat.FogTime));
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Spatial effects.
-----------------------------------------------------------------------------*/

// The fog a volumetric light makes between the viewer and a point: an
// integral along the part of the line of sight that is in the light's sphere.
inline FLOAT FLightManager::Volumetric( FLightInfo* Info, FVector &Vertex )
{
	// Which of the two tests to try first.
	static int FogRejectionMethod = 0;

	FLOAT c1, c2, d, F, h, c0, S, S2; 

	S  = ( Info->Location | Vertex );
	if (! Info->VolInside )
	{
		// The light is behind the viewer.
		if (IsNegativeFloat(S)) return 0.f;
	}

	FLOAT VertexSizeSquared = Vertex.SizeSquared();
	S2  = S*S; 

	// The line misses the sphere: without a division.
	if ( FogRejectionMethod )
		if ( (VertexSizeSquared * Info->VolRadiusSquared) < (VertexSizeSquared * Info->LocationSizeSquared - S2) )	
		{
			return 0.f;
		}

	// The squared distance of the line from the light.
	d  = Info->LocationSizeSquared - S2/VertexSizeSquared;   
	if( Info->VolRadiusSquared < d )
	{
		FogRejectionMethod = 1;
		return 0.f;
	}
	FogRejectionMethod = 0;

	// Clip the line to the sphere.
	FLOAT VertexSize = SqrtApprox(VertexSizeSquared);	
	c0 = S/VertexSize;
	h  = SqrtApprox( Info->VolRadiusSquared - d );

	int FullSphere = 0;
	c1 = c0 - VertexSize;   
	if (c0 > h)
	{ 
		c2 = h;
		if (c1 < -h)
		{
			c1 = -h;
			FullSphere = 1;
		}
	}
	else
	{
		c2 = c0;
		if (c1 < -h)
		{
			c1 = -h;
		}	
	}
	if (c1 >= c2) return 0.f;

	// Integrate.
	FLOAT D2 = d  * Info->RVolRadiusSquared;
	c2 = c2 * Info->RVolRadius;
	if (FullSphere)
	{
		FLOAT I = (3-3*D2);
		F =  2.f * Info->VolBrightness * ( c2*(I - c2*c2) );
	}
	else
	{
		c1 = c1  * Info->RVolRadius;  
		FLOAT I = (3-3*D2);
		F =  Info->VolBrightness *( (c2*(I - c2*c2 ) ) - ( c1*(I - c1*c1 ) ) );
	}

	if (F < 0.f) return 0.f;
	return MinPositiveFloat( F, 1.f );       	
}

// Illumination without an effect: the squared distance from the light goes
// from point to point in differences.
void FLightManager::spatial_None( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_None);
	STAT(GStat.MeshPtsGen += Tex.UClamp*Tex.VClamp);
	STAT(GStat.MeshesGen++);

	static FVector Vertex;
	static FLOAT   Scale, Diffuse;
	static INT     Dist, DistU, DistV, DistUU, DistVV, DistUV;
	static INT     Interp00, Interp10, Interp20, Interp01, Interp11, Interp02;
	static DWORD   Inner0, Inner1, Hecker;

	Info->IsDistanceFog = 0;

	Vertex   = VertexBase - Info->Actor->Location + VertexDU*Info->MinU + VertexDV*Info->MinV;
	Diffuse  = Info->Diffuse;
	Scale    = Info->RRadiusMult * 4096.0;
	Dist     = appRound((Vertex   | Vertex  ) * Scale);
	DistU    = appRound((Vertex   | VertexDU) * Scale);
	DistV    = appRound((Vertex   | VertexDV) * Scale);
	DistUU   = appRound((VertexDU | VertexDU) * Scale);
	DistVV   = appRound((VertexDV | VertexDV) * Scale);
	DistUV   = appRound((VertexDU | VertexDV) * Scale);

	Interp00 = Dist;
	Interp10 = 2 * DistV + DistVV;
	Interp20 = 2 * DistVV;
	Interp01 = 2 * DistU + DistUU;
	Interp11 = 2 * DistUV;
	Interp02 = 2 * DistUU;

	Src  += (ShadowMaskU*8)*Info->MinV + Info->MinU;
	Dest += Tex.UClamp*Info->MinV + Info->MinU;
	INT USkip = Tex.UClamp - (Info->MaxU-Info->MinU);

	for( INT VCounter=Info->MinV; VCounter<Info->MaxV; VCounter++ )
	{
		Inner0 = Interp00;
		Inner1 = Interp01;
		for( INT U=Info->MinU; U<Info->MaxU; U++ )
		{
			if( *Src!=0 && Inner0<4096*4096 )
			{
				*(FLOAT*)&Hecker = (FLOAT)*Src * LightDist[Inner0>>12] * Diffuse + (2<<22);
				*Dest = Hecker;
			}
			else *Dest = 0;
			Src++;
			Dest++;
			Inner0 += Inner1;
			Inner1 += Interp02;
		}
		Interp00 += Interp10;
		Interp10 += Interp20;
		Interp01 += Interp11;
		Src      += USkip + ShadowSkip;
		Dest     += USkip;
	}
	unguardSlow;
}

// The same with a smaller radius, for a fog that scales what is there.
void FLightManager::spatial_DistanceFog( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_DistanceFog);
	STAT(GStat.MeshPtsGen += Tex.UClamp*Tex.VClamp);
	STAT(GStat.MeshesGen++);

	static FVector Vertex;
	static FLOAT   Scale, Diffuse;
	static INT     Dist, DistU, DistV, DistUU, DistVV, DistUV;
	static INT     Interp00, Interp10, Interp20, Interp01, Interp11, Interp02;
	static DWORD   Inner0, Inner1, Hecker;

	Info->IsDistanceFog = 1;

	Vertex   = VertexBase - Info->Actor->Location + VertexDU*Info->MinU + VertexDV*Info->MinV;
	Diffuse  = Info->Diffuse;
	Scale    = Info->RRadiusMult * (4096.0*(1.0/0.6)*(1.0/0.6));
	Dist     = appRound((Vertex   | Vertex  ) * Scale);
	DistU    = appRound((Vertex   | VertexDU) * Scale);
	DistV    = appRound((Vertex   | VertexDV) * Scale);
	DistUU   = appRound((VertexDU | VertexDU) * Scale);
	DistVV   = appRound((VertexDV | VertexDV) * Scale);
	DistUV   = appRound((VertexDU | VertexDV) * Scale);

	Interp00 = Dist;
	Interp10 = 2 * DistV + DistVV;
	Interp20 = 2 * DistVV;
	Interp01 = 2 * DistU + DistUU;
	Interp11 = 2 * DistUV;
	Interp02 = 2 * DistUU;

	Src  += (ShadowMaskU*8)*Info->MinV + Info->MinU;
	Dest += Tex.UClamp*Info->MinV + Info->MinU;
	INT USkip = Tex.UClamp - (Info->MaxU-Info->MinU);

	for( INT VCounter=Info->MinV; VCounter<Info->MaxV; VCounter++ )
	{
		Inner0 = Interp00;
		Inner1 = Interp01;
		for( INT U=Info->MinU; U<Info->MaxU; U++ )
		{
			if( *Src!=0 && Inner0<4096*4096 )
			{
				*(FLOAT*)&Hecker = (FLOAT)*Src * LightDist[Inner0>>12] * Diffuse + (2<<22);
				*Dest = Hecker;
			}
			else *Dest = 0;
			Src++;
			Dest++;
			Inner0 += Inner1;
			Inner1 += Interp02;
		}
		Interp00 += Interp10;
		Interp10 += Interp20;
		Interp01 += Interp11;
		Src      += USkip + ShadowSkip;
		Dest     += USkip;
	}
	unguardSlow;
}

// The loops of the other effects: Vertex is each map point's place relative
// to the light. LIT is whether the light reaches it, and leaves DistSq, its
// index in LightDist.
#define SPATIAL_BEGIN \
	STAT(GStat.MeshPtsGen += Tex.UClamp*Tex.VClamp); \
	STAT(GStat.MeshesGen++); \
	FVector VertexV = VertexBase + VertexDV*Info->MinV + VertexDU*Info->MinU; \
	Src  += (ShadowMaskU*8)*Info->MinV + Info->MinU; \
	Dest += Tex.UClamp*Info->MinV + Info->MinU; \
	INT USkip = Tex.UClamp - (Info->MaxU-Info->MinU); \
	for( INT VCounter=Info->MinV; VCounter<Info->MaxV; VCounter++,Src+=USkip+ShadowSkip,Dest+=USkip,VertexV+=VertexDV ) \
	{ \
		FVector Vertex     = VertexV - Info->Actor->Location; \
		FLOAT   RadiusMult = Info->RRadiusMult; \
		FLOAT   Diffuse    = Info->Diffuse; \
		for( INT UCounter=Info->MinU; UCounter<Info->MaxU; UCounter++,Src++,Dest++,Vertex+=VertexDU ) \
		{
#define SPATIAL_END \
		} \
	}
#define LIT_BEGIN \
			if( *Src ) \
			{ \
				DWORD DistSq = appRound( Vertex.SizeSquared()*RadiusMult ); \
				if( DistSq < 4096 ) \
				{
#define LIT_END \
				} \
				else *Dest = 0; \
			} \
			else *Dest = 0;

// A searchlight that yaws.
void FLightManager::spatial_SearchLight( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_SearchLight);
	Info->IsDistanceFog = 0;
	DOUBLE Time = Info->Actor->LightPeriod ? 35.0*LevelInfo->TimeSeconds/Info->Actor->LightPeriod : 0.0;
	FLOAT Offset = Info->Actor->LightPhase*(PI/32.0);
	Offset += Time + 2.0*PI;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT Angle = appFmod( 4.0*appAtan2(Vertex.X,Vertex.Y) + Offset, 8.0*PI );
			if( Angle>=PI && Angle<=PI*3.0 )
			{
				FLOAT Scale = 0.5 + 0.5*GMath.CosFloat(Angle);
				FLOAT D     = 0.00006 * (Square(Vertex.X) + Square(Vertex.Y));
				if( D < 1.0 )
					Scale *= D;
				*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
			}
			else *Dest = 0;
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// A rotor that yaws.
void FLightManager::spatial_Rotor( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Rotor);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT Yaw   = 6.0*appAtan2(Vertex.X,Vertex.Y);
			FLOAT Scale = 0.5 + 0.5*GMath.CosFloat(Yaw + 3.5*LevelInfo->TimeSeconds);
			FLOAT D     = 0.0001 * (Square(Vertex.X) + Square(Vertex.Y));
			if( D < 1.0 )
				Scale = 1.0 - D + Scale*D;
			*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// Slow waves from the center.
void FLightManager::spatial_SlowWave( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_SlowWave);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			INT   Dist  = (INT)SqrtApprox(Vertex.SizeSquared());
			FLOAT Scale = 0.7 + 0.3*GMath.SinTab( (INT)(1024.0*(Dist - 35.0*LevelInfo->TimeSeconds)) );
			*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// Fast waves from the center.
void FLightManager::spatial_FastWave( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_FastWave);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			INT   Dist  = (INT)SqrtApprox(Vertex.SizeSquared());
			FLOAT Scale = 0.7 + 0.3*GMath.SinTab( (INT)(2048.0*((Dist>>2) - 35.0*LevelInfo->TimeSeconds)) );
			*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// Was meant for the shadows of clouds.
void FLightManager::spatial_CloudCast( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_CloudCast);
	Info->IsDistanceFog = 0;
	spatial_None( Tex, Info, Src, Dest );
	unguardSlow;
}

// Shock waves.
void FLightManager::spatial_Shock( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Shock);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			INT   Dist       = (INT)(8.0*SqrtApprox(Vertex.SizeSquared()));
			FLOAT Time       = 4000.0*LevelInfo->TimeSeconds;
			FLOAT Brightness = 0.9 + 0.1*GMath.SinTab( (INT)(16.0*((Dist<<1) - Time)) );
			Brightness      *= 0.9 + 0.1*GMath.CosTab( (INT)(16.0*(Dist + Time)) );
			Brightness      *= 0.9 + 0.1*GMath.SinTab( (INT)(16.0*((Dist>>1) - Time)) );
			*Dest = appFloor( *Src * LightDist[DistSq] * Brightness * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// A disco ball.
void FLightManager::spatial_Disco( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Disco);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT Yaw    = 11.0*appAtan2(Vertex.X,Vertex.Y);
			FLOAT Pitch  = 11.0*appAtan2(SqrtApprox(Square(Vertex.X)+Square(Vertex.Y)),Vertex.Z);
			FLOAT Scale1 = 0.5 + 0.5*GMath.CosFloat(Yaw   + 5.0*LevelInfo->TimeSeconds);
			FLOAT Scale2 = 0.5 + 0.5*GMath.CosFloat(Pitch + 5.0*LevelInfo->TimeSeconds);
			FLOAT Scale  = Scale1 + Scale2 - Scale1*Scale2;
			FLOAT D      = 0.00005 * (Square(Vertex.X) + Square(Vertex.Y));
			if( D < 1.0 )
				Scale *= D;
			*Dest = appFloor( (1.0-Scale) * LightDist[DistSq] * *Src * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// A cylinder.
void FLightManager::spatial_Cylinder( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Cylinder);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		*Dest = Max( 0, appFloor( *Src * (1.0 - (Square(Vertex.X) + Square(Vertex.Y)) * Square(Info->RRadius)) ) );
	SPATIAL_END
	unguardSlow;
}

// Rings.
void FLightManager::spatial_Interference( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Interference);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT Pitch = 11.0*appAtan2(SqrtApprox(Vertex.X*Vertex.X+Vertex.Y*Vertex.Y),Vertex.Z);
			FLOAT Scale = 0.5 + 0.5*GMath.CosFloat(Pitch + 5.0*LevelInfo->TimeSeconds);
			*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// A spotlight.
void FLightManager::spatial_Spotlight( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Spotlight);
	Info->IsDistanceFog = 0;
	FVector View      = Info->Actor->GetViewRotation().Vector();
	FLOAT   Sine      = 1.0 - Info->Actor->LightCone/256.0;
	FLOAT   RSine     = 1.0/(1.0 - Sine);
	FLOAT   SineRSine = Sine*RSine;
	FLOAT   SineSq    = Sine*Sine;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT SizeSq = Vertex | Vertex;
			FLOAT VDotV  = Vertex | View;
			if( VDotV>0.0 && Square(VDotV)>SineSq*SizeSq )
			{
				FLOAT Scale = Square( VDotV*RSine*DivSqrtApprox(SizeSq) - SineRSine );
				*Dest = appFloor( *Src * LightDist[DistSq] * Scale * Diffuse );
			}
			else *Dest = 0;
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// Dark.
void FLightManager::spatial_Test( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Test);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			*Dest = 0;
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// Any angle counts alike.
void FLightManager::spatial_NonIncidence( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_NonIncidence);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			*Dest = appFloor( *Src * (1.02 - SqrtApprox(Vertex.SizeSquared())*Info->RRadius) );
		LIT_END
	SPATIAL_END
	unguardSlow;
}

// A shell.
void FLightManager::spatial_Shell( FTextureInfo& Tex, FLightInfo* Info, BYTE* Src, BYTE* Dest )
{
	guardSlow(FLightManager::spatial_Shell);
	Info->IsDistanceFog = 0;
	SPATIAL_BEGIN
		LIT_BEGIN
			FLOAT Dist = SqrtApprox(Vertex.SizeSquared())*Info->RRadius;
			if( Dist<1.0 && Dist>0.8 )
				*Dest = appFloor( *Src * (1.0 - 10.0*Abs(Dist-0.9)) );
			else *Dest = 0;
		LIT_END
	SPATIAL_END
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Global effects.
-----------------------------------------------------------------------------*/

// Off.
static void global_None( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_None);
	Brightness=0.f;
	unguardSlow;
}

// Steady.
static void global_Steady( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_Steady);
	unguardSlow;
}

// Pulsing.
static void global_Pulse( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_Pulse);
	Brightness *= 0.6 + 0.39 * GMath.SinTab
	(
		(INT)((Owner->Level->TimeSeconds * 35.0 * 65536.0) / Max((INT)Owner->LightPeriod,1) + (Owner->LightPhase << 8))
	);
	unguardSlow;
}

// Blinking.
static void global_Blink( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_Blink);
	if( (INT)((Owner->Level->TimeSeconds * 35.0 * 65536.0)/(Owner->LightPeriod+1) + (Owner->LightPhase << 8)) & 1 )
		Brightness = 0.f;
	unguardSlow;
}

// Flickering.
static void global_Flicker( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_Flicker);
	FLOAT Random = GRandoms->RandomBase((INT)(UPTRINT)Owner);
	if( Random < 0.5 )	Brightness = 0.f;
	else				Brightness *= Random;
	unguardSlow;
}

// On and off every tick.
static void global_Strobe( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_Strobe);
	static float LastUpdateTime=0; static int Toggle=0;
	if( LastUpdateTime != Owner->Level->TimeSeconds )
	{
		LastUpdateTime = Owner->Level->TimeSeconds;
		Toggle ^= 1;
	}
	if( Toggle ) Brightness = 0.f;
	unguardSlow;
}

// The backdrop's light.
static void global_BackdropLight( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_BackdropLight);
	unguardSlow;
}

// Pulsing a little.
static void global_SubtlePulse( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_SubtlePulse);
	Brightness *= 0.9 + 0.09 * GMath.SinTab
	(
		(INT)((Owner->Level->TimeSeconds * 35.0 * 65536.0) / Max((INT)Owner->LightPeriod,1) + (Owner->LightPhase << 8))
	);
	unguardSlow;
}

// Through the skin's palette once, as the light ages.
static void global_TexturePaletteOnce( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_TexturePaletteOnce);
	if( Owner->Skin && Owner->Skin->Palette )
	{
		FColor C = Owner->Skin->Palette->Colors(appFloor(255.0 * Owner->LifeFraction()));
		Color = FVector( C.R, C.G, C.B ).SafeNormal();
		Brightness *= C.FBrightness() * 2.8;
	}
	unguardSlow;
}

// Through the skin's palette over and over.
static void global_TexturePaletteLoop( AActor* Owner, FLOAT& Brightness, FVector& Color )
{
	guardSlow(global_TexturePaletteLoop);
	if( Owner->Skin && Owner->Skin->Palette )
	{
		FLOAT Time        = Owner->Level->TimeSeconds * 35 / Max((int)Owner->LightPeriod,1) + Owner->LightPhase;
		FColor C          = Owner->Skin->Palette->Colors(((INT)(Time*256) & 255) % 255);
		Color             = FVector( C.R, C.G, C.B ).UnsafeNormal();
		Brightness       *= C.FBrightness() * 2.8;
	}
	unguardSlow;
}

// Changes a light's brightness and color.
typedef void (*LIGHT_TYPE_FUNC)( AActor* Owner, FLOAT& Brightness, FVector& Color );
static const LIGHT_TYPE_FUNC GLightTypeFuncs[LT_MAX] =
{
	global_None,
	global_Steady,
	global_Pulse,
	global_Blink,
	global_Flicker,
	global_Strobe,
	global_BackdropLight,
	global_SubtlePulse,
	global_TexturePaletteOnce,
	global_TexturePaletteLoop
};

// A light's color and brightness at the moment.
void URender::GlobalLighting( UBOOL Realtime, AActor* Owner, FLOAT& Brightness, FPlane& Color )
{
	guard(URender::GlobalLighting);

	// Effects need a running game.
	ELightType Type = (ELightType)Owner->LightType;
	if( !Realtime )
		Type = LT_Steady;

	Color = FGetHSV( Owner->LightHue, Owner->LightSaturation, 255 );
	if( Type<LT_MAX )
		GLightTypeFuncs[Type]( Owner, Brightness, Color );
	Brightness = Clamp( Brightness, 0.f, 1.f );

	unguard;
}

/*-----------------------------------------------------------------------------
	FLightInfo.
-----------------------------------------------------------------------------*/

// Works out everything but the actor, for a surface's map (or an actor, if
// there is no map).
void FLightInfo::ComputeFromActor( FTextureInfo* Map, FSceneNode* Frame )
{
	guard(FLightInfo::ComputeFromActor);

	// General.
	Radius			= Actor->WorldLightRadius();
	RRadius			= 1.0/Max(1.f,Radius);
	RRadiusMult		= RRadius*RRadius*4093.0;
	Location		= Actor->Location.TransformPointBy( Frame->Coords );
	Brightness      = Actor->bIsGhost ? 0.0 : Actor->LightBrightness/255.f;
	Effect          = FLightManager::Effects[(Actor->LightEffect<LE_MAX) ? Actor->LightEffect : 0];
	GRender->GlobalLighting( (Frame->Viewport->Actor->ShowFlags&SHOW_PlayerCtrl)!=0, Actor, Brightness, FloatColor );
	FloatColor     *= Brightness * Actor->Level->Brightness;

	// Surface.
	if( Map )
	{
		// The map's axes.
		if( !FLightManager::TemporaryTablesBuilt )
		{
			FLightManager::TemporaryTablesBuilt = 1;
			FLightManager::MapUncoords = FLightManager::MapCoords->Inverse().Transpose();
			FLightManager::VertexBase  = FLightManager::MapCoords->Origin + FLightManager::MapUncoords.XAxis*Map->Pan.X + FLightManager::MapUncoords.YAxis*Map->Pan.Y;
			FLightManager::VertexDU    = FLightManager::MapUncoords.XAxis * Map->UScale;
			FLightManager::VertexDV    = FLightManager::MapUncoords.YAxis * Map->VScale;
		}
		Diffuse = Abs( ((Actor->Location - FLightManager::MapCoords->Origin) | FLightManager::MapCoords->ZAxis) * RRadius );

		// The colors of illumination.
		STAT(clock(GStat.ExtraTime));
		QWORD CacheID = MakeCacheID( CID_LightPalette, Actor );
		FVector* Color = (FVector*)GCache.Get(CacheID,*FLightManager::TopItemToUnlock++);
		if( !Color || *Color!=FloatColor || Actor->bLightChanged )
		{
			if( !Color )
				Color = (FVector*)GCache.Create(CacheID,FLightManager::TopItemToUnlock[-1],sizeof(FVector)+256*sizeof(FColor));
			*Color = FloatColor;
			Palette = (FColor*)(Color+1);
			INT FixR = 0; INT FixDR=appFloor(FloatColor.X*65536.0);
			INT FixG = 0; INT FixDG=appFloor(FloatColor.Y*65536.0);
			INT FixB = 0; INT FixDB=appFloor(FloatColor.Z*65536.0);
			// Each entry stops at 127, or with light past the original's
			// ceiling (PLAN.md M82) at 255, twice as bright; a distance
			// fog's, which scales the light map, stays as it was.
			INT Top = FLightManager::Unclamped && Actor->LightEffect!=LE_DistanceFog ? 255 : 127;
			for( INT i=0; i<256; i++ )
			{
				Palette[i].B = Min(Unfix(FixR),Top); FixR+=FixDR;
				Palette[i].G = Min(Unfix(FixG),Top); FixG+=FixDG;
				Palette[i].R = Min(Unfix(FixB),Top); FixB+=FixDB;
				Palette[i].A = 255;
			}
		}
		Palette = (FColor*)(Color+1);
		STAT(unclock(GStat.ExtraTime));

		// Where the light reaches.
		FLOAT   PlaneDot    = (Actor->Location - FLightManager::MapCoords->Origin) | FLightManager::MapCoords->ZAxis;
		FLOAT   Radius      = Actor->WorldLightRadius();
		FLOAT   PlaneRadius = SqrtApprox( Max( Radius*Radius*1.05 - PlaneDot*PlaneDot, 0.0 ) );
		FVector Center      = Actor->Location - FLightManager::MapCoords->ZAxis*PlaneDot;
		FLOAT   CenterU     = ((Center - FLightManager::MapCoords->Origin) | FLightManager::MapCoords->XAxis) - FLightManager::LightMap.Pan.X;
		FLOAT   CenterV     = ((Center - FLightManager::MapCoords->Origin) | FLightManager::MapCoords->YAxis) - FLightManager::LightMap.Pan.Y;
		FLOAT   RadiusU     = PlaneRadius * SqrtApprox(FLightManager::MapCoords->XAxis.SizeSquared());
		FLOAT   RadiusV     = PlaneRadius * SqrtApprox(FLightManager::MapCoords->YAxis.SizeSquared());

		// Clip to the map.
		MinU = Max( appRound( (CenterU - RadiusU)/FLightManager::LightMap.UScale), 0 );
		MinV = Max( appRound( (CenterV - RadiusV)/FLightManager::LightMap.VScale), 0 );
		MaxU = Min( appRound( (CenterU + RadiusU)/FLightManager::LightMap.UScale), FLightManager::LightMap.UClamp );
		MaxV = Min( appRound( (CenterV + RadiusV)/FLightManager::LightMap.VScale), FLightManager::LightMap.VClamp );
	}

	// Volumetric.
	if( IsVolumetric )
	{
		VolumetricColor   = FloatColor;
		VolumetricColor.W = (FLOAT)Actor->VolumeFog * (1.f/255.f);

		// The colors of fog.
		STAT(clock(GStat.ExtraTime));
		QWORD CacheID = MakeCacheID( CID_VolumetricScaler, Actor );
		FPlane* Color = (FPlane*)GCache.Get(CacheID,*FLightManager::TopItemToUnlock++);
		if( !Color || *Color!=VolumetricColor || Actor->bLightChanged )
		{
			if( !Color )
				Color = (FPlane*)GCache.Create(CacheID,FLightManager::TopItemToUnlock[-1],sizeof(FPlane)+256*sizeof(FColor));
			*Color = VolumetricColor;
			VolPalette = (FColor*)(Color+1);
			INT FixR = 0; INT FixDR=appFloor(VolumetricColor.X*65536.0);
			INT FixG = 0; INT FixDG=appFloor(VolumetricColor.Y*65536.0);
			INT FixB = 0; INT FixDB=appFloor(VolumetricColor.Z*65536.0);
			INT FixA = 0; INT FixDA=appFloor(VolumetricColor.W*65536.0);
			for( INT i=0; i<256; i++ )
			{
				VolPalette[i].B = Min(Unfix(FixR),127); FixR+=FixDR;
				VolPalette[i].G = Min(Unfix(FixG),127); FixG+=FixDG;
				VolPalette[i].R = Min(Unfix(FixB),127); FixB+=FixDB;
				VolPalette[i].A = Min(Unfix(FixA),127); FixA+=FixDA;
			}
		}
		VolPalette = (FColor*)(Color+1);
		STAT(unclock(GStat.ExtraTime));

		VolRadius			= Actor->WorldVolumetricRadius();
		VolRadiusSquared	= VolRadius * VolRadius;
		RVolRadius          = 1.f/VolRadius;
		RVolRadiusSquared   = RVolRadius * RVolRadius;
		LocationSizeSquared = Location.SizeSquared();
		VolBrightness		= Brightness * Actor->VolumeBrightness / 64.f;
		VolInside           = (LocationSizeSquared < VolRadiusSquared);
	}
	unguard;
}

/*-----------------------------------------------------------------------------
	Surfaces.
-----------------------------------------------------------------------------*/

// Sorts volumetric lights, the farthest first.
INT CDECL LightInfoDistCompare( const void* A, const void* B )
{
	return 2*((*(FLightInfo**)A)->Location.Z<(*(FLightInfo**)B)->Location.Z)-1;
}

// Builds a surface's light map and its fog map.
void FLightManager::SetupForSurf
(
	FSceneNode*		InFrame,
	FCoords&		InMapCoords,
	FBspDrawList*	Draw,
	FTextureInfo*&	OutLightMap,
	FTextureInfo*&	OutFogMap,
	UBOOL			Merged
)
{
	guard(FLightManager::SetupForSurf);
	STAT(clock(GStat.IllumTime));
	INT Key=0;

	// Light map.
	LightMap.bRealtimeChanged	= 0;
	LightMap.bRealtime			= 1;
	LightMap.NumMips			= 1;
	LightMap.Mips[0]			= &LightMip;
	LightMap.Format				= TEXF_RGBA7;
	LightMap.Palette			= NULL;
	LightMap.Mips[0]->DataPtr	= NULL;

	// Fog map.
	FogMap.bRealtimeChanged	    = 0;
	FogMap.bRealtime			= 1;
	FogMap.NumMips				= 1;
	FogMap.Mips[0]				= &FogMip;
	FogMap.Format				= TEXF_RGBA7;
	FogMap.Palette				= NULL;
	FogMap.Mips[0]->DataPtr		= NULL;

	// The surface.
	Mark						= FMemMark(GMem);
	Frame						= InFrame;
	Level						= Frame->Level;
	INT iLightMap				= Level->Model->Surfs(Draw->iSurf).iLightMap;
	LevelInfo					= Level->GetLevelInfo();
	Unclamped					= Frame->Viewport->RenDev->UnclampedLighting();
	Zone						= NULL;
	TemporaryTablesBuilt		= 0;	
	FBspSurf& Surf				= Level->Model->Surfs(Draw->iSurf);
	AMover* Mover				= (Frame->Level->BrushTracker && Frame->Level->BrushTracker->SurfIsDynamic(Draw->iSurf)) ?  (AMover*)Surf.Actor : NULL;
	UModel* Model				= Mover ? Mover->Brush : Level->Model;
	FLightMapIndex* Index		= &Model->LightMap(iLightMap);
	Zone						= Draw->Zone;
	BYTE ZoneID					= Zone ? Zone->Region.ZoneNumber : 255;
	LastLight					= FirstLight;
	StaticLights				= 0;
	DynamicLights				= 0;
	MovingLights				= 0;
	StaticLightingChanged		= 0;
	MapCoords					= &InMapCoords;
	ShadowMaskU					= (Index->UClamp+7) >> 3;
	ShadowMaskSpace				= ShadowMaskU * Index->VClamp;
	ShadowSkip					= ShadowMaskU*8 - Index->UClamp;
	OutLightMap					= &LightMap;
	SurfTime					= Surf.LightTime;
	iSurf						= Draw->iSurf;
	AMover* SurfMover			= Mover;

	// Find the lights.
	if( !Mover || !Mover->bDynamicLightMover )
	{
		guard(SetupNormalSurface);
		Mover = NULL;

		// Static lights.
		BYTE* ShadowBase = &Model->LightBits(Index->DataOffset);
		if( Index->iLightActors != INDEX_NONE )
			for( INT i=0; Model->Lights(i+Index->iLightActors); i++,ShadowBase+=ShadowMaskSpace )
				if( AddLight( Mover, Model->Lights(i+Index->iLightActors) ) )
					LastLight[-1].ShadowBits = ShadowBase;

		// Dynamic lights.
		for( FActorLink* Link=Draw->SurfLights; Link; Link=Link->Next )
			AddLight( Mover, Link->Actor );

		unguard;
	}
	else if( Mover->Region.iLeaf!=INDEX_NONE && Level->Model->Leaves.Num() )
	{
		guard(SetupMoverSurface);

		// Static lights.
		FLeaf& Leaf = Level->Model->Leaves(Mover->Region.iLeaf);
		if( Leaf.iPermeating!=INDEX_NONE )
			for( INT i=Leaf.iPermeating; Level->Model->Lights(i); i++ )
				if( ((Level->Model->Lights(i)->Location - MapCoords->Origin)|MapCoords->ZAxis) > 0.0 && Level->Model->Lights(i)->bSpecialLit==Mover->bSpecialLit )
					AddLight( NULL, Level->Model->Lights(i) );

		// Dynamic lights.
		for( FActorLink* Link=Draw->SurfLights; Link; Link=Link->Next )
			if( Link->Actor->bSpecialLit==Mover->bSpecialLit )
				AddLight( Mover, Link->Actor );

		// Volumetric lights.
		for( FActorLink* Volumetrics=Draw->Volumetrics; Volumetrics && LastLight<FinalLight; Volumetrics=Volumetrics->Next )
		{
			FLightInfo* Find;
			for( Find=FirstLight; Find<LastLight && Find->Actor!=Volumetrics->Actor; Find++ );
			Find->IsVolumetric = 1;
			if( Find==LastLight )
			{
				LastLight->Actor = Volumetrics->Actor;
				LastLight->Opt   = ALO_NotLight;
				LastLight->HiddenFromActor = 0;
				LastLight++;
			}
		}
		unguard;
	}

	// A device that traces shadows (PLAN.md M78) takes them off the light
	// map's lights where something stands in their way: it is told which
	// lights those are, and which have the Bsp's shadows in the map already.
	if( Frame->Viewport->RenDev->TracesShadows() )
	{
		FTraceSurfLight* Lights = New<FTraceSurfLight>( GMem, LastLight-FirstLight );
		INT NumLights = 0;
		for( FLightInfo* Info=FirstLight; Info<LastLight; Info++ )
		{
			if( Info->Opt!=ALO_NotLight )
			{
				Lights[NumLights].Actor	= Info->Actor;
				Lights[NumLights].Baked	= Info->ShadowBits!=NULL;
				NumLights++;
			}
		}
		Frame->Viewport->RenDev->TraceSurface( Frame, SurfMover, Draw->iZone, Lights, NumLights );
	}

	// Fog.
	if( Zone && Zone->bFogZone && Draw->Volumetrics && !(Draw->PolyFlags&PF_Translucent) )
	{
		guard(SetupVolumetrics);
		OutFogMap = &FogMap;
		for( FActorLink* Link=Draw->Volumetrics; Link && LastLight<FinalLight; Link=Link->Next )
		{
			FLightInfo* Find;
			for( Find=FirstLight; Find<LastLight && Find->Actor!=Link->Actor; Find++ );
			Find->IsVolumetric = 1;
			if( Find==LastLight )
			{
				LastLight->Actor     = Link->Actor;
				LastLight->Opt       = ALO_NotLight;
				LastLight++;
			}
		}

		// The map.
		FogMip.UBits			= appCeilLogTwo(Index->UClamp);
		FogMip.VBits			= appCeilLogTwo(Index->VClamp);
		FogMip.USize			= 1 << FogMip.UBits;
		FogMip.VSize			= 1 << FogMip.VBits;
		FogMap.Pan				= Index->Pan;
		FogMap.UScale			= Index->UScale;
		FogMap.VScale			= Index->VScale;
		FogMap.UClamp			= Index->UClamp;
		FogMap.VClamp			= Index->VClamp;
		FogMap.USize			= FogMip.USize;
		FogMap.VSize			= FogMip.VSize;
		FogMap.bRealtimeChanged = 1;
		FogMap.CacheID			= MakeCacheID( CID_RenderFogMap, iLightMap, ZoneID, Model );
		FogMip.DataPtr = New<BYTE>(GMem,FogMap.USize*FogMap.VSize*sizeof(DWORD)+sizeof(FColor));
		FogMap.MaxColor = (FColor*)FogMip.DataPtr; FogMip.DataPtr += sizeof(FColor);
		*FogMap.MaxColor = FColor(255,255,255,255);
		unguard;

		// Its lights, the farthest first.
		guard(MergeVolumetrics);
		UBOOL VirginFog = 1;
		LastVtric = FirstVtric;
		for( FLightInfo* Info=FirstLight; Info<LastLight; Info++ )
		{
			if( Info->IsVolumetric )
			{
				Info->ComputeFromActor( &FogMap, Frame );
				*LastVtric++ = Info;
			}
		}
		if( LastVtric != FirstVtric )
			appQsort( FirstVtric, LastVtric-FirstVtric, sizeof(FLightInfo*), LightInfoDistCompare );
		for( FLightInfo** Ptr=FirstVtric; Ptr<LastVtric; Ptr++ )
		{
			FLightInfo* Info = *Ptr;
			FVector	Vertex1  = VertexBase.TransformPointBy ( Frame->Coords );
			FVector VertDU   = VertexDU  .TransformVectorBy( Frame->Coords );
			FVector VertDV   = VertexDV  .TransformVectorBy( Frame->Coords );
			if( VirginFog )
			{					
				// The first just goes in.
				FColor* Dest = (FColor*)FogMip.DataPtr;
				for( INT i=0; i<FogMap.VClamp; i++ )
				{
					FVector Vertex = Vertex1;
					for( INT j=0; j<FogMap.UClamp; j++,Vertex += VertDU )
						Dest[j] = Info->VolPalette[appRound( Volumetric( Info, Vertex ) * 255.f )];
					Vertex1 += VertDV;
					Dest    += FogMap.USize; 
				}
				VirginFog = 0;
			}
			else
			{
				// The others dim what is there.
				FColor* Dest = (FColor*)FogMip.DataPtr;
				for( INT i=0; i<FogMap.VClamp; i++ )
				{
					FVector Vertex = Vertex1;
					for( INT j=0; j<FogMap.UClamp; j++,Vertex+=VertDU )
					{
						FLOAT FogAdd = Volumetric( Info, Vertex );
						if( *(DWORD*)&FogAdd )
						{
							DWORD Light = appRound( FogAdd  * 255.f );
							BYTE* Table = &ByteFog[128*(INT)Info->VolPalette[Light].A];
							Dest[j].R = Min(Table[Dest[j].R]+Info->VolPalette[Light].R,127); 
							Dest[j].G = Min(Table[Dest[j].G]+Info->VolPalette[Light].G,127); 
							Dest[j].B = Min(Table[Dest[j].B]+Info->VolPalette[Light].B,127); 
							Dest[j].A = Min(Dest[j].A+Info->VolPalette[Light].A,127); 
						}
					}
					Vertex1 += VertDV;
					Dest += FogMap.USize;
				}

			}
		}
		unguard;
	}

	// The light map.
	guard(SetupLightMap);
	LightMip.UBits			= appCeilLogTwo(Index->UClamp);
	LightMip.VBits			= appCeilLogTwo(Index->VClamp);
	LightMip.USize			= 1 << LightMip.UBits;
	LightMip.VSize			= 1 << LightMip.VBits;
	LightMap.Pan			= Index->Pan;
	LightMap.UScale			= Index->UScale;
	LightMap.VScale			= Index->VScale;
	LightMap.UClamp			= Index->UClamp;
	LightMap.VClamp			= Index->VClamp;
	LightMap.USize			= LightMip.USize;
	LightMap.VSize			= LightMip.VSize;
	LightMap.CacheID		= MakeCacheID( CID_StaticMap, iLightMap, ZoneID, Model );
	unguard;

	// Static lights stay in the cache, with the place the mover had.
	DWORD* Stream = (DWORD*)GCache.Get(LightMap.CacheID,*TopItemToUnlock++);
	struct FMoverStamp{ INT iLeaf; FVector Location; FRotator Rotation; };
	if( Mover && Stream )
	{
		StaticLightingChanged |= ((FMoverStamp*)Stream)->iLeaf    != Mover->Region.iLeaf;
		StaticLightingChanged |= ((FMoverStamp*)Stream)->Location != Mover->Location;
		StaticLightingChanged |= ((FMoverStamp*)Stream)->Rotation != Mover->Rotation;
	}
	if( !Stream || StaticLightingChanged )
	{
		guard(StaticLighting);
		StaticLightingChanged=1;
		if( !Stream )
			Stream = (DWORD*)GCache.Create( LightMap.CacheID, TopItemToUnlock[-1], (LightMap.USize*LightMap.VClamp) * sizeof(DWORD) + sizeof(FColor) + sizeof(FMoverStamp), DEFAULT_ALIGNMENT, LightMap.USize*(LightMap.VSize-LightMap.VClamp) );
		if( Mover )
		{
			((FMoverStamp*)Stream)->iLeaf    = Mover->Region.iLeaf;
			((FMoverStamp*)Stream)->Location = Mover->Location;
			((FMoverStamp*)Stream)->Rotation = Mover->Rotation;
		}
		Stream += sizeof(FMoverStamp)/sizeof(DWORD);
		LightMap.MaxColor = (FColor*)Stream++;
		*LightMap.MaxColor = FColor(255,255,255,255);

		// Ambient light.
		AmbientVector = FGetHSV( Zone->AmbientHue, Zone->AmbientSaturation, Zone->AmbientBrightness );
		FColor AmbientColor( AmbientVector*0.25f );
		Exchange( AmbientColor.R, AmbientColor.B );
		AmbientColor.A = 127;
		DWORD* Temp = Stream;
		for( INT i=0; i<LightMap.VClamp; i++ )
		{
			for( INT j=0; j<LightMap.UClamp; j++ )
				Temp[j] = GET_COLOR_DWORD(AmbientColor);
			Temp += LightMap.USize;
		}

		// The lights.
		FMemMark Mark(GMem);
		for( FLightInfo* Info = FirstLight; Info < LastLight; Info++ )
		{
			if( Info->Opt == ALO_StaticLight )
			{
				Info->ComputeFromActor( &LightMap, Frame );
				BYTE* ShadowMap = New<BYTE>(GMem,ShadowMaskSpace*8);
				ShadowMapGen( LightMap, Info->ShadowBits, ShadowMap );
				Info->IlluminationMap = New<BYTE>(GMem,LightMap.UClamp*LightMap.VClamp);
				Info->Effect.SpatialFxFunc( LightMap, Info, ShadowMap, Info->IlluminationMap );
				Merge( LightMap, Info->Actor->LightEffect, 0, Info, Stream, Stream );
				Mark.Pop();
			}
		}
		LightMap.bRealtimeChanged = 1;
		unguard;
	}
	else
	{
		Stream += sizeof(FMoverStamp)/sizeof(DWORD);
		LightMap.MaxColor = (FColor*)Stream++;
	}

	// The other lights are added every frame.
	if( DynamicLights || MovingLights )
	{
		guard(DynamicLight);
		DWORD* Static = Stream;
		LightMap.CacheID = MakeCacheID( CID_DynamicMap, iLightMap, ZoneID, Model );
		if( Merged )
		{
			// Only wanted once.
			Stream = New<DWORD>(GMem,LightMap.USize*LightMap.VSize+1);
			LightMap.MaxColor = (FColor*)Stream++;
		}
		else
		{
			// It may have been built this frame.
			Stream = (DWORD*)GCache.Get( LightMap.CacheID, *TopItemToUnlock++ );
			if( !Stream || *(FTime*)Stream!=Frame->Viewport->CurrentTime )
			{
				if( !Stream )
					Stream = (DWORD*)GCache.Create( LightMap.CacheID, TopItemToUnlock[-1], (LightMap.USize*LightMap.VClamp + 3) * sizeof(DWORD), DEFAULT_ALIGNMENT, LightMap.USize*(LightMap.VSize-LightMap.VClamp) );
				*(FTime*)Stream = Frame->Viewport->CurrentTime;
				Stream += 2;
				LightMap.MaxColor = (FColor*)Stream++;
			}
			else
			{
				*(FTime*)Stream = Frame->Viewport->CurrentTime;
				Stream += 2;
				LightMap.MaxColor = (FColor*)Stream++;
				goto SkipDynamicLight;
			}
		}
		*LightMap.MaxColor = FColor(255,255,255,255);

		// Start with the static lights.
		DWORD *TmpStatic=Static, *TmpStream=Stream;
		for( INT i=0; i<LightMap.VClamp; i++ )
		{
			appMemcpy( TmpStream, TmpStatic, LightMap.UClamp*sizeof(DWORD) );
			TmpStatic += LightMap.USize;
			TmpStream += LightMap.USize;
		}

		// Distance fog goes first, so that it doesn't dim the others.
		FMemMark Mark(GMem);
		LightMap.bRealtimeChanged = 1;
		for( INT Pass=0; Pass<2; Pass++ )
		{
			for( FLightInfo* Info=FirstLight; Info<LastLight; Info++ )
			{
				if( ((Info->Effect.SpatialFxFunc==spatial_DistanceFog) ^ Pass) && (Info->Opt==ALO_DynamicLight || Info->Opt==ALO_MovingLight) )
				{	
					BYTE* ShadowMap;
					Info->ComputeFromActor( &LightMap, Frame );
					if( Info->Opt==ALO_MovingLight )
					{
						// No shadows.
						ShadowMap = New<BYTE>(GMem,ShadowMaskSpace*8);
						ShadowMapGen( LightMap, NULL, ShadowMap );
						Info->IlluminationMap = New<BYTE>(GMem,LightMap.UClamp*LightMap.VClamp);
						Info->Effect.SpatialFxFunc( LightMap, Info, ShadowMap, Info->IlluminationMap );
					}
					else if( Info->Effect.IsSpatialDynamic )
					{
						// The illumination changes, the shadows don't.
						QWORD CacheID = MakeCacheID( CID_ShadowMap, Draw->iSurf, 0, Info->Actor );
						ShadowMap = (BYTE *)GCache.Get( CacheID, *TopItemToUnlock++ );
						if( !ShadowMap  )
						{
							ShadowMap = (BYTE *)GCache.Create( CacheID, TopItemToUnlock[-1], ShadowMaskSpace*8 );
							ShadowMapGen( LightMap, Info->ShadowBits, ShadowMap );
						}
						Info->IlluminationMap = New<BYTE>(GMem,LightMap.UClamp*LightMap.VClamp);
						Info->Effect.SpatialFxFunc( LightMap, Info, ShadowMap, Info->IlluminationMap );
					}
					else
					{
						// Only the color changes.
						QWORD CacheID = MakeCacheID( CID_IlluminationMap, Draw->iSurf, 0, Info->Actor );
						Info->IlluminationMap = (BYTE *)GCache.Get( CacheID, *TopItemToUnlock++ );
						if( !Info->IlluminationMap || Info->Actor->bLightChanged )
						{
							ShadowMap = New<BYTE>(GMem,ShadowMaskSpace*8);
							ShadowMapGen( LightMap, Info->ShadowBits, ShadowMap );
							if( !Info->IlluminationMap )
								Info->IlluminationMap = (BYTE *)GCache.Create( CacheID, TopItemToUnlock[-1], (LightMap.UClamp*(LightMap.VClamp+1)+1) * sizeof(BYTE) );
							Info->Effect.SpatialFxFunc( LightMap, Info, ShadowMap, Info->IlluminationMap );
						}
					}

					if( Info->IsDistanceFog )
						MergeDistanceFog( LightMap, Info->Actor->LightEffect, Key, Info, Stream, Stream );
					else
						Merge( LightMap, Info->Actor->LightEffect, Key, Info, Stream, Stream );
					Mark.Pop();
				}
			}
		}
		unguard;
	}
	SkipDynamicLight:;

	// Done.
	LightMip.DataPtr = (BYTE*)Stream;
	Surf.LightTime = LevelInfo->TimeSeconds;

	STAT(unclock(GStat.IllumTime));
	unguard;
}

// Frees what a surface's lighting used.
void FLightManager::FinishSurf()
{
	guard(FLightManager::FinishSurf);

	Mark.Pop();
	while( TopItemToUnlock > &ItemsToUnlock[0] )
		(*--TopItemToUnlock)->Unlock();

	STAT(GStat.Lightage += LightMap.UClamp * LightMap.VClamp);
	STAT(GStat.LightMem += LightMap.UClamp * LightMap.VClamp * sizeof(FLOAT));

	unguard;
}

/*-----------------------------------------------------------------------------
	Adding lights.
-----------------------------------------------------------------------------*/

// Puts a light on the list.
UBOOL FLightManager::AddLight( AActor* Actor, AActor* Light )
{
	guardSlow(FLightManager::AddLight);

	// Lights that changed after the surface was last built stay in.
	if( Light->LastRenderTime > SurfTime )
		StaticLightingChanged = 1;
	else if
	(	LastLight>=FinalLight
	||	Light->LightType==LT_None
	||	Light->bIsGhost
	||	Light==Actor )
		return 0;

	UBOOL IsTrigger = 0;
	if( !Light->bStatic && Light->IsA(ATriggerLight::StaticClass()) )
		IsTrigger = 1;
	if( Light->LightBrightness==0 && !StaticLightingChanged )
		return 0;

	// What kind it is.
	if( Actor )
	{
		LastLight->Opt = ALO_MovingLight;
		MovingLights++;
	}
	else if( Light->LightEffect == LE_OmniBumpMap )
	{
		LastLight->Opt = ALO_NotLight;
	}
	else if( !IsTrigger && (Light->bDynamicLight || !(Light->bStatic || Light->bNoDelete)) )
	{
		LastLight->Opt = ALO_MovingLight;
		MovingLights++;
	}
	else if
	(	(Light->bStatic || IsTrigger)
	&&	Light->LightType==LT_Steady
	&&	!Effects[Light->LightEffect].IsSpatialDynamic
	&&	!Effects[Light->LightEffect].IsMergeDynamic )
	{
		LastLight->Opt = ALO_StaticLight;
		StaticLights++;
	}
	else
	{
		LastLight->Opt = ALO_DynamicLight;
		DynamicLights++;
	}

	// Add it.
	LastLight->Actor        = Light;
	LastLight->IsVolumetric = 0;
	LastLight->ShadowBits   = NULL;
	LastLight->HiddenFromActor = 0;
	if( Light->bLightChanged )
		StaticLightingChanged = 1;
	LastLight++;
	return 1;
	unguardSlow;
}

/*-----------------------------------------------------------------------------
	Actors.
-----------------------------------------------------------------------------*/

enum {MaxActorLights=16};
enum {DesiredActorLights=3};

AActor* Consider[120];
INT NumConsider=0;
INT ConsiderTag=0;

// Lists a light that reaches the actor, once.
inline void AddConsider( AActor* Actor, AActor* Light, BYTE Factor )
{
	if( Light->ExtraTag!=ConsiderTag )
	{
		FLOAT DistSquared = FDistSquared(Actor->Location,Light->Location);
		FLOAT Radius      = Light->WorldLightRadius();
		if( Light->bSpecialLit==Actor->bSpecialLit && DistSquared<Square(Radius) )
		{
			Light->LightingTag = appRound((1.0-SqrtApprox(DistSquared)/Radius) * Light->LightBrightness * 1024.0);
			Light->ExtraTag    = ConsiderTag;
			Light->SpecialTag  = Factor;
			Consider[NumConsider++] = Light;
		}
	}
}

// Sorts lights, the strongest first.
static INT Compare( const AActor* A1, const AActor* A2 )
{
	return 1 - 2*(A1->LightingTag>A2->LightingTag);
}

// Finds the lights of an actor. Returns the poly flags they need.
DWORD FLightManager::SetupForActor( FSceneNode* InFrame, AActor* InActor, FVolActorLink* LeafLights, FActorLink* Volumetrics )
{
	guard(FLightManager::SetupForActor);
	DWORD Result=0;

	// The actor.
	Mark      = FMemMark(GMem);
	Frame     = InFrame;
	Level	  = Frame->Level;
	LevelInfo = Level->GetLevelInfo();
	Unclamped = Frame->Viewport->RenDev->UnclampedLighting();
	Actor     = InActor;
	Zone	  = Actor->Region.Zone ? Actor->Region.Zone : LevelInfo;
	MapCoords = NULL;
	LastLight = FirstLight;
	Diffuse   = Actor->ScaleGlow;
	if( Actor->Region.ZoneNumber==0 )
		Level->SetActorZone( Actor, 1, 0 );

	// Ambient light.
	FLOAT C       = Actor->AmbientGlow==255 ? 0.25+0.2*sin(8.0*Frame->Viewport->CurrentTime) : Actor->AmbientGlow==254 ? 0.0 : Actor->AmbientGlow/255.0;
	AmbientVector = FVector(C,C,C) + FGetHSV( Zone->AmbientHue, Zone->AmbientSaturation, Zone->AmbientBrightness );

	if
	(	!Actor->bUnlit
	&&	Actor->Region.iLeaf!=INDEX_NONE
	&&	Level->Model->Leaves.Num()
	&&	Frame->Viewport->Actor->RendMap==REN_DynLight 
	&&	!Frame->Viewport->GetOuterUClient()->NoLighting )
	{
		// The lights it had the last time are in the cache.
		INT Delta      = Clamp((INT)((Frame->Viewport->CurrentTime-Frame->Viewport->LastUpdateTime)*768.0),0,255);
		INT FrameCount = Frame->Viewport->FrameCount;
		INT* Num       = NULL;
		struct FInfo
		{
			AActor* Actor;
			BYTE Factor;
			INT Index;
		} *Senders;
		UBOOL FirstSeeActor = 0;
		QWORD CacheID  = MakeCacheID( CID_ActorLightCache, Actor );
		Senders        = (FInfo*)GCache.Get( CacheID, *TopItemToUnlock++ );
		if( Senders )
		{
			// Keep those that still exist.
			guardSlow(CacheLook);
			Num = (INT*)Senders++;
			INT NewNum=0;
			for( INT i=0; i<*Num; i++ )
			{
				if( NewNum!=i )
					Senders[NewNum] = Senders[i];
				if( UObject::GetIndexedObject(Senders[i].Index)==Senders[i].Actor && !Senders[i].Actor->bDeleteMe )
					NewNum++;
			}
			*Num = NewNum;
			unguardSlow;
		}
		else
		{
			guardSlow(CacheCreate);
			FirstSeeActor = 1;
			Senders  = (FInfo*)GCache.Create( CacheID, TopItemToUnlock[-1], (MaxActorLights+1) * sizeof(FInfo) );
			Num      = (INT*)Senders++;
			*Num     = 0;
			unguardSlow;
		}

		// List the lights that reach it: those it had,
		NumConsider=0;
		ConsiderTag++;
		guardSlow(ConsiderLights);
		for( INT i=0; i<*Num; i++ )
			if( Senders[i].Actor )
				AddConsider( Actor, Senders[i].Actor, Senders[i].Factor );
		unguardSlow;

		// its leaf's static ones,
		guardSlow(StaticLeafLights);
		FLeaf& Leaf = Level->Model->Leaves(Actor->Region.iLeaf);
		if( Leaf.iPermeating!=INDEX_NONE )
			for( INT i=Leaf.iPermeating; Level->Model->Lights(i) && NumConsider<ARRAY_COUNT(Consider); i++ )
				AddConsider( Actor, Level->Model->Lights(i), 0 );
		unguardSlow;

		// and its leaf's dynamic ones.
		guardSlow(DynamicLeafLights);
		for( FVolActorLink* Link=LeafLights; Link && NumConsider<ARRAY_COUNT(Consider); Link=Link->Next )
			AddConsider( Actor, Link->Actor, 255 );
		unguardSlow;

		// The strongest first.
		Sort( Consider, NumConsider );

		// Lights fade in and out as they become visible or hidden. Each is
		// traced every so many frames. A device that traces shadows against
		// the mesh (PLAN.md M78) is given, as well, the lights hidden from
		// its centre that would otherwise count: they light it in full, and
		// the device takes them off where they are hidden, pixel by pixel,
		// or all of them if it doesn't trace them. (Shadows can take off only
		// light that was put on.)
		UBOOL Traced = URender::TracingScene( Frame );
		INT NumStaticVisible=0, NumRealVisible=0, Threshold=-1;
		guardSlow(TraceVis);
		for( INT i=0; i<NumConsider; i++ )
		{
			UBOOL IsVisible, Hidden=0;
			if( Consider[i]->LightingTag<Threshold || (Consider[i]->bStatic ? NumStaticVisible : NumRealVisible)>=DesiredActorLights )
			{
				IsVisible = 0;
			}
			else if( !Consider[i]->bStatic && Consider[i]->bMovable )
			{
				IsVisible = 1;
			}
			else if( FirstSeeActor || ((FrameCount ^ Consider[i]->GetIndex())&15)==0 )
			{
				FCheckResult Hit(0);
				IsVisible = Level->Model->LineCheck( Hit, NULL, Consider[i]->Location, Actor->Location, FVector(0,0,0), 0 );
				if( IsVisible && FirstSeeActor )
					Consider[i]->SpecialTag = 255;
				Hidden = !IsVisible;
			}
			else
			{
				IsVisible = (Consider[i]->SpecialTag&1);
				Hidden = !IsVisible;
			}

			if( Consider[i]->LightEffect == LE_DistanceFog )
				IsVisible = 1;
			if( IsVisible )
			{
				NumRealVisible++;
				if( Consider[i]->bStatic )
					NumStaticVisible++;
				if( Threshold==-1 )
					Threshold = Consider[i]->LightingTag/8;
				AddLight( Actor, Consider[i] );
				Consider[i]->SpecialTag = Min( Consider[i]->SpecialTag+Delta, 255 ) | 1;
			}
			else
			{
				Consider[i]->SpecialTag = Max( Consider[i]->SpecialTag-Delta, 0 ) & ~1;
				FLightInfo* Added = LastLight;
				UBOOL WasAdded = Consider[i]->SpecialTag>0 && AddLight( Actor, Consider[i] );
				if( Hidden && Traced && Consider[i]->LightEffect!=LE_DistanceFog && (WasAdded || AddLight( Actor, Consider[i] )) )
					Added->HiddenFromActor = 1;
			}
		}
		unguardSlow;

		// Remember those that count.
		guardSlow(Recache);
		*Num=0;
		for( INT i=0; i<NumConsider && *Num<MaxActorLights; i++ )
		{
			if( Consider[i]->SpecialTag > 1 )
			{
				Senders[*Num].Actor  = Consider[i];
				Senders[*Num].Index  = Consider[i]->GetIndex();
				Senders[*Num].Factor = Consider[i]->SpecialTag;
				++*Num;
			}
		}
		unguardSlow;

		// Volumetric lights.
		guardSlow(Vtrics);
		for( ; Volumetrics && LastLight<FinalLight; Volumetrics=Volumetrics->Next )
		{
			Result |= PF_RenderFog;
			FLightInfo* Find;
			for( Find=FirstLight; Find<LastLight && Find->Actor!=Volumetrics->Actor; Find++ );
			Find->IsVolumetric = 1;
			if( Find==LastLight )
			{
				LastLight->Actor = Volumetrics->Actor;
				LastLight->Opt   = ALO_NotLight;
				LastLight->HiddenFromActor = 0;
				STAT(GStat.MeshVtricCount++);
				LastLight++;
			}
		}
		unguardSlow;

		// Set them up.
		guardSlow(SetupLights);
		LastVtric = FirstVtric;
		for( FLightInfo* Light=FirstLight; Light<LastLight; Light++ )
		{
			Light->ComputeFromActor( NULL, Frame );
			Light->FloatColor *= (Light->HiddenFromActor ? 255 : Light->Actor->SpecialTag)/255.0;
			if( Light->IsVolumetric )
				*LastVtric++ = Light;
		}
		if( LastVtric != FirstVtric )
			appQsort( FirstVtric, LastVtric-FirstVtric, sizeof(FLightInfo*), LightInfoDistCompare );
		unguardSlow;
	}
	STAT(GStat.MeshLightCount+=(LastLight-FirstLight));
	return Result;
	unguard;
}

// Frees what an actor's lighting used.
void FLightManager::FinishActor()
{
	guard(FLightManager::FinishActor);

	// A device that traced the mesh's shadows is done with it.
	if( TracingActor )
	{
		Frame->Viewport->RenDev->TraceActor( Frame, NULL );
		TracingActor = 0;
	}

	Mark.Pop();
	while( TopItemToUnlock > &ItemsToUnlock[0])
		(*--TopItemToUnlock)->Unlock();

	unguard;
}

/*-----------------------------------------------------------------------------
	Ray-traced shadows' lights.
-----------------------------------------------------------------------------*/

//
// Gives a device that traces shadows (PLAN.md M78) the lights SetupForActor
// found for a mesh of the level, as Light lights its vertices with them, so
// that it can take off, pixel by pixel, the share of those that something
// stands in front of. FinishActor tells it the mesh is done.
//
void FLightManager::TraceActor( AActor* Owner )
{
	guard(FLightManager::TraceActor);
	FTraceActorLight* Lights = New<FTraceActorLight>( GMem, Max<INT>(LastLight-FirstLight,1) );
	INT NumLights = 0;
	for( FLightInfo* Info=FirstLight; Info<LastLight; Info++ )
	{
		// Those Light adds up: not the volumetric ones, nor distance fog.
		if( Info->Opt==ALO_NotLight || Info->Effect.SpatialFxFunc==spatial_DistanceFog )
			continue;
		FTraceActorLight& L = Lights[NumLights++];
		L.Actor		= Info->Actor;
		L.Location	= Info->Location;
		L.Color		= Info->FloatColor;
		L.Radius	= Info->Radius;
		L.Hidden	= Info->HiddenFromActor;
	}
	FTraceActor T;
	T.Actor		= Owner;
	T.Ambient	= AmbientVector;
	T.Scale		= Diffuse * 1.4f;
	T.Specular	= Actor->Specular;
	T.Lights	= Lights;
	T.NumLights	= NumLights;
	Frame->Viewport->RenDev->TraceActor( Frame, &T );
	TracingActor = 1;
	unguard;
}

//
// Where a light's animated effect is at the level's time, for the device's
// shader, which lights as UnLight.cpp's spatial functions do (PLAN.md
// M81): what they add to an angle or to a SinTab index for the time,
// brought back into a range a float holds well. The angles repeat every
// turn, and the table every 65536.
//
static FLOAT TracePhase( AActor* Light, BYTE Effect, DOUBLE Time )
{
	switch( Effect )
	{
		case LE_Searchlight:
		{
			// spatial_SearchLight's offset, which is taken modulo 8 pi with
			// the angle (-4 pi to 4 pi) added: kept at least 4 pi, so that
			// the sum's sign, and with it the remainder, is the same.
			DOUBLE Offset = Light->LightPhase*(PI/32.0) + 2.0*PI;
			if( Light->LightPeriod )
				Offset += 35.0*Time/Light->LightPeriod;
			if( Offset>=4.0*PI )
				Offset = 4.0*PI + fmod( Offset - 4.0*PI, 8.0*PI );
			return (FLOAT)Offset;
		}
		case LE_Rotor:
			return (FLOAT)fmod( 3.5*Time, 2.0*PI );
		case LE_Disco:
		case LE_Interference:
			return (FLOAT)fmod( 5.0*Time, 2.0*PI );
		case LE_SlowWave:
			return (FLOAT)fmod( 1024.0*35.0*Time, 65536.0 );
		case LE_FastWave:
			return (FLOAT)fmod( 2048.0*35.0*Time, 65536.0 );
		case LE_Shock:
			return (FLOAT)fmod( 16.0*4000.0*Time, 65536.0 );
		default:
			return 0.f;
	}
}

//
// Gives a device that traces shadows (PLAN.md M78) the frame's level and
// the lights in it, with the colors and brightness FLightInfo would light
// with now, each of the kind AddLight makes it.
//
void URender::TraceScene( FSceneNode* Frame )
{
	guard(URender::TraceScene);
	FMemMark Mark(GMem);
	ULevel* Level  = Frame->Level;
	DOUBLE Time	   = Level->GetLevelInfo()->TimeSeconds;
	UBOOL Realtime = (Frame->Viewport->Actor->ShowFlags & SHOW_PlayerCtrl)!=0;
	FTraceLight* Lights = New<FTraceLight>( GMem, Level->Actors.Num() );
	INT NumLights = 0;
	for( INT i=0; i<Level->Actors.Num(); i++ )
	{
		// What AddLight takes, but for the effects that light nothing
		// themselves (bump maps, distance fog).
		AActor* Light = Level->Actors(i);
		if
		(	!Light
		||	Light->bDeleteMe
		||	Light->LightType==LT_None
		||	Light->LightBrightness==0
		||	Light->bIsGhost
		||	Light->LightEffect==LE_OmniBumpMap
		||	Light->LightEffect==LE_DistanceFog )
			continue;

		FTraceLight& T = Lights[NumLights++];
		T.Actor		 = Light;
		T.Location	 = Light->Location;
		T.Direction	 = Light->GetViewRotation().Vector();
		T.Radius	 = Light->WorldLightRadius();
		T.Effect	 = Light->LightEffect<LE_MAX ? Light->LightEffect : LE_None;
		T.Cone		 = Light->LightCone;
		T.SpecialLit = Light->bSpecialLit;
		T.Phase		 = TracePhase( Light, T.Effect, Time );

		// The color, as ComputeFromActor has it.
		FLOAT Brightness = Light->LightBrightness/255.f;
		GlobalLighting( Realtime, Light, Brightness, T.Color );
		T.Color *= Brightness * Light->Level->Brightness;

		// The kind, as AddLight has it for a surface of the level.
		UBOOL IsTrigger = !Light->bStatic && Light->IsA(ATriggerLight::StaticClass());
		const FLocalEffectEntry& Effect = FLightManager::Effects[T.Effect];
		if( !IsTrigger && (Light->bDynamicLight || !(Light->bStatic || Light->bNoDelete)) )
			T.Kind = TRACELIGHT_Moving;
		else if
		(	(Light->bStatic || IsTrigger)
		&&	Light->LightType==LT_Steady
		&&	!Effect.IsSpatialDynamic
		&&	!Effect.IsMergeDynamic )
			T.Kind = TRACELIGHT_Static;
		else
			T.Kind = TRACELIGHT_Dynamic;
	}
	Frame->Viewport->RenDev->TraceScene( Frame, Lights, NumLights );
	Mark.Pop();
	unguard;
}

/*-----------------------------------------------------------------------------
	The lighting subsystem.
-----------------------------------------------------------------------------*/

static FLightManager GLightManagerInstance;
RENDER_API FLightManagerBase* GLightManager = &GLightManagerInstance;

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
