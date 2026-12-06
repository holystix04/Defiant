#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
//
// SceneTrace.frag: Scene.frag for a light map drawn with ray-traced shadows
// (PLAN.md M78). The light map already has every light's full share. The
// four strongest of its lights at each pixel are worked out again, as
// UnLight.cpp lights a surface, a ray is traced to each, and the share of
// those that something stands in front of is taken off, down to nothing,
// less however much the light map falls short of what its lights add up to.
//
// A light whose light map has its shadow bits already holds the Bsp's
// shadows: where the Bsp stands in its way, the light map has none of it to
// take off, and elsewhere its ray tests only movers and meshes. A light
// without them (one that moves) shines through walls in the original, and
// its ray tests everything.
//

#include "Scene.glsl"

layout(set=2, binding=0) uniform accelerationStructureEXT Scene;

// What an instance is, and the masks that leave a kind out of a ray
// (VulkanTrace.cpp has the same).
const uint MaskWorld	= 0x01u;
const uint MaskMover	= 0x02u;
const uint MaskMesh		= 0x04u;
const uint MaskAll		= 0xffu;
const uint NoInstance	= 0xffffffffu;

// A light of the frame (VulkanTrace.cpp, FVulkanTraceLight).
struct FTraceLight
{
	vec4	Location;	// w: its radius.
	vec4	Color;		// What its palette scales the illumination by.
	vec4	Direction;	// Where a spotlight points; w: the sine of its cone's edge.
	uint	Effect;		// ELightEffect.
	uint	Ignore;		// Its own actor's instance, which doesn't shadow it.
	uint	Pad0, Pad1;
};
layout(buffer_reference, std430, buffer_reference_align=16) readonly buffer FTraceLights
{
	FTraceLight Light[];
};

// The light map being drawn (VulkanTrace.cpp, FVulkanTraceSurface).
layout(buffer_reference, std430, buffer_reference_align=16) readonly buffer FTraceSurface
{
	vec4			Origin;		// The eye.
	vec4			XAxis;		// The view's right; w: its centre's X on the frame.
	vec4			YAxis;		// Its down; w: the centre's Y.
	vec4			ZAxis;		// Ahead; w: 1/Proj.Z.
	vec4			Normal;		// The surface's plane.
	FTraceLights	Lights;
	uint			Ignore;		// The mover it is part of, which doesn't shadow it.
	uint			NumLights;
	uint			Debug;		// ETraceDebug.
	uint			FrameLights;	// How many Lights has.
	uint			Light[];	// Each light's index in Lights, and Baked.
};
const uint Baked = 0x80000000u;

// The most lights a surface has (HardwareDrv.h, TRACE_SURFACE_LIGHTS).
const uint MaxSurfaceLights = 16u;

// RTDEBUG's views (HardwareDrv.h, ETraceDebug).
const uint DebugShadow	= 1u;
const uint DebugLights	= 2u;

// The light effects with a shape of their own (ELightEffect).
const uint LE_StaticSpot	= 8u;
const uint LE_Spotlight		= 12u;
const uint LE_NonIncidence	= 13u;
const uint LE_Shell			= 14u;
const uint LE_Cylinder		= 17u;

// What RTDEBUG shows in place of the pixel, if anything.
bool TraceDebugShown = false;
vec3 TraceDebugColor = vec3( 0.0 );

