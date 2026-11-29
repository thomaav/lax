#version 460

layout(location = 0) in vec2 uv;

layout(set = 0, binding = 1) uniform sampler2D diffuse;

layout(push_constant) uniform push_constants_block
{
	mat4 model;
	vec4 base_color_factor;
	float alpha_cutoff;
	float metallic_factor;
	float roughness_factor;
} mesh_uniforms;

/* Masked materials, such as leaves, cast shadows only where they are drawn. Writes no color, only the depth of the
 * fragments it keeps. */
void main()
{
	const float alpha = texture(diffuse, uv).a * mesh_uniforms.base_color_factor.a;
	if (alpha < mesh_uniforms.alpha_cutoff)
	{
		discard;
	}
}
