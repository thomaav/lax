#version 460

/* A single triangle covering the whole viewport, from vertex indices 0-2 without any vertex buffer. Its corners are at
 * (-1, -1), (3, -1) and (-1, 3) in clip space, so the clipped part is exactly the screen. */
void main()
{
	const vec2 corner = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