//
// What a light puts in a surface's illumination map at P, on a plane facing
// N, as UnLight.cpp's spatial functions do: from nothing to Src, which is
// what a point with nothing between it and the light has (ShadowMapGen
// gives 254 from shadow bits, 127 without).
//
float Illumination( FTraceLight L, vec3 P, vec3 N, float Src )
{
	vec3  V			= P - L.Location.xyz;
	float SizeSq	= dot( V, V );
	float RRadius	= 1.0 / max( L.Location.w, 1.0 );

	// A cylinder reaches along its axis, however far.
	if( L.Effect==LE_Cylinder )
		return Src * max( 1.0 - (V.x*V.x + V.y*V.y) * RRadius*RRadius, 0.0 );

	// Nothing beyond the radius; within it, LightDist's table: the falloff
	// over the distance, both as fractions of the radius.
	float Index = SizeSq * RRadius*RRadius * 4093.0;
	if( Index>=4096.0 )
		return 0.0;
	if( L.Effect==LE_NonIncidence )
		return Src * (1.02 - sqrt(SizeSq) * RRadius);
	if( L.Effect==LE_Shell )
	{
		float D = sqrt( SizeSq ) * RRadius;
		return D<1.0 && D>0.8 ? Src * (1.0 - 10.0*abs(D - 0.9)) : 0.0;
	}
	float S			= sqrt( (Index + 1.0) / 4096.0 );
	float Falloff	= (2.0*S*S*S - 3.0*S*S + 1.0) / S;

	// The light's distance from the plane, over the radius: with Falloff's
	// division by the distance, the cosine of the light's angle.
	float Diffuse = abs( dot(L.Location.xyz - P, N) ) * RRadius;

	// A spotlight's cone.
	if( L.Effect==LE_Spotlight || L.Effect==LE_StaticSpot )
	{
		float VDotV	= dot( V, L.Direction.xyz );
		float Sine	= L.Direction.w;
		if( !(VDotV>0.0 && VDotV*VDotV>Sine*Sine*SizeSq) )
			return 0.0;
		float RSine = 1.0 / (1.0 - Sine);
		float Scale = VDotV * RSine * inversesqrt(SizeSq) - Sine * RSine;
		return Src * Falloff * Scale*Scale * Diffuse;
	}
	return Src * Falloff * Diffuse;
}

//
// A light's share of a light map at P: its illumination, a byte, through
// its palette, whose entries stop at 127, as the texture has it (its 7 bits
// doubled).
//
vec3 Share( FTraceLight L, vec3 P, vec3 N, bool IsBaked )
{
	float Index = min( Illumination(L, P, N, IsBaked ? 254.0 : 127.0), 255.0 );
	return min( Index * L.Color.rgb, vec3(127.0) ) * (2.0/255.0);
}

//
// Whether anything that Mask lets a ray see is between Start and Far along
// Dir, but the instances Ignore and Also.
//
bool Blocked( vec3 Start, vec3 Dir, float Far, uint Mask, uint Ignore, uint Also )
{
	// Hits are looked at one by one only if some are to be passed over.
	bool Filter = Ignore!=NoInstance || Also!=NoInstance;
	uint Flags = gl_RayFlagsTerminateOnFirstHitEXT | (Filter ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsOpaqueEXT);
	rayQueryEXT Query;
	rayQueryInitializeEXT( Query, Scene, Flags, Mask, Start, 0.0, Dir, Far );
	while( rayQueryProceedEXT(Query) )
	{
		uint Hit = rayQueryGetIntersectionInstanceCustomIndexEXT( Query, false );
		if( Hit!=Ignore && Hit!=Also )
			rayQueryConfirmIntersectionEXT( Query );
	}
	return rayQueryGetIntersectionTypeEXT( Query, true )!=gl_RayQueryCommittedIntersectionNoneEXT;
}

