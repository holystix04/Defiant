#version 450
//
// Scene.frag: Direct3D 7's texture stages, as the device sets them up.
//

#extension GL_GOOGLE_include_directive : require
#include "Scene.glsl"

layout(set=0, binding=0) uniform sampler2D Texture0;
layout(set=1, binding=0) uniform sampler2D Texture1;

layout(location=0) in vec4 TexCoord;
layout(location=1) in vec4 Diffuse;
layout(location=2) in vec4 Specular;
layout(location=3) in float FogCoord;

layout(location=0) out vec4 OutColor;

void main()
{
	// Stage 0: the texture times the diffuse color (MODULATE), or blended
	// over it by the diffuse alpha (BLENDDIFFUSEALPHA), or no texture.
	vec4 Color = Diffuse;
	if( (C.Flags & SCENE_Texture0)!=0u )
	{
		vec4 Texel = texture( Texture0, TexCoord.xy );
		if( (C.Flags & SCENE_BlendDiffuseAlpha)!=0u )
			Color = vec4( mix(Diffuse.rgb, Texel.rgb, Diffuse.a), Texel.a * Diffuse.a );
		else
			Color = Texel * Diffuse;

		// Stage 1: times the second texture; the alpha stays.
		if( (C.Flags & SCENE_Texture1)!=0u )
			Color.rgb *= texture( Texture1, TexCoord.zw ).rgb;
	}

	// The specular color, added.
	if( (C.Flags & SCENE_Specular)!=0u )
		Color.rgb = min( Color.rgb + Specular.rgb, 1.0 );

	// The alpha test: greater than 127.
	if( (C.Flags & SCENE_AlphaTest)!=0u && !(Color.a > 127.0/255.0) )
		discard;

	// Linear table fog.
	if( (C.Flags & SCENE_Fog)!=0u )
		Color.rgb = mix( C.FogColor.rgb, Color.rgb, clamp((C.FogEnd - FogCoord) * C.FogScale, 0.0, 1.0) );

	OutColor = Color;
}
