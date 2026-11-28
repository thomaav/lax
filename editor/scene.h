#pragma once

#include <unordered_map>

#include <assets/image.h>
#include <assets/model.h>
#include <renderer/vulkan/buffer.h>
#include <renderer/vulkan/command_buffer.h>
#include <renderer/vulkan/context.h>
#include <renderer/vulkan/image.h>
#include <utils/util.h>

#include "light.h"
#include "object.h"
#include "settings.h"

using entity = u64;
template <typename T> using estorage = std::unordered_map<entity, T>;

struct scene_uniforms
{
	glm::mat4 view;
	glm::mat4 projection;
};
static_assert(sizeof(scene_uniforms) == 4 * 4 * 4 * 2, "Unexpected scene struct uniform size");

class scene
{
public:
	scene() = default;
	~scene() = default;

	scene(const scene &) = delete;
	scene operator=(const scene &) = delete;

	void build(vulkan::context &context, const settings &settings);
	void update(vulkan::context &context, const settings &settings);

	camera m_camera = {};
	scene_uniforms m_uniforms = {};
	vulkan::pipeline *m_default_pipeline = nullptr;

	entity create_entity();

	mesh_pipelines m_mesh_pipelines = {};
	vulkan::sampler m_mesh_sampler = {};
	estorage<ref<static_mesh>> m_static_mesh_storage = {};
	estorage<ref<skybox>> m_skybox_storage = {};
	estorage<ambient_light> m_ambient_light_storage = {};
	estorage<directional_light> m_directional_light_storage = {};
	estorage<point_light> m_point_light_storage = {};

	/* A single ground quad generated in the vertex shader. */
	vulkan::pipeline m_grid_pipeline = {};

private:
	entity m_entity = 0;
	VkSampleCountFlagBits m_sample_count = VK_SAMPLE_COUNT_1_BIT;
	vulkan::sampler_info m_mesh_sampler_info = {};
};