//
// The light map less what the shadows take off it, at this pixel.
//
vec3 Shadowed( vec3 LightMap )
{
	FTraceSurface Surf = FTraceSurface( C.TraceData );
	FTraceLights Lights = Surf.Lights;

	// Every index is kept to what the record has: lavapipe runs the lanes
	// outside the triangle through the loops as well, with whatever they
	// read, and would read the lights far out of bounds.
	uint NumLights = min( Surf.NumLights, MaxSurfaceLights );
	uint LastLight = max( Surf.FrameLights, 1u ) - 1u;

	// The pixel in the world: its depth is 1/W, and across the view it is
	// as far from the centre as the projection put it.
	float Z		= 1.0 / gl_FragCoord.w;
	vec2 Across	= (gl_FragCoord.xy - vec2(Surf.XAxis.w, Surf.YAxis.w)) * (Z * Surf.ZAxis.w);
	vec3 P		= Surf.Origin.xyz + Across.x * Surf.XAxis.xyz + Across.y * Surf.YAxis.xyz + Z * Surf.ZAxis.xyz;
	vec3 N		= Surf.Normal.xyz;

	// The four strongest lights here, and what all of them together should
	// have put in the light map.
	vec3 Expected = vec3( 0.0 );
	vec3 Strong[4];
	uint Which[4];
	float Power[4];
	for( int k=0; k<4; k++ )
	{
		Strong[k]	= vec3( 0.0 );
		Which[k]	= 0u;
		Power[k]	= 0.0;
	}
	for( uint i=0u; i<NumLights; i++ )
	{
		uint Entry	= (Surf.Light[i] & Baked) | min( Surf.Light[i] & ~Baked, LastLight );
		vec3 Light	= Share( Lights.Light[Entry & ~Baked], P, N, (Entry & Baked)!=0u );
		float Pw	= max( Light.r, max(Light.g, Light.b) );
		Expected	+= Light;
		if( Pw<=Power[3] )
			continue;
		int k = 3;
		for( ; k>0 && Power[k-1]<Pw; k-- )
		{
			Strong[k]	= Strong[k-1];
			Which[k]	= Which[k-1];
			Power[k]	= Power[k-1];
		}
		Strong[k]	= Light;
		Which[k]	= Entry;
		Power[k]	= Pw;
	}

	// A ray to each, from just off the surface on the eye's side (further
	// off further away, where the depth is coarser) to just short of the
	// light. What blocks it takes the light's share.
	vec3 Out	= dot( N, Surf.Origin.xyz - P )<0.0 ? -N : N;
	vec3 Start	= P + Out * (0.5 + Z * (1.0/2048.0));
	vec3 Taken	= vec3( 0.0 );
	int Traced	= 0;
	for( int k=0; k<4; k++ )
	{
		if( Power[k]<=0.0 )
			break;
		FTraceLight L	= Lights.Light[Which[k] & ~Baked];
		bool IsBaked	= (Which[k] & Baked)!=0u;
		vec3 ToLight	= L.Location.xyz - Start;
		float Dist		= length( ToLight );
		if( Dist<=2.0 )
			continue;
		vec3 Dir	= ToLight / Dist;
		float Far	= Dist - 1.0;
		Traced++;
		if( IsBaked && Blocked( Start, Dir, Far, MaskWorld, NoInstance, NoInstance ) )
			Expected -= Strong[k];
		else if( Blocked( Start, Dir, Far, IsBaked ? MaskMover|MaskMesh : MaskAll, L.Ignore, Surf.Ignore ) )
			Taken += Strong[k];
	}

	// Where the light map has less than its lights should give it, as where
	// they add up past what a channel holds (Merge stops each at 127), or
	// where something already shadows it that isn't known here, only what
	// is taken beyond that shortfall comes off.
	vec3 Short	= max( Expected - LightMap, vec3(0.0) );
	vec3 Result	= max( LightMap - max(Taken - Short, vec3(0.0)), vec3(0.0) );

	// RTDEBUG: the light map with what was taken off it in red, or how many
	// lights were traced, from none (grey) to four (red).
	const vec3 Luma = vec3( 0.30, 0.59, 0.11 );
	if( Surf.Debug==DebugShadow )
	{
		float Grey = dot( Result, Luma );
		float Gone = dot( LightMap - Result, Luma );
		TraceDebugColor = min( vec3(Grey * 0.8 + Gone * 3.0, Grey * 0.8, Grey * 0.8), vec3(1.0) );
		TraceDebugShown = true;
	}
	else if( Surf.Debug==DebugLights )
	{
		const vec3 Counts[5] = vec3[5]
		(
			vec3( 0.5, 0.5, 0.5 ),
			vec3( 0.2, 0.4, 1.0 ),
			vec3( 0.2, 0.9, 0.3 ),
			vec3( 1.0, 0.9, 0.2 ),
			vec3( 1.0, 0.2, 0.2 )
		);
		TraceDebugColor = Counts[Traced] * (0.4 + 0.6 * min(dot(LightMap, Luma), 1.0));
		TraceDebugShown = true;
	}
	return Result;
}

#define TRACE_SHADOWS
#include "SceneMain.glsl"
