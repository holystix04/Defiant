#version 450
//
// Present.frag: the frame on the window, with the player's brightness as
// a gamma.
//

layout(set=0, binding=0) uniform sampler2D Frame;

layout(push_constant) uniform PresentConstants
{
	float	InvGamma;
} C;

layout(location=0) in vec2 TexCoord;
layout(location=0) out vec4 OutColor;

void main()
{
	vec3 Color = texture( Frame, TexCoord ).rgb;
	OutColor = vec4( pow(Color, vec3(C.InvGamma)), 1.0 );
}
