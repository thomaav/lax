#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/type.h>

/* Must match the TONE_MAPPER_* values in tonemap.frag. */
enum class tone_mapper : u32
{
	none,
	reinhard,
	aces,
};

/* Must match the MATERIAL_DEBUG_* values in basic.frag. */
enum class material_debug : u32
{
	off,
	base_color,
	metallic,
	roughness,
	normal,
};

/* Must match the LIGHTING_MODEL_* values in basic.frag. */
enum class lighting_model : u32
{
	/* A fixed Blinn-Phong highlight, ignoring metallic and roughness. */
	blinn_phong_legacy,
	/* A normalized Blinn-Phong highlight from roughness, with Fresnel. */
	blinn_phong,
	/* GGX, Smith and Schlick: the glTF metallic-roughness BRDF. */
	cook_torrance,
};

/* Anti-aliasing applied to the final image, on top of any MSAA. */
enum class post_anti_aliasing : u32
{
	none,
	fxaa,
};

struct settings
{
	/* Set from the settings window. */
	bool enable_mipmapping;
	float max_anisotropy;
	bool enable_skybox;
	bool enable_grid;
	VkSampleCountFlagBits sample_count;
	bool enable_alpha_to_coverage;
	post_anti_aliasing post_anti_aliasing;
	bool enable_normal_mapping;
	/* Shows one of the inputs to lighting instead of the lit scene. */
	material_debug material_debug;
	lighting_model lighting_model;
	/* Widens highlights where the surface curves a lot within a pixel, against sparkling and crawling. */
	bool enable_specular_anti_aliasing;
	/* In stops, each doubling or halving the light. */
	float exposure;
	tone_mapper tone_mapper;
	/* Depth bias for shadow casters against shadow acne, see command_buffer::set_depth_bias(). */
	float shadow_depth_bias_constant;
	float shadow_depth_bias_slope;
	/* Shadow filtering, see scene_uniforms::sun_shadow_pcf_radius. */
	u32 shadow_pcf_radius;
	/* Width and height of each of the sun's shadow cascades. */
	u32 shadow_map_size;
	/* In shadow map texels, times the PCF radius plus one, see scene_uniforms::sun_shadow_normal_offsets. */
	float shadow_normal_offset;
	/* How far from the camera the sun casts shadows, split between the cascades. */
	float shadow_distance;
	/* From 0, splitting the distance evenly between the cascades, to 1, each cascade reaching the same factor further
	 * than the last. */
	float shadow_cascade_split_lambda;
	/* The fraction of each cascade, at its end, where it is blended with the next. */
	float shadow_cascade_blend;
	/* Tints each cascade a different color. */
	bool shadow_cascade_debug;

	/* The scene is lit into hdr_color_format, then tone mapped into color_format for display. */
	VkFormat hdr_color_format;
	VkFormat color_format;
	VkFormat depth_format;

	/* Set from the viewport window's size. */
	u32 viewport_width;
	u32 viewport_height;
};
