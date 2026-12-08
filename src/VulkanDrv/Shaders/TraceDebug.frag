#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
//
// TraceDebug.frag: RTDEBUG BVH (PLAN.md M78). Each pixel's ray from the eye
// goes through the acceleration structures, and what it hits is drawn over
// the frame: the level's Bsp blue-grey, movers orange, meshes green. Each
// triangle is a shade lighter or darker than its neighbours, and its back
// darker still, so the triangles and the way they face can be told apart.
// Where the ray hits nothing, the frame shows. Masked triangles show only
// where their textures are opaque, as the shadow rays find them.
//
// Drawn over the frame with Present.vert's triangle, which covers it.
//

#include "TraceMask.glsl"

layout(set=0, binding=0) uniform accelerationStructureEXT Scene;

// A pixel centre at P on the frame looks along
// XAxis*(P.x-Center.x)*InvProjZ + YAxis*(P.y-Center.y)*InvProjZ + ZAxis
// (HardwareDrv.h, FTraceView).
layout(push_constant) uniform TraceDebugConstants
{
	vec4	Origin;
	vec4	XAxis;
	vec4	YAxis;
	vec4	ZAxis;
	vec2	Center;
	float	InvProjZ;
	float	Pad;
	FTraceFrame	Frame;	// The frame's tables.
} C;

layout(location=0) out vec4 OutColor;

// An instance's kind is in the top bits of its custom index
// (VulkanTrace.cpp): the Bsp, a mover, a mesh.
const uint KindShift = 20u;
const vec3 KindColors[3] = vec3[3]
(
	vec3( 0.45, 0.55, 0.75 ),
	vec3( 1.00, 0.55, 0.15 ),
	vec3( 0.25, 0.95, 0.35 )
);

// The eye's near clipping distance, as Render's.
const float NearClip = 1.0;

// A number from 0 to 1 that changes with every bit of X.
float Hash( uint X )
{
	X ^= X >> 16;
	X *= 0x7feb352du;
	X ^= X >> 15;
	X *= 0x846ca68bu;
	X ^= X >> 16;
	return float(X & 0xffffu) / 65535.0;
}

void main()
{
	vec2 P = (gl_FragCoord.xy - C.Center) * C.InvProjZ;
	vec3 Dir = normalize( P.x * C.XAxis.xyz + P.y * C.YAxis.xyz + C.ZAxis.xyz );

	rayQueryEXT Query;
	rayQueryInitializeEXT( Query, Scene, gl_RayFlagsNoneEXT, 0xff, C.Origin.xyz, NearClip, Dir, 1.0e6 );
	while( rayQueryProceedEXT(Query) )
	{
		if
		(	HitStops
			(
				C.Frame,
				uint( rayQueryGetIntersectionInstanceIdEXT(Query, false) ),
				uint( rayQueryGetIntersectionGeometryIndexEXT(Query, false) ),
				uint( rayQueryGetIntersectionPrimitiveIndexEXT(Query, false) ),
				rayQueryGetIntersectionBarycentricsEXT( Query, false )
			) )
			rayQueryConfirmIntersectionEXT( Query );
	}

	// What was hit is asked only where something was: a discarded pixel
	// goes on as a helper (glslang's discard demotes it), and lavapipe reads
	// a miss's instance from nowhere.
	if( rayQueryGetIntersectionTypeEXT(Query, true)==gl_RayQueryCommittedIntersectionNoneEXT )
	{
		discard;
	}
	else
	{
		uint Kind		= min( rayQueryGetIntersectionInstanceCustomIndexEXT(Query, true) >> KindShift, 2u );
		uint Instance	= uint( rayQueryGetIntersectionInstanceIdEXT(Query, true) );
		uint Triangle	= uint( rayQueryGetIntersectionPrimitiveIndexEXT(Query, true) );
		float Shade		= 0.7 + 0.3 * Hash( Triangle * 7919u + Instance * 104729u );
		if( !rayQueryGetIntersectionFrontFaceEXT(Query, true) )
			Shade *= 0.6;
		OutColor = vec4( KindColors[Kind] * Shade, 0.75 );
	}
}
