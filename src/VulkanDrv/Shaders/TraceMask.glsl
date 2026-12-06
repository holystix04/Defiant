// What the shaders that trace share (PLAN.md M78): the frame's tables of
// instances and masks (VulkanTrace.cpp, FVulkanTraceFrame), and whether a
// ray's hit on a masked triangle (a grate, a fence) is on an opaque texel.
//
// Masked triangles are a geometry of their own in their bottom level, which
// isn't marked opaque, so every hit on one comes to the shader to keep or
// pass over. Each instance's entry in the frame's table, by its place in the
// top level, says which geometry that is and where its triangles' records
// are: each has its texture's mask, by its index in the frame's masks, and
// where its corners are on the texture. A mask has a bit a texel, set where
// the texel is drawn.
//
// The tables and the records always have at least one entry, and every
// index into them is kept to how many they have: lavapipe runs lanes
// outside the triangle with whatever they read.

layout(buffer_reference) buffer FTraceInstances;
layout(buffer_reference) buffer FTraceMasks;
layout(buffer_reference) buffer FMaskedTris;
layout(buffer_reference) buffer FMaskBits;

// The frame's tables.
layout(buffer_reference, std430, buffer_reference_align=8) readonly buffer FTraceFrame
{
	FTraceInstances	Instances;
	FTraceMasks		Masks;
	uint			NumInstances;
	uint			NumMasks;
};

// An instance's masked triangles, and which geometry of its bottom level
// they are (NoGeometry for none).
struct FTraceInstance
{
	FMaskedTris	Tris;
	uint		NumTris;
	uint		Geometry;
};
layout(buffer_reference, std430, buffer_reference_align=8) readonly buffer FTraceInstances
{
	FTraceInstance Instance[];
};
const uint NoGeometry = 0xffffffffu;

// A masked texture's mask, in rows of USize texels.
struct FTraceMask
{
	FMaskBits	Bits;
	uint		USize;
	uint		VSize;
};
layout(buffer_reference, std430, buffer_reference_align=8) readonly buffer FTraceMasks
{
	FTraceMask Mask[];
};
layout(buffer_reference, std430, buffer_reference_align=4) readonly buffer FMaskBits
{
	uint Word[];
};

// A masked triangle: its mask, and where its corners are on the texture,
// as fractions of it.
struct FMaskedTri
{
	uint	Mask;
	uint	Pad;
	vec2	UV0, UV1, UV2;
};
layout(buffer_reference, std430, buffer_reference_align=8) readonly buffer FMaskedTris
{
	FMaskedTri Tri[];
};

//
// Whether a ray's hit stops it: on Prim of Geometry, in the Instance-th
// instance of the top level, at Bary (the weights of its second and third
// corners). Only a masked triangle's hit can be passed over, where its
// texel is a hole, as the texture is drawn without filtering.
//
bool HitStops( FTraceFrame Frame, uint Instance, uint Geometry, uint Prim, vec2 Bary )
{
	FTraceInstance I = Frame.Instances.Instance[min( Instance, max(Frame.NumInstances, 1u) - 1u )];
	if( Geometry!=I.Geometry )
		return true;
	FMaskedTri T	= I.Tris.Tri[min( Prim, max(I.NumTris, 1u) - 1u )];
	FTraceMask M	= Frame.Masks.Mask[min( T.Mask, max(Frame.NumMasks, 1u) - 1u )];
	vec2 UV			= T.UV0 * (1.0 - Bary.x - Bary.y) + T.UV1 * Bary.x + T.UV2 * Bary.y;
	uvec2 Size		= max( uvec2(M.USize, M.VSize), uvec2(1u) );
	uvec2 Texel		= min( uvec2(fract(UV) * vec2(Size)), Size - 1u );
	uint Bit		= Texel.y * Size.x + Texel.x;
	return ((M.Bits.Word[Bit >> 5u] >> (Bit & 31u)) & 1u)!=0u;
}
