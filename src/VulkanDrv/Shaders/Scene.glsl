// What the scene shaders share: the constants of a draw (VulkanDrv.h,
// FSceneConstants, has the same layout).

// What the draw does (FSceneConstants::Flags).
const uint SCENE_Texture0			= 1u;	// Stage 0 samples its texture; else the diffuse color is all.
const uint SCENE_BlendDiffuseAlpha	= 2u;	// Stage 0 blends the texture over the diffuse color by its alpha.
const uint SCENE_Texture1			= 4u;	// Stage 1 multiplies by its texture.
const uint SCENE_Specular			= 8u;	// The specular color is added.
const uint SCENE_AlphaTest			= 16u;	// Alpha must be over a half to draw.
const uint SCENE_Fog				= 32u;	// Table fog.
const uint SCENE_Shadows			= 64u;	// Traced shadows come off the light map (SceneTrace.frag only).
const uint SCENE_MeshShadows		= 128u;	// Traced shadows come off a mesh's diffuse color (SceneTrace.frag only).
const uint SCENE_AO				= 256u;	// With either, traced ambient occlusion darkens it as well (SceneTrace.frag only).
const uint SCENE_SoftShadows		= 512u;	// With either, its lights are spheres, and their shadows soft (SceneTrace.frag only).
const uint SCENE_HalfLight0		= 1024u;	// Stage 0's texture is a light or fog map with half its light, to go past full (PLAN.md M82).
const uint SCENE_HalfLight1		= 2048u;	// Stage 1's is.
const uint SCENE_Overbright		= 4096u;	// The vertex's Over adds to the diffuse color (PLAN.md M82).
const uint SCENE_AlphaToCoverage	= 8192u;	// With SCENE_AlphaTest, the alpha is sharpened into coverage rather than tested (PLAN.md M87).

layout(push_constant) uniform SceneConstants
{
	vec4	FogColor;
	vec2	ScreenScale;	// 2 / the frame's width and height.
	float	FogEnd;
	float	FogScale;		// 1 / (end - start).
	uint	Flags;
	uint	Pad;
	uvec2	TraceData;		// With SCENE_Shadows or SCENE_MeshShadows, the address of the light map's or the mesh's record (SceneTrace.frag).
} C;
