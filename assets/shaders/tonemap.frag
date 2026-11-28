#version 460

layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 0) uniform sampler2D hdr_color;

void main()
{
	/* Both images have the same size, so each pixel reads exactly its own texel. */
	const vec3 color = texelFetch(hdr_color, ivec2(gl_FragCoord.xy), 0).rgb;
	/* The 8-bit sRGB target only holds 0-1, so values outside it are clamped. */
	out_color = vec4(clamp(color, 0.0, 1.0), 1.0);
}
