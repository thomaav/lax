#pragma once

#include <optional>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include <utils/type.h>

#include "instance.h"

namespace vulkan
{

class device
{
public:
	device() = default;
	~device();

	device(const device &) = delete;
	device operator=(const device &) = delete;

	struct
	{
		VkPhysicalDevice m_handle = {};
		VkPhysicalDeviceProperties m_properties = {};
		struct
		{
			std::optional<u32> m_graphics = {}; /* unused */
			std::optional<u32> m_compute = {};  /* unused */
			std::optional<u32> m_transfer = {}; /* unused */
			std::optional<u32> m_all = {};
		} m_queue_family = {};
	} m_physical = {};

	struct
	{
		VkDevice m_handle = {};
	} m_logical = {};

	bool m_unified_image_layouts = false;

	void add_extension(const char *extension);
	void log_info();
	void build(instance &instance, VkSurfaceKHR surface);
	void wait();

private:
	void find_physical_device(instance &instance, VkSurfaceKHR surface, bool must_be_discrete);
	void create_logical_device();

	std::vector<const char *> m_extensions = {};
};

} /* namespace vulkan */
