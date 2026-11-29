#version 460

/* All of basic.vert's inputs, even unused ones, since the vertex stride and offsets are derived from them. */
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv_in;
layout(location = 3) in vec4 tangent;

layout(location = 0) out vec2 uv_out;

layout(std140, set = 0, binding = 0) uniform shadow_uniforms_block
{
	/* World space to the light's clip space. */
	mat4 view_projection;
} shadow_uniforms;

layout(push_constant) uniform push_constants_block
{
	mat4 model;
	vec4 base_color_factor;
	float alpha_cutoff;
	float metallic_factor;
	float roughness_factor;
} mesh_uniforms;

void main()
{
	uv_out = uv_in;
	gl_Position = shadow_uniforms.view_projection * mesh_uniforms.model * vec4(position, 1.0);
}
