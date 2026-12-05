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
};

struct FPixel
{
	float4	Position	: SV_Position;
	float4	TexCoord	: TEXCOORD0;
	float4	Diffuse		: COLOR0;
	float4	Specular	: COLOR1;
	float	FogCoord	: TEXCOORD1;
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

	// Table fog goes by the vertex's Z, as the Direct3D 7 device the
	// screenshot references come from computed it.
	Out.FogCoord = In.Position.z;
	return Out;
}

float4 PSMain( FPixel In ) : SV_Target
{
	// Stage 0: the texture times the diffuse color (MODULATE), or blended
	// over it by the diffuse alpha (BLENDDIFFUSEALPHA), or no texture.
	float4 Color = In.Diffuse;
	if( (Flags & SCENE_Texture0)!=0u )
	{
		float4 Texel = Texture0.Sample( Sampler0, In.TexCoord.xy );
		if( (Flags & SCENE_BlendDiffuseAlpha)!=0u )
			Color = float4( lerp(In.Diffuse.rgb, Texel.rgb, In.Diffuse.a), Texel.a * In.Diffuse.a );
		else
			Color = Texel * In.Diffuse;

		// Stage 1: times the second texture; the alpha stays.
		if( (Flags & SCENE_Texture1)!=0u )
			Color.rgb *= Texture1.Sample( Sampler1, In.TexCoord.zw ).rgb;
	}

	// The specular color, added.
	if( (Flags & SCENE_Specular)!=0u )
		Color.rgb = min( Color.rgb + In.Specular.rgb, 1.0 );

	// The alpha test: greater than 127.
	if( (Flags & SCENE_AlphaTest)!=0u && !(Color.a > 127.0/255.0) )
		discard;

	// Linear table fog.
	if( (Flags & SCENE_Fog)!=0u )
		Color.rgb = lerp( FogColor.rgb, Color.rgb, saturate((FogEnd - In.FogCoord) * FogScale) );

	return Color;
}
