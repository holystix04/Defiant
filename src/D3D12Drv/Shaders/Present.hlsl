//
// Present.hlsl: the frame on the window, with the player's brightness as a
// gamma, as VulkanDrv's Present.vert and Present.frag do: one triangle
// that covers the viewport, which is where on the window the frame goes.
//

cbuffer PresentConstants : register(b0)
{
	float	InvGamma;
};

Texture2D		Frame : register(t0);
SamplerState	FrameSampler : register(s0);

struct FPixel
{
	float4	Position	: SV_Position;
	float2	TexCoord	: TEXCOORD0;
};

FPixel VSMain( uint Index : SV_VertexID )
{
	FPixel Out;
	Out.TexCoord = float2( (Index << 1) & 2, Index & 2 );
	Out.Position = float4( Out.TexCoord.x * 2.0 - 1.0, 1.0 - Out.TexCoord.y * 2.0, 0.0, 1.0 );
	return Out;
}

float4 PSMain( FPixel In ) : SV_Target
{
	float3 Color = saturate( Frame.Sample( FrameSampler, In.TexCoord ).rgb );
	return float4( pow(Color, InvGamma), 1.0 );
}
