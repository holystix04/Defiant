#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
//
// SceneTrace.frag: Scene.frag for a light map or a mesh drawn with
// ray-traced shadows (PLAN.md M78). The light map already has every light's
// full share. The four strongest of its lights at each pixel are worked out
// again, as UnLight.cpp lights a surface, a ray is traced to each, and the
// share of those that something stands in front of is taken off, down to
// nothing, less however much the light map falls short of what its lights
// add up to.
//
// A light whose light map has its shadow bits already holds the Bsp's
// shadows: where the Bsp stands in its way, the light map has none of it to
// take off, and elsewhere its ray tests only movers and meshes. A light
// without them (one that moves) shines through walls in the original, and
// its ray tests everything.
//
// A mesh's diffuse color is lit at its corners. Their vertices have the
// shares of its four strongest lights in that color, which the device works
// out as UnLight.cpp lights a mesh's point, and how far the color falls
// short of what all its lights add up to, less the lights hidden from the
// mesh's centre that aren't among the four, which come off whatever. Each
// pixel traces a ray to each of the four, against everything but the mesh
// itself, and takes off the shares of those blocked beyond that shortfall.
//
// A masked surface stops a ray only where its texture is opaque
// (TraceMask.glsl). The Bsp's masked surfaces are an instance apart from the
// rest of it, which only a ray to a light that moves tests: the light maps
// were made as if they weren't there, and lamps that stay put stand in
// masked fittings that would throw bars of shadow all round them.
//

#include "Scene.glsl"
#include "TraceMask.glsl"

layout(set=2, binding=0) uniform accelerationStructureEXT Scene;

// What an instance is, and the masks that leave a kind out of a ray
// (VulkanTrace.cpp has the same).
const uint MaskWorld		= 0x01u;
const uint MaskMover		= 0x02u;
const uint MaskMesh			= 0x04u;
const uint MaskWorldMasked	= 0x08u;
const uint MaskAll			= 0xffu;
const uint NoInstance	= 0xffffffffu;

// A light of the frame (VulkanTrace.cpp, FVulkanTraceLight).
struct FTraceLight
{
	vec4	Location;	// w: its radius.
	vec4	Color;		// What its palette scales the illumination by.
	vec4	Direction;	// Where a spotlight points; w: the sine of its cone's edge.
	uint	Effect;		// ELightEffect.
	uint	Ignore;		// Its own actor's instance, which doesn't shadow it.
	uint	Moves;		// It moves: the Bsp's masked surfaces shadow it.
	uint	Pad;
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
	FTraceFrame		Frame;		// The frame's tables.
	uint			Masked;		// It is masked: its rays start towards the light.
	uint			Light[];	// Each light's index in Lights, and Baked.
};
const uint Baked = 0x80000000u;

// The most lights a surface has (HardwareDrv.h, TRACE_SURFACE_LIGHTS).
const uint MaxSurfaceLights = 16u;

// A mesh being drawn (VulkanTrace.cpp, FVulkanTraceMesh).
layout(buffer_reference, std430, buffer_reference_align=16) readonly buffer FTraceMesh
{
	vec4			Origin;		// The eye.
	vec4			XAxis;		// The view's right; w: its centre's X on the frame.
	vec4			YAxis;		// Its down; w: the centre's Y.
	vec4			ZAxis;		// Ahead; w: 1/Proj.Z.
	vec4			Color[4];	// What each light's share scales, as the diffuse color has it.
	FTraceLights	Lights;
	uint			Ignore;		// The mesh's own instance, which doesn't shadow it.
	uint			NumLights;
	uint			Debug;		// ETraceDebug.
	uint			FrameLights;	// How many Lights has.
	FTraceFrame		Frame;		// The frame's tables.
	uint			Light[4];	// Each light's index in Lights.
};

// The most lights a mesh has (HardwareDrv.h, TRACE_ACTOR_LIGHTS).
const uint MaxActorLights = 4u;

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
// What a ray to a light tests, without shadow bits to leave the Bsp out:
// everything, but the Bsp's masked surfaces unless the light moves.
//
uint LightMask( FTraceLight L )
{
	return L.Moves!=0u ? MaskAll : MaskAll & ~MaskWorldMasked;
}

