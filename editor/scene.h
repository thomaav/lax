#pragma once

#include <array>
#include <optional>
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

/* Must match MAX_DIRECTIONAL_LIGHTS, MAX_POINT_LIGHTS and MAX_SPOT_LIGHTS in the shaders. */
static constexpr u32 max_directional_lights = 4;
static constexpr u32 max_point_lights = 16;
static constexpr u32 max_spot_lights = 16;

static constexpr VkFormat sun_shadow_map_format = VK_FORMAT_D32_SFLOAT;
/* Must match SUN_SHADOW_CASCADE_COUNT in the shaders. */
static constexpr u32 sun_shadow_cascade_count = 4;

/* Laid out to match std140, for shadow.vert. */
struct shadow_uniforms
{
	glm::mat4 view_projection;
};

struct gpu_directional_light
{
	/* Towards the light, the opposite of the direction it travels in. */
	glm::vec4 direction;
	/* Color times intensity. */
	glm::vec4 radiance;
};

struct gpu_point_light
{
	/* Position in xyz, range in w. */
	glm::vec4 position_range;
	/* Color times intensity. */
	glm::vec4 radiance;
};

struct gpu_spot_light
{
	/* Position in xyz, range in w. */
	glm::vec4 position_range;
	/* The direction the cone points in in xyz. The cone falloff is clamp(cos(angle) * scale + offset, 0, 1)^2, with
	 * angle from the cone's axis, scale in w here and offset in w of radiance_cone_offset. */
	glm::vec4 direction_cone_scale;
	/* Color times intensity in xyz. */
	glm::vec4 radiance_cone_offset;
};

/* Laid out to match std140. */
struct scene_uniforms
{
	glm::mat4 view;
	glm::mat4 projection;
	/* From world space to each of the sun's shadow cascades, for directional_lights[0]. */
	glm::mat4 sun_shadow_view_projections[sun_shadow_cascade_count];
	/* World space, w unused. */
	glm::vec4 camera_position;
	/* Color times intensity, summed over all enabled ambient lights. */
	glm::vec4 ambient;
	/* Distance along the camera's view direction where each cascade ends. */
	glm::vec4 sun_shadow_cascade_splits;
	/* Per cascade, the world space distance to move a point along its normal before looking it up in the shadow map.
	 */
	glm::vec4 sun_shadow_normal_offsets;
	/* Width of the band before the end of each cascade where it is blended with the next. */
	glm::vec4 sun_shadow_cascade_blend_widths;
	u32 directional_light_count;
	u32 point_light_count;
	u32 spot_light_count;
	/* Taps from the center in each direction, so (2r + 1)^2 shadow map comparisons. */
	u32 sun_shadow_pcf_radius;
	/* Whether directional_lights[0] has a shadow map. */
	u32 sun_shadow_enabled;
	/* Whether to tint each cascade a different color, to see where they split. */
	u32 sun_shadow_cascade_debug;
	/* Whether to light with the normal maps rather than the surface's own normals. */
	u32 normal_mapping;
	/* A material_debug value. */
	u32 material_debug;
	/* A lighting_model value. */
	u32 lighting_model;
	/* Whether to widen highlights where the surface curves a lot within a pixel. */
	u32 specular_anti_aliasing;
	u32 padding[2];
	gpu_directional_light directional_lights[max_directional_lights];
	gpu_point_light point_lights[max_point_lights];
	gpu_spot_light spot_lights[max_spot_lights];
};
static_assert(sizeof(scene_uniforms) == 4 * 4 * 4 * (2 + sun_shadow_cascade_count) + 4 * 4 * 5 + 4 * 4 * 3 +
                                            4 * 4 * 2 * max_directional_lights + 4 * 4 * 2 * max_point_lights +
                                            4 * 4 * 3 * max_spot_lights,
              "Unexpected scene struct uniform size");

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
	/* From world space to each of the sun's shadow cascades, for the light in directional_lights[0]. Empty without
	 * one. */
	std::optional<std::array<glm::mat4, sun_shadow_cascade_count>> m_sun_shadow_view_projections = {};
	/* The light in directional_lights[0], which the shadow map is for. */
	std::optional<entity> m_sun_shadow_light = {};
	vulkan::pipeline *m_default_pipeline = nullptr;

	entity create_entity();

	mesh_pipelines m_mesh_pipelines = {};
	vulkan::sampler m_mesh_sampler = {};
	vulkan::sampler m_shadow_sampler = {};
	estorage<ref<static_mesh>> m_static_mesh_storage = {};
	estorage<ref<skybox>> m_skybox_storage = {};
	estorage<ambient_light> m_ambient_light_storage = {};
	estorage<directional_light> m_directional_light_storage = {};
	estorage<point_light> m_point_light_storage = {};
	estorage<spot_light> m_spot_light_storage = {};

	/* A single ground quad generated in the vertex shader. */
	vulkan::pipeline m_grid_pipeline = {};

private:
	void update_sun_shadow(const settings &settings);

	entity m_entity = 0;
	VkSampleCountFlagBits m_sample_count = VK_SAMPLE_COUNT_1_BIT;
	vulkan::sampler_info m_mesh_sampler_info = {};
};
