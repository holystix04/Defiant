#version 450
//
// Present.vert: one triangle that covers the viewport, which is where on
// the window the frame goes.
//

layout(location=0) out vec2 TexCoord;

void main()
{
	TexCoord = vec2( (gl_VertexIndex << 1) & 2, gl_VertexIndex & 2 );
	gl_Position = vec4( TexCoord * 2.0 - 1.0, 0.0, 1.0 );
}
