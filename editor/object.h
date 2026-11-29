#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#pragma clang diagnostic pop
// clang-format on

#include <assets/image.h>
#include <assets/model.h>
#include <renderer/vulkan/buffer.h>
#include <renderer/vulkan/command_buffer.h>

struct object_uniforms
{
	glm::mat4 model;
};
static_assert(sizeof(object_uniforms) == 4 * 4 * 4, "Unexpected object struct uniform size");

struct mesh_uniforms
{
	glm::mat4 model;
	glm::vec4 base_color_factor;
	float alpha_cutoff;
	float metallic_factor;
	float roughness_factor;
};
static_assert(sizeof(mesh_uniforms) == 4 * 4 * 4 + 4 * 4 + 4 * 3, "Unexpected mesh struct uniform size");

/* Gives a pipeline the bindings shared by every pipeline in the scene and shadow passes, whether its shaders use them
 * or not: the pass's uniforms at 0, a texture per draw at 1, the sun's shadow map at 2, a mesh's normal map at 3 and its
 * metallic-roughness map at 4. With identical layouts, descriptors pushed once per pass stay bound as pipelines change.
 */
void add_scene_bindings(vulkan::pipeline &pipeline);

class object
{
public:
	virtual ~object() = default;
	virtual void draw(vulkan::command_buffer &command_buffer) = 0;
};

class skybox : public object
{
public:
	skybox() = default;
	~skybox() = default;

	skybox(const skybox &) = delete;
	skybox operator=(const skybox &) = delete;

	void build(vulkan::context &context, VkFormat color_format, VkSampleCountFlagBits sample_count);
	void draw(vulkan::command_buffer &command_buffer) override;
	void update_material(vulkan::context &context, VkSampleCountFlagBits sample_count);

	vulkan::texture m_texture = {};
	const vulkan::sampler *m_sampler = nullptr;
	vulkan::pipeline m_pipeline = {};
	object_uniforms m_uniforms = {};
};

/* Shared by all static meshes. Cull mode is dynamic, set per material. */
class mesh_pipelines
{
public:
	mesh_pipelines() = default;
	~mesh_pipelines() = default;

	mesh_pipelines(const mesh_pipelines &) = delete;
	mesh_pipelines operator=(const mesh_pipelines &) = delete;

	void build(vulkan::context &context, VkFormat color_format, VkSampleCountFlagBits sample_count,
	           VkFormat shadow_map_format);
	void update(vulkan::context &context, VkSampleCountFlagBits sample_count);

	/* Alpha to coverage needs multiple samples. Without, masked fragments are discarded at the cutoff. */
	const vulkan::pipeline &get_masked() const;

	bool m_alpha_to_coverage = true;

	vulkan::pipeline m_opaque = {};
	vulkan::pipeline m_masked = {};
	vulkan::pipeline m_masked_alpha_to_coverage = {};
	/* Depth only, for rendering shadow maps. */
	vulkan::pipeline m_shadow_opaque = {};
	vulkan::pipeline m_shadow_masked = {};

private:
	VkSampleCountFlagBits m_sample_count = VK_SAMPLE_COUNT_1_BIT;
};

class static_mesh : public object
{
public:
	static_mesh() = default;
	~static_mesh() = default;

	static_mesh(const static_mesh &) = delete;
	static_mesh operator=(const static_mesh &) = delete;

	void build(vulkan::context &context, ref<assets::model> model, const mesh_pipelines &pipelines,
	           const vulkan::sampler &sampler);
	void draw(vulkan::command_buffer &command_buffer) override;
	/* Draws the opaque or the masked meshes into a shadow map, with the matching shadow pipeline already bound. */
	void draw_shadow(vulkan::command_buffer &command_buffer, bool masked);

	struct gpu_mesh
	{
		vulkan::buffer m_vertex_buffer = {};
		vulkan::buffer m_index_buffer = {};
		u32 m_index_count = 0;
		VkIndexType m_index_type = VK_INDEX_TYPE_UINT32;
	};

	ref<assets::model> m_model;
	/* Indexed like assets::model::m_meshes. */
	std::vector<gpu_mesh> m_meshes = {};
	/* Indexed like assets::model::m_images. */
	std::vector<uref<vulkan::texture>> m_textures = {};
	/* Owned by the scene. */
	const mesh_pipelines *m_pipelines = nullptr;
	const vulkan::sampler *m_sampler = nullptr;
	/* Places the whole model in the world, on top of each mesh's own transform. */
	object_uniforms m_uniforms = { .model = glm::mat4(1.0f) };
	/* Bounding box of all meshes, in model space. */
	glm::vec3 m_bounds_min = glm::vec3(0.0f);
	glm::vec3 m_bounds_max = glm::vec3(0.0f);

private:
	/* Which of its material's textures a draw needs. */
	enum class material_textures
	{
		none,
		base_color,
		all,
	};
	void draw_mesh(vulkan::command_buffer &command_buffer, size_t mesh_idx, material_textures textures);
};

class camera
{
public:
	camera() = default;
	~camera() = default;

	camera(const camera &) = delete;
	camera operator=(const camera &) = delete;

	void build(glm::vec3 position, glm::vec3 target);
	void update(float aspect_ratio);
	glm::vec3 get_position() const
	{
		return m_position;
	}
	/* The direction the camera looks in, unit length. */
	glm::vec3 get_forward() const
	{
		return m_forward;
	}
	/* Vertical, in radians. */
	float get_fov() const
	{
		return m_fov;
	}
	float get_aspect_ratio() const
	{
		return m_aspect_ratio;
	}
	float get_near() const
	{
		return m_near;
	}
	float get_far() const
	{
		return m_far;
	}

	glm::mat4 m_view;
	glm::mat4 m_projection;

private:
	const float m_speed = 4.0f;
	/* Per pixel the mouse moves, independent of the frame rate. */
	const float m_rotate_degrees_per_pixel = 0.15f;
	const float m_pan_units_per_pixel = 0.005f;

	glm::vec3 m_position;
	glm::vec3 m_forward;

	float m_yaw;
	float m_pitch;
	glm::vec3 m_up;

	float m_fov;
	float m_aspect_ratio;
	float m_near;
	float m_far;
};