//
// Whether anything that Mask lets a ray see is between Start and Far along
// Dir, but the instances Ignore and Also, and the holes of masked surfaces.
//
bool Blocked( FTraceFrame Frame, vec3 Start, vec3 Dir, float Far, uint Mask, uint Ignore, uint Also )
{
	// Hits on masked triangles are looked at one by one; on the others too,
	// if some instances are to be passed over.
	bool Filter = Ignore!=NoInstance || Also!=NoInstance;
	uint Flags = gl_RayFlagsTerminateOnFirstHitEXT | (Filter ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsNoneEXT);
	rayQueryEXT Query;
	rayQueryInitializeEXT( Query, Scene, Flags, Mask, Start, 0.0, Dir, Far );
	while( rayQueryProceedEXT(Query) )
	{
		uint Hit = rayQueryGetIntersectionInstanceCustomIndexEXT( Query, false );
		if( Hit==Ignore || Hit==Also )
			continue;
		if
		(	HitStops
			(
				Frame,
				uint( rayQueryGetIntersectionInstanceIdEXT(Query, false) ),
				uint( rayQueryGetIntersectionGeometryIndexEXT(Query, false) ),
				uint( rayQueryGetIntersectionPrimitiveIndexEXT(Query, false) ),
				rayQueryGetIntersectionBarycentricsEXT( Query, false )
			) )
			rayQueryConfirmIntersectionEXT( Query );
	}
	return rayQueryGetIntersectionTypeEXT( Query, true )!=gl_RayQueryCommittedIntersectionNoneEXT;
}

//
// The pixel in the world, as a view with these axes sees it, and Z, its
// distance ahead: its depth is 1/W, and across the view it is as far from
// the centre as the projection put it.
//
vec3 PixelInWorld( vec4 Origin, vec4 XAxis, vec4 YAxis, vec4 ZAxis, out float Z )
{
	Z = 1.0 / gl_FragCoord.w;
	vec2 Across = (gl_FragCoord.xy - vec2(XAxis.w, YAxis.w)) * (Z * ZAxis.w);
	return Origin.xyz + Across.x * XAxis.xyz + Across.y * YAxis.xyz + Z * ZAxis.xyz;
}

//
// RTDEBUG's views: what was lit, Before, with what the shadows took off it
// in red, or how many lights were traced, from none (grey) to four (red).
//
void ShowTraceDebug( uint Debug, vec3 Before, vec3 After, int Traced )
{
	const vec3 Luma = vec3( 0.30, 0.59, 0.11 );
	if( Debug==DebugShadow )
	{
		float Grey = dot( After, Luma );
		float Gone = dot( Before - After, Luma );
		TraceDebugColor = min( vec3(Grey * 0.8 + Gone * 3.0, Grey * 0.8, Grey * 0.8), vec3(1.0) );
		TraceDebugShown = true;
	}
	else if( Debug==DebugLights )
	{
		const vec3 Counts[5] = vec3[5]
		(
			vec3( 0.5, 0.5, 0.5 ),
			vec3( 0.2, 0.4, 1.0 ),
			vec3( 0.2, 0.9, 0.3 ),
			vec3( 1.0, 0.9, 0.2 ),
			vec3( 1.0, 0.2, 0.2 )
		);
		TraceDebugColor = Counts[clamp(Traced, 0, 4)] * (0.4 + 0.6 * min(dot(Before, Luma), 1.0));
		TraceDebugShown = true;
	}
}

