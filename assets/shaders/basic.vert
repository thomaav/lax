#version 460

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv_in;
layout(location = 3) in vec4 tangent;

layout(location = 0) out vec2 uv_out;
layout(location = 1) out vec3 normal_out;
layout(location = 2) out vec3 position_out;
layout(location = 3) out vec4 tangent_out;

layout(std140, set = 0, binding = 0) uniform ubo_block
{
	mat4 view;
	mat4 projection;
} scene_uniforms;

layout(push_constant) uniform push_constants_block
{
	mat4 model;
	vec4 base_color_factor;
	float alpha_cutoff;
	float metallic_factor;
	float roughness_factor;
} mesh_uniforms;

void main() {
	uv_out = uv_in;
	/* The inverse transpose keeps normals perpendicular to the surface under non-uniform scaling. */
	normal_out = transpose(inverse(mat3(mesh_uniforms.model))) * normal;
	/* Tangents lie in the surface, so they transform like positions. */
	tangent_out = vec4(mat3(mesh_uniforms.model) * tangent.xyz, tangent.w);
	const vec4 world_position = mesh_uniforms.model * vec4(position, 1.0f);
	position_out = world_position.xyz;
	gl_Position = scene_uniforms.projection * scene_uniforms.view * world_position;
}
