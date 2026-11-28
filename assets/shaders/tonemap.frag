#version 460

layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 0) uniform sampler2D hdr_color;

/* Must match tone_mapper in settings.h. */
#define TONE_MAPPER_NONE 0
#define TONE_MAPPER_REINHARD 1
#define TONE_MAPPER_ACES 2

layout(push_constant) uniform push_constants_block
{
	float exposure;
	uint tone_mapper;
} tonemap_uniforms;

/* x / (1 + x) maps 0-infinity onto 0-1. Dark values are almost unchanged, bright ones are compressed more and more, but
 * nothing ever reaches white. Applied per channel, bright colors also lose saturation. */
vec3 reinhard(vec3 color)
{
	return color / (1.0 + color);
}

/* Krzysztof Narkowicz's curve fit of the ACES filmic tone mapping used in film, a cheap approximation of the full
 * transform. An S-curve: it darkens shadows and lifts midtones for contrast, then rolls highlights off into white. */
vec3 aces(vec3 color)
{
	const float a = 2.51;
	const float b = 0.03;
	const float c = 2.43;
	const float d = 0.59;
	const float e = 0.14;
	return clamp((color * (a * color + b)) / (color * (c * color + d) + e), 0.0, 1.0);
}

void main()
{
	/* Both images have the same size, so each pixel reads exactly its own texel. */
	vec3 color = texelFetch(hdr_color, ivec2(gl_FragCoord.xy), 0).rgb * tonemap_uniforms.exposure;
	switch (tonemap_uniforms.tone_mapper)
	{
	case TONE_MAPPER_REINHARD:
		color = reinhard(color);
		break;
	case TONE_MAPPER_ACES:
		color = aces(color);
		break;
	}
	/* The 8-bit sRGB target only holds 0-1, so anything still outside it is clamped. */
	out_color = vec4(clamp(color, 0.0, 1.0), 1.0);
}
