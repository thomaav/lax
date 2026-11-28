#include <algorithm>
#include <optional>
#include <string_view>

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/log.h>
#include <utils/type.h>
#include <utils/util.h>

#include "device.h"
#include "util.h"

static std::optional<u32> find_queue_family_with_all_capabilities(VkPhysicalDevice physical_device)
{
	uint32_t queue_family_count = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &queue_family_count, nullptr);

	std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
	vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &queue_family_count, queue_families.data());

	for (u32 i = 0; i < queue_family_count; ++i)
	{
		VkQueueFamilyProperties &queue_family_properties = queue_families[i];
		if (queue_family_properties.queueFlags & VK_QUEUE_GRAPHICS_BIT &&
		    queue_family_properties.queueFlags & VK_QUEUE_COMPUTE_BIT &&
		    queue_family_properties.queueFlags & VK_QUEUE_TRANSFER_BIT)
		{
			return i;
		}
	}

	return {};
}

static bool physical_device_has_extension(VkPhysicalDevice physical_device, const char *extension)
{
	u32 device_extension_count = 0;
	vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count, nullptr);

	std::vector<VkExtensionProperties> available_device_extensions(device_extension_count);
	vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count,
	                                     available_device_extensions.data());

	return std::any_of(available_device_extensions.begin(), available_device_extensions.end(),
	                   [extension](const VkExtensionProperties &available)
	                   { return std::string_view{ extension } == std::string_view{ available.extensionName }; });
}

static bool physical_device_has_required_extensions(VkPhysicalDevice physical_device,
                                                    const std::vector<const char *> &required_extensions)
{
	return std::all_of(required_extensions.begin(), required_extensions.end(), [physical_device](const char *extension)
	                   { return physical_device_has_extension(physical_device, extension); });
}

static bool physical_device_supports_unified_image_layouts(VkPhysicalDevice physical_device)
{
	if (!physical_device_has_extension(physical_device, VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME))
	{
		return false;
	}

	VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR unified_image_layouts_features = {};
	unified_image_layouts_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR;
	VkPhysicalDeviceFeatures2 features = {};
	features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
	features.pNext = &unified_image_layouts_features;
	vkGetPhysicalDeviceFeatures2(physical_device, &features);

	return unified_image_layouts_features.unifiedImageLayouts;
}

namespace vulkan
{

device::~device()
{
	if (VK_NULL_HANDLE != m_logical.m_handle)
	{
		vkDestroyDevice(m_logical.m_handle, nullptr);
	}
}

void device::add_extension(const char *extension)
{
	m_extensions.push_back(extension);
}

void device::build(instance &instance, VkSurfaceKHR surface)
{
	find_physical_device(instance, surface);
	VULKAN_ASSERT_NOT_NULL(m_physical.m_handle);

	create_logical_device();
	VULKAN_ASSERT_NOT_NULL(m_logical.m_handle);

	volkLoadDevice(m_logical.m_handle);
}

void device::wait()
{
	vkDeviceWaitIdle(m_logical.m_handle);
}

void device::find_physical_device(instance &instance, VkSurfaceKHR surface)
{
	u32 physical_device_count = 0;
	vkEnumeratePhysicalDevices(instance.m_handle, &physical_device_count, nullptr);
	assert_if(physical_device_count == 0, "No Vulkan physical device found");

	std::vector<VkPhysicalDevice> physical_devices(physical_device_count);
	vkEnumeratePhysicalDevices(instance.m_handle, &physical_device_count, physical_devices.data());

	for (VkPhysicalDevice physical_device : physical_devices)
	{
		VkPhysicalDeviceProperties device_properties;
		vkGetPhysicalDeviceProperties(physical_device, &device_properties);
		if (device_properties.apiVersion < VK_API_VERSION_1_4)
		{
			continue;
		}

		/* Must have a queue with all capabilities (for now... simplest). */
		const std::optional<u32> queue_family_index = find_queue_family_with_all_capabilities(physical_device);
		if (!queue_family_index.has_value())
		{
			continue;
		}

		if (!physical_device_has_required_extensions(physical_device, m_extensions))
		{
			continue;
		}

		VkBool32 present_support = VK_FALSE;
		vkGetPhysicalDeviceSurfaceSupportKHR(physical_device, *queue_family_index, surface, &present_support);
		if (!present_support)
		{
			continue;
		}

		m_physical.m_handle = physical_device;
		m_physical.m_properties = device_properties;
		m_physical.m_queue_family = *queue_family_index;
		logger::info("Picked physical device %s", m_physical.m_properties.deviceName);
		return;
	}

	assert_if(true, "No suitable physical device found");
}

void device::create_logical_device()
{
	VkDeviceQueueCreateInfo queue_create_info = {};
	queue_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queue_create_info.queueFamilyIndex = m_physical.m_queue_family;
	queue_create_info.queueCount = 1;
	float queue_priority = 1.0f;
	queue_create_info.pQueuePriorities = &queue_priority;

	/* Core features required by the renderer, all mandatory in Vulkan 1.4. */
	VkPhysicalDeviceVulkan12Features vulkan12_features = {};
	vulkan12_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
	vulkan12_features.bufferDeviceAddress = VK_TRUE;

	VkPhysicalDeviceVulkan13Features vulkan13_features = {};
	vulkan13_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
	vulkan13_features.pNext = &vulkan12_features;
	vulkan13_features.synchronization2 = VK_TRUE;
	vulkan13_features.dynamicRendering = VK_TRUE;

	VkPhysicalDeviceVulkan14Features vulkan14_features = {};
	vulkan14_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES;
	vulkan14_features.pNext = &vulkan13_features;
	vulkan14_features.pushDescriptor = VK_TRUE;
	void *features = &vulkan14_features;

	/* The renderer uses VK_IMAGE_LAYOUT_GENERAL everywhere, which is always valid. This extension guarantees it is
	 * also as fast as the specific layouts. */
	VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR unified_image_layouts_features = {};
	unified_image_layouts_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR;
	unified_image_layouts_features.unifiedImageLayouts = VK_TRUE;
	m_unified_image_layouts = physical_device_supports_unified_image_layouts(m_physical.m_handle);
	if (m_unified_image_layouts)
	{
		add_extension(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
		unified_image_layouts_features.pNext = features;
		features = &unified_image_layouts_features;
	}
	logger::info("Unified image layouts %s", m_unified_image_layouts ? "enabled" : "not supported");

	VkPhysicalDeviceFeatures supported_features = {};
	vkGetPhysicalDeviceFeatures(m_physical.m_handle, &supported_features);
	VkPhysicalDeviceFeatures core_features = {};
	core_features.samplerAnisotropy = supported_features.samplerAnisotropy;
	m_sampler_anisotropy = supported_features.samplerAnisotropy;
	logger::info("Sampler anisotropy %s", m_sampler_anisotropy ? "enabled" : "not supported");

	add_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

	VkDeviceCreateInfo device_create_info = {};
	device_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	device_create_info.pNext = features;
	device_create_info.pEnabledFeatures = &core_features;
	device_create_info.pQueueCreateInfos = &queue_create_info;
	device_create_info.queueCreateInfoCount = 1;
	device_create_info.enabledExtensionCount = m_extensions.size();
	device_create_info.ppEnabledExtensionNames = m_extensions.data();

	VULKAN_ASSERT_SUCCESS(vkCreateDevice(m_physical.m_handle, &device_create_info, nullptr, &m_logical.m_handle));
}

} /* namespace vulkan */
