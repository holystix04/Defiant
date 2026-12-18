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
// Every light effect UnLight.cpp's spatial functions have is worked out
// here, the animated ones (Searchlight, Rotor, Disco, the waves and the
// like, PLAN.md M81) at the level's time, which the device gives each light
// as a phase. Those that flicker at random texel by texel (TorchWaver,
// FireWaver, WateryShimmer) are taken at their average.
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
// With bounce light (PLAN.md M80), some of what the shadows take comes back:
// up to what the zone's surfaces reflect on average, which the device works
// out once a level, and no more than was taken, so nothing is brighter than
// the original drew it.
//
// With soft shadows (PLAN.md M79), a light is a small sphere rather than a
// point: each pixel traces a few rays to points spread over it, and takes
// off the share of the light that the blocked ones stand for. With ambient
// occlusion, a few rays over the hemisphere the pixel faces find what is
// near it, and the light it has is darkened by how much they hide. The
// rays are spread differently from pixel to pixel, but the same from frame
// to frame, and each 2x2 block of pixels shares what its four found.
//
// A masked surface stops a ray only where its texture is opaque
// (TraceMask.glsl). The Bsp's masked surfaces are an instance apart from the
// rest of it, which only a ray to a light that moves tests: the light maps
// were made as if they weren't there, and lamps that stay put stand in
// masked fittings that would throw bars of shadow all round them.
//
// A ray that can't change the pixel isn't traced (PLAN.md M91):
//   - nothing is traced where the light map, or the mesh, is black, since
//     nothing comes off nothing and nothing darkens it; with soft shadows
//     or ambient occlusion, whose pixels share their rays across each 2x2
//     block, where the whole block is;
//   - the device marks the lights of a light map that no mover or mesh can
//     stand in the way of this frame (Clear), and their rays against those
//     aren't traced; a light map whose lights are all like that traces
//     none (Traced);
//   - whether the Bsp stands in the way of a light with shadow bits only
//     says how much light the map should have, which only counts where
//     something is taken off it: that ray is traced once a mover or a mesh
//     is found in the light's way, or in another light's.
//
// Which of such a light's two rays goes first changes what is traced, not
// what is drawn. The other order is there to be measured (RTMODE's
// WALLFIRST, PLAN.md M93): a ray that is stopped is over sooner than one
// that reaches its light, and one stopped by the Bsp spares the rays
// against movers and meshes, all of a soft shadow's. With it, where the
// light map has less than half of what the light alone would give it, so
// that the Bsp most likely hides the light, the Bsp's ray goes first.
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
	float	Phase;		// Where its animated effect is at the moment (UnLight.cpp, TracePhase).
	vec4	RoomLo;		// With soft shadows, how far its sphere reaches towards -X, -Y and -Z; w: its radius.
	vec4	RoomHi;		// And towards +X, +Y and +Z.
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
	vec4			Bounce;		// The most bounce light gives back where the shadows take light off (PLAN.md M80).
	FTraceLights	Lights;
	uint			Ignore;		// The mover it is part of, which doesn't shadow it.
	uint			NumLights;
	uint			Debug;		// ETraceDebug.
	uint			FrameLights;	// How many Lights has.
	FTraceFrame		Frame;		// The frame's tables.
	uint			Masked;		// It is masked: its rays start towards the light.
	uint			Traced;		// How many of its lights a ray could take from it: with none, nothing is traced.
	uint			Light[];	// Each light's index in Lights, with Baked and Clear.
};
const uint Baked		= 0x80000000u;	// The light map has the Bsp's shadows in this light.
const uint Clear		= 0x40000000u;	// A Baked light that no mover or mesh can stand in the way of, anywhere on the surface, this frame.
const uint LightIndex	= 0x3fffffffu;

// The most lights a surface has (HardwareDrv.h, TRACE_SURFACE_LIGHTS).
const uint MaxSurfaceLights = 16u;

