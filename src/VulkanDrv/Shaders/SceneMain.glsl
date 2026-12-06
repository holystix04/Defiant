// What the scene's fragment shaders share: Direct3D 7's texture stages, as
// the device sets them up. Scene.frag has them alone; SceneTrace.frag
// defines TRACE_SHADOWS, Shadowed() and MeshShadowed() first, which take the
// shadows off a light map and off a mesh's diffuse color.

layout(set=0, binding=0) uniform sampler2D Texture0;
layout(set=1, binding=0) uniform sampler2D Texture1;

layout(location=0) in vec4 TexCoord;
layout(location=1) in vec4 Diffuse;
layout(location=2) in vec4 Specular;
layout(location=3) in float FogCoord;
#ifdef TRACE_SHADOWS
layout(location=4) in vec4 TraceShares;
layout(location=5) in vec4 TraceShort;
#endif

layout(location=0) out vec4 OutColor;

void main()
{
	// Stage 0: the texture times the diffuse color (MODULATE), or blended
	// over it by the diffuse alpha (BLENDDIFFUSEALPHA), or no texture.
	vec4 Lit = Diffuse;
	vec4 Color = Lit;
	if( (C.Flags & SCENE_Texture0)!=0u )
	{
		vec4 Texel = texture( Texture0, TexCoord.xy );
		vec4 Texel1 = vec4( 1.0 );
		if( (C.Flags & SCENE_Texture1)!=0u )
			Texel1 = texture( Texture1, TexCoord.zw );

#ifdef TRACE_SHADOWS
		// The light map, stage 1's texture or else stage 0's, or a mesh's
		// diffuse color, less what the shadows take; nothing is traced where
		// the alpha test will throw the pixel away.
		bool Kept = !((C.Flags & SCENE_AlphaTest)!=0u && !(Texel.a * Diffuse.a > 127.0/255.0));

		// Soft shadows and ambient occlusion share their rays across each
		// 2x2 block of pixels, so with either every pixel of the draw
		// traces, kept or not.
		bool Shared = (C.Flags & (SCENE_AO|SCENE_SoftShadows))!=0u;
		Kept = Kept || Shared;
		if( (C.Flags & SCENE_Shadows)!=0u && Kept )
		{
			if( (C.Flags & SCENE_Texture1)!=0u )
				Texel1.rgb = Shadowed( Texel1.rgb );
			else
				Texel.rgb = Shadowed( Texel.rgb );
		}
		if( (C.Flags & SCENE_MeshShadows)!=0u && Kept )
			Lit.rgb = MeshShadowed( Lit.rgb, TraceShares, TraceShort.rgb );
#endif

		if( (C.Flags & SCENE_BlendDiffuseAlpha)!=0u )
			Color = vec4( mix(Lit.rgb, Texel.rgb, Lit.a), Texel.a * Lit.a );
		else
			Color = Texel * Lit;

		// Stage 1: times the second texture; the alpha stays.
		if( (C.Flags & SCENE_Texture1)!=0u )
			Color.rgb *= Texel1.rgb;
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

#ifdef TRACE_SHADOWS
	// RTDEBUG's views of the light maps show in place of everything.
	if( TraceDebugShown )
		Color.rgb = TraceDebugColor;
#endif

	OutColor = Color;
}
