#version 460

layout(location = 0) out vec2 grid_uv;

layout(std140, set = 0, binding = 0) uniform ubo_block
{
	mat4 view;
	mat4 projection;
	uint enable_mipmapping;
} scene_uniforms;

const float grid_extent = 64.0f;
const vec2 corners[6] = vec2[](vec2(-1.0f, -1.0f), vec2(-1.0f, 1.0f), vec2(1.0f, -1.0f),
                               vec2(1.0f, -1.0f), vec2(-1.0f, 1.0f), vec2(1.0f, 1.0f));

void main()
{
	grid_uv = corners[gl_VertexIndex] * grid_extent;
	gl_Position = scene_uniforms.projection * scene_uniforms.view * vec4(grid_uv.x, 0.0f, grid_uv.y, 1.0f);
}