// A mesh being drawn (VulkanTrace.cpp, FVulkanTraceMesh).
layout(buffer_reference, std430, buffer_reference_align=16) readonly buffer FTraceMesh
{
	vec4			Origin;		// The eye.
	vec4			XAxis;		// The view's right; w: its centre's X on the frame.
	vec4			YAxis;		// Its down; w: the centre's Y.
	vec4			ZAxis;		// Ahead; w: 1/Proj.Z.
	vec4			Color[4];	// What each light's share scales, as the diffuse color has it; w: 1 if the original didn't light the mesh with it.
	vec4			Bounce;		// The same, in the diffuse color.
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
const uint DebugAO		= 4u;
const uint DebugRays	= 5u;

// With the view: every ray is traced, those that can't change the pixel
// too (RTMODE's EVERYRAY, PLAN.md M92), as before M91.
const uint DebugView	 = 0xffu;
const uint DebugEveryRay = 0x100u;

// For measuring (RTMODE, PLAN.md M93): a light's ray against the Bsp
// before its ray against movers and meshes, where the light map says the
// Bsp most likely hides the light; and no ray traced at all, each
// answering that nothing was in its way, which leaves what the shader
// costs without them.
const uint DebugWallFirst	= 0x200u;
const uint DebugNoRays		= 0x400u;
const float RaysStep	= 4.0;	// How much brighter, in 255, each ray makes RTDEBUG RAYS' pixel.

// Soft shadows and ambient occlusion (PLAN.md M79).
const uint	SoftSamples	= 4u;		// Rays a pixel traces to each light's sphere.
const uint	AOSamples	= 8u;		// Rays a pixel traces over its hemisphere.
const float	AORadius	= 96.0;		// How near, in the world, what hides the hemisphere counts.
const float	AOStrength	= 1.0;		// How much of the light a hemisphere hidden all round takes.
const float	GoldenAngle	= 2.39996323;
const float	TwoPi		= 6.28318531;

// The light effects with a shape of their own (ELightEffect), animated or
// not.
const uint LE_Searchlight	= 4u;
const uint LE_SlowWave		= 5u;
const uint LE_FastWave		= 6u;
const uint LE_StaticSpot	= 8u;
const uint LE_Shock			= 9u;
const uint LE_Disco			= 10u;
const uint LE_Spotlight		= 12u;
const uint LE_NonIncidence	= 13u;
const uint LE_Shell			= 14u;
const uint LE_Interference	= 16u;
const uint LE_Cylinder		= 17u;
const uint LE_Rotor			= 18u;
const float Pi				= 3.14159265;

// What RTDEBUG shows in place of the pixel, if anything.
bool TraceDebugShown = false;
vec3 TraceDebugColor = vec3( 0.0 );

// How many rays the pixel has traced, for RTDEBUG RAYS.
int TraceRays = 0;

// DebugNoRays, for Blocked and Nearest.
bool TraceNoRays = false;

//
// UnLight.cpp's sine and cosine tables (FGlobalMath), by their index: 65536
// to a turn.
//
float SinTab( float i )
{
	return sin( i * (TwoPi/65536.0) );
}
float CosTab( float i )
{
	return cos( i * (TwoPi/65536.0) );
}

//
// The remainder of X over Y as C's fmod has it, with X's sign.
//
float CMod( float X, float Y )
{
	return X - Y * trunc( X / Y );
}

//
// How much an animated effect scales a light's illumination at V from it,
// as UnLight.cpp's spatial functions do at the level's time, which Phase
// has as each counts it (TracePhase).
//
float Animated( uint Effect, vec3 V, float SizeSq, float Phase )
{
	// Most lights have none, and need no angles.
	if
	(	Effect!=LE_Searchlight
	&&	Effect!=LE_Rotor
	&&	Effect!=LE_SlowWave
	&&	Effect!=LE_FastWave
	&&	Effect!=LE_Shock
	&&	Effect!=LE_Disco
	&&	Effect!=LE_Interference )
		return 1.0;
	float FlatSq = V.x*V.x + V.y*V.y;

	// UnLight.cpp's appAtan2(X, Y); nothing at the light's own place.
	float Yaw	= FlatSq>0.0 ? atan( V.x, V.y ) : 0.0;
	float Pitch	= SizeSq>0.0 ? atan( sqrt(FlatSq), V.z ) : 0.0;
	if( Effect==LE_Searchlight )
	{
		// A beam that yaws round, dark beneath the light.
		float Angle = CMod( 4.0*Yaw + Phase, 8.0*Pi );
		if( !(Angle>=Pi && Angle<=3.0*Pi) )
			return 0.0;
		float Scale = 0.5 + 0.5*cos( Angle );
		float D		= 0.00006 * FlatSq;
		return D<1.0 ? Scale * D : Scale;
	}
	if( Effect==LE_Rotor )
	{
		float Scale = 0.5 + 0.5*cos( 6.0*Yaw + Phase );
		float D		= 0.0001 * FlatSq;
		return D<1.0 ? 1.0 - D + Scale*D : Scale;
	}
	if( Effect==LE_SlowWave || Effect==LE_FastWave )
	{
		float Dist = floor( sqrt(SizeSq) );
		float Wave = Effect==LE_SlowWave ? 1024.0 * Dist : 2048.0 * floor( Dist/4.0 );
		return 0.7 + 0.3*SinTab( Wave - Phase );
	}
	if( Effect==LE_Shock )
	{
		float Dist = floor( 8.0*sqrt(SizeSq) );
		return
			(0.9 + 0.1*SinTab( 32.0*Dist - Phase ))
		*	(0.9 + 0.1*CosTab( 16.0*Dist + Phase ))
		*	(0.9 + 0.1*SinTab( 16.0*floor(Dist/2.0) - Phase ));
	}
	if( Effect==LE_Disco )
	{
		// Spots that turn: dark where both waves are, and beneath the light.
		float Scale1 = 0.5 + 0.5*cos( 11.0*Yaw + Phase );
		float Scale2 = 0.5 + 0.5*cos( 11.0*Pitch + Phase );
		float Scale	 = Scale1 + Scale2 - Scale1*Scale2;
		float D		 = 0.00005 * FlatSq;
		return 1.0 - (D<1.0 ? Scale * D : Scale);
	}
	if( Effect==LE_Interference )
		return 0.5 + 0.5*cos( 11.0*Pitch + Phase );
	return 1.0;
}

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
	return Src * Falloff * Diffuse * Animated( L.Effect, V, SizeSq, L.Phase );
}

