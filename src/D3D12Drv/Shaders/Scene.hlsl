//
// Scene.hlsl: the device's vertices are Direct3D 7's transformed and lit
// ones (D3DFVF_XYZRHW), drawn with Direct3D 7's texture stages as the
// device sets them up. It does what VulkanDrv's Scene.vert and Scene.frag
// do, and must keep doing so.
//

// The constants of a draw (HardwareDrv.h, FSceneConstants, has the same
// layout), as root constants.
cbuffer SceneConstants : register(b0)
{
	float4	FogColor;
	float2	ScreenScale;	// 2 / the frame's width and height.
	float	FogEnd;
	float	FogScale;		// 1 / (end - start).
	uint	Flags;
};

// What the draw does (FSceneConstants::Flags).
static const uint SCENE_Texture0			= 1u;	// Stage 0 samples its texture; else the diffuse color is all.
static const uint SCENE_BlendDiffuseAlpha	= 2u;	// Stage 0 blends the texture over the diffuse color by its alpha.
static const uint SCENE_Texture1			= 4u;	// Stage 1 multiplies by its texture.
static const uint SCENE_Specular			= 8u;	// The specular color is added.
static const uint SCENE_AlphaTest			= 16u;	// Alpha must be over a half to draw.
static const uint SCENE_Fog					= 32u;	// Table fog.
static const uint SCENE_HalfLight0			= 1024u;	// Stage 0's texture is a light or fog map with half its light, to go past full (PLAN.md M82).
static const uint SCENE_HalfLight1			= 2048u;	// Stage 1's is.
static const uint SCENE_Overbright			= 4096u;	// The vertex's Over adds to the diffuse color (PLAN.md M82).
static const uint SCENE_AlphaToCoverage		= 8192u;	// With SCENE_AlphaTest, the alpha is sharpened into coverage rather than tested (PLAN.md M87).

Texture2D		Texture0 : register(t0);
SamplerState	Sampler0 : register(s0);
Texture2D		Texture1 : register(t1);
SamplerState	Sampler1 : register(s1);

struct FVertex
{
	float4	Position	: POSITION;		// Screen X and Y, Z (0 to 1), 1/W.
	float4	TexCoord	: TEXCOORD0;	// Stage 0's U and V, then stage 1's.
	float4	Diffuse		: COLOR0;
	float4	Specular	: COLOR1;
	float4	Over		: COLOR2;		// Light past full, with SCENE_Overbright.
};

struct FPixel
{
	float4	Position	: SV_Position;
	float4	TexCoord	: TEXCOORD0;
	float4	Diffuse		: COLOR0;
	float4	Specular	: COLOR1;
	float	FogCoord	: TEXCOORD1;
	float4	Over		: COLOR2;
};

FPixel VSMain( FVertex In )
{
	// From the screen to clip space, Y up, with W back for
	// perspective-correct interpolation. The viewport has the half-pixel
	// offset that puts Direct3D 7's pixel centers, at whole coordinates, on
	// Direct3D 12's.
	FPixel Out;
	float4 Position = float4( In.Position.x * ScreenScale.x - 1.0, 1.0 - In.Position.y * ScreenScale.y, In.Position.z, 1.0 );
	Out.Position = In.Position.w!=0.0 ? Position / In.Position.w : Position;
	Out.TexCoord = In.TexCoord;
	Out.Diffuse  = In.Diffuse;
	Out.Specular = In.Specular;
	Out.Over	 = In.Over;

	// Table fog goes by the vertex's Z, as the Direct3D 7 device the
	// screenshot references come from computed it.
	Out.FogCoord = In.Position.z;
	return Out;
}

//
// Light past full (PLAN.md M82): Base is the pixel as the original's
// ceiling would have it, and Full as lit past it. Where nothing is past
// full the two are the same, and so is the result; past it, the color goes
// on towards white, more slowly the nearer it is, rather than stopping.
//
float3 RollOff( float3 Base, float3 Full )
{
	float3 Room = max( 1.0 - Base, 1.0/1024.0 );
	return Base + Room * (1.0 - exp( -max(Full - Base, 0.0) / Room ));
}

//
// How much of Light stops at full.
//
float3 UpToFull( float3 Light )
{
	return min( Light, 1.0 ) / max( Light, 1.0/1024.0 );
}

float4 PSMain( FPixel In ) : SV_Target
{
	// Light past full, with the original's ceiling lifted (PLAN.md M82):
	// a mesh's in the vertex's Over, and a light map's at half in its
	// texture, doubled here.
	bool PastFull = (Flags & (SCENE_HalfLight1|SCENE_Overbright))!=0u && (Flags & SCENE_BlendDiffuseAlpha)==0u;
	float3 Light1 = 1.0;

	// Stage 0: the texture times the diffuse color (MODULATE), or blended
	// over it by the diffuse alpha (BLENDDIFFUSEALPHA), or no texture.
	float4 Lit = In.Diffuse;
	if( PastFull && (Flags & SCENE_Overbright)!=0u )
		Lit.rgb += In.Over.rgb;
	float4 Color = Lit;
	if( (Flags & SCENE_Texture0)!=0u )
	{
		float4 Texel = Texture0.Sample( Sampler0, In.TexCoord.xy );
		if( (Flags & SCENE_HalfLight0)!=0u )
			Texel.rgb *= 2.0;
		if( (Flags & SCENE_BlendDiffuseAlpha)!=0u )
			Color = float4( lerp(Lit.rgb, Texel.rgb, Lit.a), Texel.a * Lit.a );
		else
			Color = Texel * Lit;

		// Stage 1: times the second texture; the alpha stays.
		if( (Flags & SCENE_Texture1)!=0u )
		{
			float3 Texel1 = Texture1.Sample( Sampler1, In.TexCoord.zw ).rgb;
			if( (Flags & SCENE_HalfLight1)!=0u )
			{
				Texel1 *= 2.0;
				Light1 = Texel1;
			}
			Color.rgb *= Texel1;
		}
	}
	if( PastFull )
		Color.rgb = RollOff( Color.rgb * UpToFull(Lit.rgb) * UpToFull(Light1), Color.rgb );

	// The specular color, added.
	if( (Flags & SCENE_Specular)!=0u )
		Color.rgb = min( Color.rgb + In.Specular.rgb, 1.0 );

	// The alpha test: greater than 127. With alpha to coverage (PLAN.md
	// M87), the pixel is kept and its alpha sharpened round the same
	// threshold instead, so that its coverage goes from none to full over
	// about a pixel, half covered where the test cut. Where the alpha has
	// no slope (point-filtered textures) it stays a hard cut.
	float AlphaSlope = fwidth( Color.a );
	if( (Flags & SCENE_AlphaTest)!=0u )
	{
		if( (Flags & SCENE_AlphaToCoverage)!=0u )
			Color.a = saturate( (Color.a - 127.5/255.0) / max(AlphaSlope, 1.0/4096.0) + 0.5 );
		else if( !(Color.a > 127.0/255.0) )
			discard;
	}

	// Linear table fog.
	if( (Flags & SCENE_Fog)!=0u )
		Color.rgb = lerp( FogColor.rgb, Color.rgb, saturate((FogEnd - In.FogCoord) * FogScale) );

	return Color;
}
