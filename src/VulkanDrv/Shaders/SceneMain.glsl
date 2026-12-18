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
layout(location=6) in vec4 Over;

layout(location=0) out vec4 OutColor;

//
// Light past full (PLAN.md M82): Base is the pixel as the original's
// ceiling would have it, and Full as lit past it. Where nothing is past
// full the two are the same, and so is the result; past it, the color goes
// on towards white, more slowly the nearer it is, rather than stopping.
//
vec3 RollOff( vec3 Base, vec3 Full )
{
	vec3 Room = max( 1.0 - Base, vec3(1.0/1024.0) );
	return Base + Room * (1.0 - exp( -max(Full - Base, vec3(0.0)) / Room ));
}

//
// How much of Light stops at full.
//
vec3 UpToFull( vec3 Light )
{
	return min( Light, vec3(1.0) ) / max( Light, vec3(1.0/1024.0) );
}

void main()
{
	// Light past full, with the original's ceiling lifted (PLAN.md M82):
	// a mesh's in the vertex's Over, and a light map's at half in its
	// texture, doubled here.
	bool PastFull = (C.Flags & (SCENE_HalfLight1|SCENE_Overbright))!=0u && (C.Flags & SCENE_BlendDiffuseAlpha)==0u;
	vec3 Light1 = vec3( 1.0 );

	// Stage 0: the texture times the diffuse color (MODULATE), or blended
	// over it by the diffuse alpha (BLENDDIFFUSEALPHA), or no texture.
	vec4 Lit = Diffuse;
	if( PastFull && (C.Flags & SCENE_Overbright)!=0u )
		Lit.rgb += Over.rgb;

	// Never less than no light. With multisampling, a pixel whose centre
	// lies outside a triangle that covers some of its samples gets the
	// vertices' light carried on past the triangle's edge, which at the edge
	// of a small, dark one goes below nothing; past full, such light came
	// out as bright specks, RollOff's square of it (PLAN.md M82, M93).
	Lit.rgb = max( Lit.rgb, vec3(0.0) );
	vec4 Color = Lit;
	if( (C.Flags & SCENE_Texture0)!=0u )
	{
		vec4 Texel = texture( Texture0, TexCoord.xy );
		if( (C.Flags & SCENE_HalfLight0)!=0u )
			Texel.rgb *= 2.0;
		vec4 Texel1 = vec4( 1.0 );
		if( (C.Flags & SCENE_Texture1)!=0u )
			Texel1 = texture( Texture1, TexCoord.zw );
		if( (C.Flags & SCENE_HalfLight1)!=0u )
			Texel1.rgb *= 2.0;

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
#ifdef QUERY_EACH
			if( (C.Flags & SCENE_Texture1)!=0u )
				Texel1.rgb = Shadowed( Texel1.rgb );
			else
				Texel.rgb = Shadowed( Texel.rgb );
#else
			// (Called in one place, so that the shader has it once.)
			bool Stage1 = (C.Flags & SCENE_Texture1)!=0u;
			vec3 Traced = Shadowed( Stage1 ? Texel1.rgb : Texel.rgb );
			if( Stage1 )
				Texel1.rgb = Traced;
			else
				Texel.rgb = Traced;
#endif
		}
		if( (C.Flags & SCENE_MeshShadows)!=0u && Kept )
			Lit.rgb = MeshShadowed( Lit.rgb, TraceShares, TraceShort );
#endif

		if( (C.Flags & SCENE_BlendDiffuseAlpha)!=0u )
			Color = vec4( mix(Lit.rgb, Texel.rgb, Lit.a), Texel.a * Lit.a );
		else
			Color = Texel * Lit;

		// Stage 1: times the second texture; the alpha stays.
		if( (C.Flags & SCENE_Texture1)!=0u )
			Color.rgb *= Texel1.rgb;
		if( (C.Flags & SCENE_HalfLight1)!=0u )
			Light1 = Texel1.rgb;
	}
	if( PastFull )
		Color.rgb = RollOff( Color.rgb * UpToFull(Lit.rgb) * UpToFull(Light1), Color.rgb );

	// The specular color, added.
	if( (C.Flags & SCENE_Specular)!=0u )
		Color.rgb = min( Color.rgb + Specular.rgb, 1.0 );

	// The alpha test: greater than 127. With alpha to coverage (PLAN.md
	// M87), the pixel is kept and its alpha sharpened round the same
	// threshold instead, so that its coverage goes from none to full over
	// about a pixel, half covered where the test cut. Where the alpha has
	// no slope (point-filtered textures) it stays a hard cut.
	float AlphaSlope = fwidth( Color.a );
	if( (C.Flags & SCENE_AlphaTest)!=0u )
	{
		if( (C.Flags & SCENE_AlphaToCoverage)!=0u )
			Color.a = clamp( (Color.a - 127.5/255.0) / max(AlphaSlope, 1.0/4096.0) + 0.5, 0.0, 1.0 );
		else if( !(Color.a > 127.0/255.0) )
			discard;
	}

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