//
// A light's share of a light map at P: its illumination, a byte, through
// its palette, whose entries stop at 127, as the texture has it (its 7 bits
// doubled). Past the original's ceiling (PLAN.md M82), they stop at 255.
//
vec3 Share( FTraceLight L, vec3 P, vec3 N, bool IsBaked )
{
	float Index = min( Illumination(L, P, N, IsBaked ? 254.0 : 127.0), 255.0 );
	float Top	= (C.Flags & (SCENE_HalfLight0|SCENE_HalfLight1))!=0u ? 255.0 : 127.0;
	return min( Index * L.Color.rgb, vec3(Top) ) * (2.0/255.0);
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
	if( TraceNoRays )
		return false;
	bool Filter = Ignore!=NoInstance || Also!=NoInstance;
	uint Flags = gl_RayFlagsTerminateOnFirstHitEXT | (Filter ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsNoneEXT);
	rayQueryEXT Query;
	rayQueryInitializeEXT( Query, Scene, Flags, Mask, Start, 0.0, Dir, Far );
	TraceRays++;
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
// How far along Dir, up to Far, the nearest thing is that any ray sees, but
// the instance Ignore, past the holes of masked surfaces; Far if nothing is.
//
float Nearest( FTraceFrame Frame, vec3 Start, vec3 Dir, float Far, uint Ignore )
{
	if( TraceNoRays )
		return Far;
	uint Flags = Ignore!=NoInstance ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsNoneEXT;
	rayQueryEXT Query;
	rayQueryInitializeEXT( Query, Scene, Flags, MaskAll, Start, 0.0, Dir, Far );
	TraceRays++;
	while( rayQueryProceedEXT(Query) )
	{
		if( rayQueryGetIntersectionInstanceCustomIndexEXT(Query, false)==Ignore )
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
	if( rayQueryGetIntersectionTypeEXT(Query, true)==gl_RayQueryCommittedIntersectionNoneEXT )
		return Far;
	return rayQueryGetIntersectionTEXT( Query, true );
}

//
// A number from 0 to 1 that changes from pixel to pixel in a pattern with
// little of the same number together (interleaved gradient noise), and not
// from frame to frame. Each Salt gives another.
//
float PixelNoise( float Salt )
{
	vec2 Pixel = floor( gl_FragCoord.xy ) + Salt * 5.588238;
	return fract( 52.9829189 * fract(dot(Pixel, vec2(0.06711056, 0.00583715))) );
}

//
// Two directions across N, square to it and to each other.
//
void Across( vec3 N, out vec3 U, out vec3 V )
{
	vec3 Up = abs( N.z )<0.9 ? vec3( 0.0, 0.0, 1.0 ) : vec3( 1.0, 0.0, 0.0 );
	U = normalize( cross(Up, N) );
	V = cross( N, U );
}

//
// The mean of Value over the pixel's 2x2 block, which every pixel of the
// block must ask for together: the difference across the block, halved,
// takes each pixel to the mean of itself and its neighbour, first along X,
// then along Y.
//
vec3 QuadMean( vec3 Value )
{
	vec3 DX	 = dFdxFine( Value ) * 0.5;
	vec3 Row = (int( gl_FragCoord.x ) & 1)==0 ? Value + DX : Value - DX;
	vec3 DY	 = dFdyFine( Row ) * 0.5;
	return (int( gl_FragCoord.y ) & 1)==0 ? Row + DY : Row - DY;
}

//
// Whether Here holds at any pixel of the pixel's 2x2 block, which every
// pixel of the block must ask together, as for QuadMean: the mean of ones
// and noughts is exact, so all four get the same answer.
//
bool QuadAny( bool Here )
{
	return QuadMean( vec3(Here ? 1.0 : 0.0) ).x>0.0;
}

//
// Whether the pixel, lit with Light before any shadow, needs rays at all.
// It doesn't where it is black: nothing comes off nothing, and nothing
// darkens it. Where pixels share their rays across each 2x2 block (soft
// shadows, ambient occlusion), a black pixel still traces for the others,
// unless the whole block is black. RTDEBUG's view of the occlusion shows
// it everywhere.
//
bool NeedsRays( vec3 Light, uint Debug )
{
	bool Lit = any(greaterThan( Light, vec3(0.0) ));
	if( (C.Flags & (SCENE_AO|SCENE_SoftShadows))!=0u )
		Lit = QuadAny( Lit );
	return Lit || (Debug & DebugView)==DebugAO || (Debug & DebugEveryRay)!=0u;
}

//
// How much of light L's sphere something hides from P, from 0 to 1. Its
// SoftSamples points are spread over the disc across the way from P to it,
// turned by Turn (0 to 1), and each kept to its room. The rays start Off
// from P: out of the surface, along Out, or, Towards, towards each point.
//
float SoftBlocked( FTraceFrame Frame, vec3 P, vec3 Out, float Off, bool Towards, FTraceLight L, uint Mask, uint Also, float Turn )
{
	vec3 Axis = L.Location.xyz - P;
	if( !(dot(Axis, Axis)>1.0) )
		return 0.0;
	vec3 U, V;
	Across( normalize(Axis), U, V );
	float Hidden = 0.0;
	for( uint i=0u; i<SoftSamples; i++ )
	{
		float R		= L.RoomLo.w * sqrt( (float(i) + 0.5) / float(SoftSamples) );
		float A		= float(i) * GoldenAngle + Turn * TwoPi;
		vec3 Offset	= (U * cos(A) + V * sin(A)) * R;
		vec3 Target	= L.Location.xyz + clamp( Offset, -L.RoomLo.xyz, L.RoomHi.xyz );
		vec3 FromP	= Target - P;
		vec3 Start	= P + Out * Off;
		if( Towards && dot(FromP, FromP)>1.0 )
			Start = P + FromP * (inversesqrt( dot(FromP, FromP) ) * Off);
		vec3 ToLight = Target - Start;
		float Dist	 = length( ToLight );
		if( Dist<=2.0 )
			continue;
		if( Blocked(Frame, Start, ToLight / Dist, Dist - 1.0, Mask, L.Ignore, Also) )
			Hidden += 1.0;
	}
	return Hidden / float( SoftSamples );
}

//
// How much of the hemisphere over P, facing N, what is within AORadius
// hides, from 0 to 1, the nearer the more: AOSamples rays, spread as the
// cosine of their angle from N goes (a disc's points, lifted onto the
// hemisphere), turned from pixel to pixel. Everything stops them but the
// instance Ignore: a mesh's own triangles are too few and too flat to hide
// the hemisphere where they meet as a finer surface would, and would only
// mark out their seams.
//
float Occlusion( FTraceFrame Frame, vec3 P, vec3 N, float Off, uint Ignore )
{
	vec3 U, V;
	Across( N, U, V );
	float Turn	= PixelNoise( 7.0 ) * TwoPi;
	vec3 Start	= P + N * Off;
	float Hidden = 0.0;
	for( uint i=0u; i<AOSamples; i++ )
	{
		float R2 = (float(i) + 0.5) / float( AOSamples );
		float R	 = sqrt( R2 );
		float A	 = float(i) * GoldenAngle + Turn;
		vec3 Dir = U * (R * cos(A)) + V * (R * sin(A)) + N * sqrt( 1.0 - R2 );
		Hidden	+= 1.0 - Nearest( Frame, Start, Dir, AORadius, Ignore ) / AORadius;
	}
	return Hidden / float( AOSamples );
}

//
// What the light at a pixel is scaled by for the ambient occlusion, from
// the pixel's own and its 2x2 block's: 1 where nothing is near. Without
// Rays, the block is black and nothing is traced for it (NeedsRays).
//
float AOScale( FTraceFrame Frame, vec3 P, vec3 N, float Off, uint Ignore, uint Debug, bool Rays )
{
	float Hidden = QuadMean( vec3(Rays ? Occlusion( Frame, P, N, Off, Ignore ) : 0.0) ).x;
	float Scale	 = 1.0 - AOStrength * clamp( Hidden, 0.0, 1.0 );
	if( (Debug & DebugView)==DebugAO )
	{
		TraceDebugColor = vec3( Scale );
		TraceDebugShown = true;
	}
	return Scale;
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
// in red, or how many lights were traced, from none (grey) to four (red),
// or how many rays, from none (black), each a step of grey (RaysStep in
// 255) brighter.
//
void ShowTraceDebug( uint Debug, vec3 Before, vec3 After, int Traced )
{
	Debug &= DebugView;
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
	else if( Debug==DebugRays )
	{
		TraceDebugColor = vec3( float(TraceRays) * (RaysStep/255.0) );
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
	// have put in the light map. Of each of the four: whether the Bsp hides
	// it, so that the light map has none of it, and whether that hasn't
	// been asked yet, with the ray that asks.
	vec3 Expected = vec3( 0.0 );
	vec3 Taken	= vec3( 0.0 );
	vec3 Strong[4];
	uint Which[4];
	float Power[4];
	bool Walled[4];
	bool Unasked[4];
	vec3 WallStart[4];
	vec3 WallDir[4];
	float WallFar[4];
	for( int k=0; k<4; k++ )
	{
		Strong[k]	 = vec3( 0.0 );
		Which[k]	 = 0u;
		Power[k]	 = 0.0;
		Walled[k]	 = false;
		Unasked[k]	 = false;
		WallStart[k] = vec3( 0.0 );
		WallDir[k]	 = vec3( 0.0, 0.0, 1.0 );
		WallFar[k]	 = 0.0;
	}

	// The rays start just off the surface on the eye's side (further off
	// further away, where the depth is coarser).
	float Off	= 0.5 + Z * (1.0/2048.0);
	vec3 Out	= dot( N, Surf.Origin.xyz - P )<0.0 ? -N : N;
	int Traced	= 0;
	bool Soft	= (C.Flags & SCENE_SoftShadows)!=0u;
	bool EveryRay = (Surf.Debug & DebugEveryRay)!=0u;
	bool Guess = (Surf.Debug & DebugWallFirst)!=0u;
	TraceNoRays = (Surf.Debug & DebugNoRays)!=0u;

	// Nothing is traced where no ray could change the pixel: on a light map
	// none of whose lights can lose anything this frame, and where it is
	// black.
	bool Rays = NeedsRays( LightMap, Surf.Debug );
	if( Surf.Traced!=0u && Rays )
	{
		for( uint i=0u; i<NumLights; i++ )
		{
			uint Entry	= (Surf.Light[i] & ~LightIndex) | min( Surf.Light[i] & LightIndex, LastLight );
			vec3 Light	= Share( Lights.Light[Entry & LightIndex], P, N, (Entry & Baked)!=0u );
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

		// A ray to each, to just short of the light. What blocks it takes
		// the light's share. A masked surface is a sheet lit from both
		// sides, as UnLight.cpp lights every surface: its rays start a
		// little way towards the light, so that it doesn't stand in the way
		// of a light behind it itself.
		for( int k=0; k<4; k++ )
		{
			if( Power[k]<=0.0 )
				break;
			FTraceLight L	= Lights.Light[Which[k] & LightIndex];
			bool IsBaked	= (Which[k] & Baked)!=0u;
			bool IsClear	= (Which[k] & (Baked|Clear))==(Baked|Clear);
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

			// The Bsp's ray first, and the others where it doesn't hide the
			// light: with every ray traced, as before M91; and, if asked
			// to guess, where the light map has too little for the light to
			// be in it, which is where the Bsp most likely hides it.
			bool WallFirst = IsBaked &&
			(	EveryRay
			||	(!IsClear && Guess && any(lessThan( LightMap * 2.0, Strong[k] ))) );
			if( WallFirst )
			{
				Traced++;
				if( Blocked( Frame, Start, Dir, Far, MaskWorld, NoInstance, NoInstance ) )
				{
					Walled[k] = true;
					continue;
				}
			}

			// How much of it something hides: a mover or a mesh, if the
			// light map has the Bsp's shadows in this light, and else
			// anything. Nothing does where the device found nothing that
			// could.
			float Hidden = 0.0;
			if( !IsClear )
			{
				uint Mask = IsBaked ? MaskMover|MaskMesh : LightMask( L );
				if( !WallFirst )
					Traced++;
				if( Soft )
					Hidden = SoftBlocked( Frame, P, Out, Off, Surf.Masked!=0u, L, Mask, Surf.Ignore, PixelNoise(float(k)) );
				else if( Blocked( Frame, Start, Dir, Far, Mask, L.Ignore, Surf.Ignore ) )
					Hidden = 1.0;
			}

			// Whether the light map has the light at all goes by its centre,
			// as the shadow bits were made. Where it hasn't, nothing of it
			// is taken; and where nothing is hidden, that only matters if
			// another light is taken from, which is known later. (After
			// the Bsp's ray first, it is known already: it has the light.)
			if( IsBaked && !WallFirst )
			{
				WallStart[k]	= Start;
				WallDir[k]		= Dir;
				WallFar[k]		= Far;
				if( !(Hidden>0.0) )
					Unasked[k] = true;
				else if( Blocked( Frame, Start, Dir, Far, MaskWorld, NoInstance, NoInstance ) )
				{
					Walled[k] = true;
					continue;
				}
			}
			if( Soft )
				Taken += Strong[k] * Hidden;
			else if( Hidden>0.0 )
				Taken += Strong[k];
		}
	}
	if( Soft )
		Taken = QuadMean( Taken );

	// What the light map should have counts only where something is taken:
	// there, the lights that the Bsp hides, which it hasn't, are found and
	// left out of it.
	if( any(greaterThan( Taken, vec3(0.0) )) )
	{
		for( int k=0; k<4; k++ )
			if( Unasked[k] && Blocked( Frame, WallStart[k], WallDir[k], WallFar[k], MaskWorld, NoInstance, NoInstance ) )
				Walled[k] = true;
	}
	for( int k=0; k<4; k++ )
		if( Walled[k] )
			Expected -= Strong[k];

	// Where the light map has less than its lights should give it, as where
	// they add up past what a channel holds (Merge stops each at 127, or at
	// 255 past the original's ceiling), or
	// where something already shadows it that isn't known here, only what
	// is taken beyond that shortfall comes off.
	vec3 Short	= max( Expected - LightMap, vec3(0.0) );
	vec3 Result	= max( LightMap - max(Taken - Short, vec3(0.0)), vec3(0.0) );

	// Bounce light gives back some of what was taken, as much as the room's
	// surfaces reflect, but never more than was taken.
	Result += min( LightMap - Result, Surf.Bounce.rgb );
	if( (C.Flags & SCENE_AO)!=0u )
		Result *= AOScale( Frame, P, Out, Off, NoInstance, Surf.Debug, Rays );
	ShowTraceDebug( Surf.Debug, LightMap, Result, Traced );
	return Result;
}

//
// A mesh's diffuse color, Lit, less what the shadows take off it at this
// pixel: Shares are its four lights' shares in it, by their colors in the
// record, and Short how far it falls short of what all its lights add up to
// (less, when below nothing, what comes off whatever the rays find), and in
// w what comes off whatever, at most, in any of red, green and blue.
//
vec3 MeshShadowed( vec3 Lit, vec4 Shares, vec4 ShortGone )
{
	vec3 Short = ShortGone.rgb;
	FTraceMesh Mesh = FTraceMesh( C.TraceData );
	FTraceLights Lights = Mesh.Lights;
	FTraceFrame Frame = Mesh.Frame;
	uint NumLights = min( Mesh.NumLights, MaxActorLights );
	uint LastLight = max( Mesh.FrameLights, 1u ) - 1u;
	TraceNoRays = (Mesh.Debug & DebugNoRays)!=0u;
	float Z;
	vec3 P = PixelInWorld( Mesh.Origin, Mesh.XAxis, Mesh.YAxis, Mesh.ZAxis, Z );

	// The triangle's plane, facing the eye, from how P changes across the
	// pixel's block, for the ambient occlusion.
	vec3 N = vec3( 0.0, 0.0, 1.0 );
	if( (C.Flags & SCENE_AO)!=0u )
	{
		vec3 Normal = cross( dFdxFine(P), dFdyFine(P) );
		if( dot(Normal, Normal)>0.0 )
			N = normalize( Normal );
		if( dot(N, Mesh.Origin.xyz - P)<0.0 )
			N = -N;
	}

	// A ray to each, from a little way towards it (further further away,
	// where the depth is coarser) to just short of it, past everything but
	// the mesh itself and the light's own actor. The mesh's corners are
	// lit with it whole, so the mesh doesn't shadow itself.
	vec3 Taken	= vec3( 0.0 );
	vec3 Seen	= vec3( 0.0 );	// What is taken of the lights the original lit the mesh with.
	int Traced	= 0;
	float Off	= 0.5 + Z * (1.0/2048.0);
	bool Soft	= (C.Flags & SCENE_SoftShadows)!=0u;

	// Nothing is traced where the mesh is black.
	bool Rays = NeedsRays( Lit, Mesh.Debug );
	if( !Rays )
		NumLights = 0u;
	for( uint k=0u; k<NumLights; k++ )
	{
		float Share = Shares[k];
		vec3 Before = Taken;
		if( !(Share>0.0) )
			continue;
		FTraceLight L	= Lights.Light[min( Mesh.Light[k], LastLight )];
		vec3 ToLight	= L.Location.xyz - P;
		float Dist		= length( ToLight );
		if( Dist<=Off+2.0 )
			continue;
		vec3 Dir = ToLight / Dist;
		Traced++;
		if( Soft )
			Taken += Share * Mesh.Color[k].rgb * SoftBlocked( Frame, P, vec3(0.0), Off, true, L, LightMask(L), Mesh.Ignore, PixelNoise(float(k)) );
		else if( Blocked( Frame, P + Dir * Off, Dir, Dist - Off - 1.0, LightMask(L), L.Ignore, Mesh.Ignore ) )
			Taken += Share * Mesh.Color[k].rgb;
		if( !(Mesh.Color[k].w>0.5) )
			Seen += Taken - Before;
	}
	if( Soft )
	{
		Taken = QuadMean( Taken );
		Seen = QuadMean( Seen );
	}

	// Only what is taken beyond the shortfall comes off, as on a light map.
	vec3 Result = max( Lit - max(Taken - Short, vec3(0.0)), vec3(0.0) );

	// Bounce light gives back only light the original had: what was taken of
	// the lights it lit the mesh with, beyond how far the color fell short of
	// them (which the lights that come off whatever, at most, keeps from
	// being too little).
	vec3 Shortfall = max( Short + ShortGone.w, vec3(0.0) );
	vec3 Had = clamp( Seen - Shortfall, vec3(0.0), Lit - Result );
	Result += min( Had, Mesh.Bounce.rgb );
	if( (C.Flags & SCENE_AO)!=0u )
		Result *= AOScale( Frame, P, N, Off, Mesh.Ignore, Mesh.Debug, Rays );
	ShowTraceDebug( Mesh.Debug, Lit, Result, Traced );
	return Result;
}

#define TRACE_SHADOWS
#include "SceneMain.glsl"
