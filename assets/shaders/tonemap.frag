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
	/* Whether to write luma into alpha for fxaa.frag, instead of opaque alpha. */
	uint luma_in_alpha;
} tonemap_uniforms;

/* The scene is written compressed into 0-1 by encode_for_resolve(), so that the MSAA resolve averages samples roughly
 * as they will look after tone mapping: averaged as HDR, one very bright sample outweighs the others, and an edge
 * pixel only partly covering a highlight turns as bright as the highlight. This undoes it exactly. */
vec3 decode_after_resolve(vec3 color)
{
	return color / max(1.0 - max(color.r, max(color.g, color.b)), 0.0001);
}

/* x / (1 + x) maps 0-infinity onto 0-1. Dark values are almost unchanged, bright ones are compressed more and more, but
 * nothing ever reaches white. Applied per channel, bright colors also lose saturation. */
vec3 reinhard(vec3 color)
{
	return color / (1.0 + color);
}

/* Stephen Hill's fit of the ACES filmic tone mapping used in film, the reference transforms (RRT and ODT) for an sRGB
 * display. An S-curve: it darkens shadows and adds midtone contrast, then rolls highlights off into white. Unlike a
 * curve applied directly to the sRGB channels, it works in ACES's own color space and includes the reference's slight
 * desaturation, so saturated colors don't get even more saturated. Mid gray 0.18 comes out at about 0.1, as in the
 * reference, so it wants a brighter exposure than no tone mapping. */
vec3 aces(vec3 color)
{
	/* sRGB to the ACES AP1 color space, with the reference's desaturation. GLSL matrices are column major. */
	const mat3 input_matrix = mat3(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
	/* Back to sRGB. */
	const mat3 output_matrix =
	    mat3(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
	color = input_matrix * color;
	color = (color * (color + 0.0245786) - 0.000090537) / (color * (0.983729 * color + 0.4329510) + 0.238081);
	return clamp(output_matrix * color, 0.0, 1.0);
}

void main()
{
	/* Both images have the same size, so each pixel reads exactly its own texel. */
	vec3 color = decode_after_resolve(texelFetch(hdr_color, ivec2(gl_FragCoord.xy), 0).rgb) * tonemap_uniforms.exposure;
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
	color = clamp(color, 0.0, 1.0);
	/* FXAA judges contrast as the eye sees it, so its luma is gamma encoded, here with a gamma of 2 as FXAA suggests.
	 * Alpha isn't sRGB encoded, so it's stored as is. */
	const float alpha = tonemap_uniforms.luma_in_alpha != 0 ? sqrt(dot(color, vec3(0.299, 0.587, 0.114))) : 1.0;
	out_color = vec4(color, alpha);
}
