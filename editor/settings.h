#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/type.h>

struct settings
{
	/* Set from the settings window. */
	bool enable_mipmapping;
	float max_anisotropy;
	bool enable_skybox;
	bool enable_grid;
	VkSampleCountFlagBits sample_count;
	bool enable_alpha_to_coverage;

	/* The scene is lit into hdr_color_format, then tone mapped into color_format for display. */
	VkFormat hdr_color_format;
	VkFormat color_format;
	VkFormat depth_format;

	/* Set from the viewport window's size. */
	u32 viewport_width;
	u32 viewport_height;
};