//
// The light map less what the shadows take off it, at this pixel.
//
vec3 Shadowed( vec3 LightMap )
{
	FTraceSurface Surf = FTraceSurface( C.TraceData );
	FTraceLights Lights = Surf.Lights;
	FTraceFrame Frame = Surf.Frame;

	// Every index is kept to what the record has: lavapipe runs the lanes
	// outside the triangle through the loops as well, with whatever they
	// read, and would read the lights far out of bounds.
	uint NumLights = min( Surf.NumLights, MaxSurfaceLights );
	uint LastLight = max( Surf.FrameLights, 1u ) - 1u;

	// The pixel in the world.
	float Z;
	vec3 P = PixelInWorld( Surf.Origin, Surf.XAxis, Surf.YAxis, Surf.ZAxis, Z );
	vec3 N = Surf.Normal.xyz;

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
	// light. What blocks it takes the light's share. A masked surface is a
	// sheet lit from both sides, as UnLight.cpp lights every surface: its
	// rays start a little way towards the light, so that it doesn't stand
	// in the way of a light behind it itself.
	float Off	= 0.5 + Z * (1.0/2048.0);
	vec3 Out	= dot( N, Surf.Origin.xyz - P )<0.0 ? -N : N;
	vec3 Taken	= vec3( 0.0 );
	int Traced	= 0;
	for( int k=0; k<4; k++ )
	{
		if( Power[k]<=0.0 )
			break;
		FTraceLight L	= Lights.Light[Which[k] & ~Baked];
		bool IsBaked	= (Which[k] & Baked)!=0u;
		vec3 Start		= P + Out * Off;
		vec3 FromP		= L.Location.xyz - P;
		if( Surf.Masked!=0u && dot(FromP, FromP)>1.0 )
			Start = P + FromP * (inversesqrt( dot(FromP, FromP) ) * Off);
		vec3 ToLight	= L.Location.xyz - Start;
		float Dist		= length( ToLight );
		if( Dist<=2.0 )
			continue;
		vec3 Dir	= ToLight / Dist;
		float Far	= Dist - 1.0;
		Traced++;
		if( IsBaked && Blocked( Frame, Start, Dir, Far, MaskWorld, NoInstance, NoInstance ) )
			Expected -= Strong[k];
		else if( Blocked( Frame, Start, Dir, Far, IsBaked ? MaskMover|MaskMesh : LightMask(L), L.Ignore, Surf.Ignore ) )
			Taken += Strong[k];
	}

	// Where the light map has less than its lights should give it, as where
	// they add up past what a channel holds (Merge stops each at 127), or
	// where something already shadows it that isn't known here, only what
	// is taken beyond that shortfall comes off.
	vec3 Short	= max( Expected - LightMap, vec3(0.0) );
	vec3 Result	= max( LightMap - max(Taken - Short, vec3(0.0)), vec3(0.0) );
	ShowTraceDebug( Surf.Debug, LightMap, Result, Traced );
	return Result;
}

//
// A mesh's diffuse color, Lit, less what the shadows take off it at this
// pixel: Shares are its four lights' shares in it, by their colors in the
// record, and Short how far it falls short of what all its lights add up to
// (less, when below nothing, what comes off whatever the rays find).
//
vec3 MeshShadowed( vec3 Lit, vec4 Shares, vec3 Short )
{
	FTraceMesh Mesh = FTraceMesh( C.TraceData );
	FTraceLights Lights = Mesh.Lights;
	FTraceFrame Frame = Mesh.Frame;
	uint NumLights = min( Mesh.NumLights, MaxActorLights );
	uint LastLight = max( Mesh.FrameLights, 1u ) - 1u;
	float Z;
	vec3 P = PixelInWorld( Mesh.Origin, Mesh.XAxis, Mesh.YAxis, Mesh.ZAxis, Z );

	// A ray to each, from a little way towards it (further further away,
	// where the depth is coarser) to just short of it, past everything but
	// the mesh itself and the light's own actor. The mesh's corners are
	// lit with it whole, so the mesh doesn't shadow itself.
	vec3 Taken	= vec3( 0.0 );
	int Traced	= 0;
	float Off	= 0.5 + Z * (1.0/2048.0);
	for( uint k=0u; k<NumLights; k++ )
	{
		float Share = Shares[k];
		if( !(Share>0.0) )
			continue;
		FTraceLight L	= Lights.Light[min( Mesh.Light[k], LastLight )];
		vec3 ToLight	= L.Location.xyz - P;
		float Dist		= length( ToLight );
		if( Dist<=Off+2.0 )
			continue;
		vec3 Dir = ToLight / Dist;
		Traced++;
		if( Blocked( Frame, P + Dir * Off, Dir, Dist - Off - 1.0, LightMask(L), L.Ignore, Mesh.Ignore ) )
			Taken += Share * Mesh.Color[k].rgb;
	}

	// Only what is taken beyond the shortfall comes off, as on a light map.
	vec3 Result = max( Lit - max(Taken - Short, vec3(0.0)), vec3(0.0) );
	ShowTraceDebug( Mesh.Debug, Lit, Result, Traced );
	return Result;
}

#define TRACE_SHADOWS
#include "SceneMain.glsl"
