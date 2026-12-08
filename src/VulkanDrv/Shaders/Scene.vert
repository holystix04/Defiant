#version 450
//
// Scene.vert: the device's vertices are Direct3D 7's transformed and lit
// ones (D3DFVF_XYZRHW): a position on the screen, a depth and 1/W.
//

#extension GL_GOOGLE_include_directive : require
#include "Scene.glsl"

layout(location=0) in vec4 InPosition;	// Screen X and Y, Z (0 to 1), 1/W.
layout(location=1) in vec4 InTexCoord;	// Stage 0's U and V, then stage 1's.
layout(location=2) in vec4 InDiffuse;
layout(location=3) in vec4 InSpecular;
layout(location=4) in vec4 InTraceShares;	// A mesh's traced shadows (SceneTrace.frag).
layout(location=5) in vec4 InTraceShort;
layout(location=6) in vec4 InOver;			// Light past full, with SCENE_Overbright.

layout(location=0) out vec4 TexCoord;
layout(location=1) out vec4 Diffuse;
layout(location=2) out vec4 Specular;
layout(location=3) out float FogCoord;
layout(location=4) out vec4 TraceShares;
layout(location=5) out vec4 TraceShort;
layout(location=6) out vec4 Over;

void main()
{
	// From the screen to clip space, with W back for perspective-correct
	// interpolation. The viewport has the half-pixel offset that puts
	// Direct3D's pixel centers, at whole coordinates, on Vulkan's.
	vec4 Position = vec4( InPosition.xy * C.ScreenScale - 1.0, InPosition.z, 1.0 );
	gl_Position = InPosition.w!=0.0 ? Position / InPosition.w : Position;
	TexCoord = InTexCoord;
	Diffuse  = InDiffuse;
	Specular = InSpecular;
	TraceShares = InTraceShares;
	TraceShort  = InTraceShort;
	Over		= InOver;

	// Table fog goes by the vertex's Z, as the Direct3D 7 device the
	// screenshot references come from computed it.
	FogCoord = InPosition.z;
}
