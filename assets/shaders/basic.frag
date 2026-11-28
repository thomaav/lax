#version 460

layout(location = 0) in vec2 uv;

layout(location = 0) out vec4 out_color;

layout(std140, set = 0, binding = 0) uniform uniforms_block
{
	mat4 view;
	mat4 projection;
} scene_uniforms;
layout(set = 0, binding = 1) uniform sampler2D diffuse;

layout(push_constant) uniform push_constants_block
{
	mat4 model;
	vec4 base_color_factor;
	float alpha_cutoff;
} mesh_uniforms;

void main()
{
	vec4 base_color = texture(diffuse, uv) * mesh_uniforms.base_color_factor;
#if defined(ALPHA_TO_COVERAGE)
	/* Sharpen alpha into a ramp about one pixel wide around the cutoff, which the hardware turns into sample coverage. */
	float alpha = (base_color.a - mesh_uniforms.alpha_cutoff) / max(fwidth(base_color.a), 0.0001) + 0.5;
	out_color = vec4(base_color.rgb, clamp(alpha, 0.0, 1.0));
#else
#if defined(ALPHA_MASK)
	if (base_color.a < mesh_uniforms.alpha_cutoff)
	{
		discard;
	}
#endif
	out_color = vec4(base_color.rgb, 1.0);
#endif
}
