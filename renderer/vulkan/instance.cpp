#include <algorithm>
#include <cstring>
#include <string_view>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include <utils/log.h>
#include <utils/type.h>
#include <utils/util.h>

#include "instance.h"
#include "util.h"

static VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                     VkDebugUtilsMessageTypeFlagsEXT type,
                                                     const VkDebugUtilsMessengerCallbackDataEXT *callback_data,
                                                     void *user_data)
{
	UNUSED(type);
	UNUSED(user_data);

	if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
	{
		logger::error("%s", callback_data->pMessage);
	}
	else
	{
		logger::warn("%s", callback_data->pMessage);
	}

	return VK_FALSE;
}

namespace vulkan
{

instance::~instance()
{
	if (VK_NULL_HANDLE != m_debug_messenger)
	{
		vkDestroyDebugUtilsMessengerEXT(m_handle, m_debug_messenger, nullptr);
	}
	if (VK_NULL_HANDLE != m_handle)
	{
		vkDestroyInstance(m_handle, nullptr);
	}
}

void instance::add_extension(const char *extension)
{
	m_extensions.push_back(extension);
}

void instance::check_layers_available()
{
#ifdef NDEBUG
	/* Validation checks every Vulkan call on the CPU, which dominates the frame time, so release builds go without. */
	logger::info("Release build, VK_LAYER_KHRONOS_validation disabled");
	return;
#endif
	u32 layer_count = 0;
	vkEnumerateInstanceLayerProperties(&layer_count, nullptr);

	std::vector<VkLayerProperties> available_layers(layer_count);
	vkEnumerateInstanceLayerProperties(&layer_count, available_layers.data());

	bool validation_layer_found = false;
	for (const auto &layer : available_layers)
	{
		if (strcmp("VK_LAYER_KHRONOS_validation", layer.layerName) == 0)
		{
			validation_layer_found = true;
			break;
		}
	}

	if (!validation_layer_found)
	{
		logger::info("VK_LAYER_KHRONOS_validation not available, continuing without");
		return;
	}
	logger::info("VK_LAYER_KHRONOS_validation available, enabling");
	m_layers.push_back("VK_LAYER_KHRONOS_validation");
	m_validation_layer_enabled = true;
}

void instance::check_extensions_available()
{
	if (m_validation_layer_enabled)
	{
		m_extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	}

	u32 instance_extension_count = 0;
	vkEnumerateInstanceExtensionProperties(nullptr, &instance_extension_count, nullptr);

	std::vector<VkExtensionProperties> available_instance_extensions(instance_extension_count);
	vkEnumerateInstanceExtensionProperties(nullptr, &instance_extension_count, available_instance_extensions.data());

	for (auto &extension : m_extensions)
	{
		auto v = std::find_if(
		    available_instance_extensions.begin(), available_instance_extensions.end(),
		    [&extension](const auto &available_extension)
		    { return std::string_view{ extension } == std::string_view{ available_extension.extensionName }; });
		assert_if(v == available_instance_extensions.end(), "Extension %s not found", extension);
	}
}

void instance::setup_debugging()
{
	if (m_validation_layer_enabled)
	{
		VkDebugUtilsMessengerCreateInfoEXT create_info = {};
		create_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
		create_info.messageSeverity =
		    VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		create_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
		                          VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
		                          VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
		create_info.pfnUserCallback = debug_callback;
		create_info.pUserData = nullptr;
		vkCreateDebugUtilsMessengerEXT(m_handle, &create_info, nullptr, &m_debug_messenger);
	}
}

void instance::build(glfw_window &window)
{
	u32 loader_version = VK_API_VERSION_1_0;
	if (vkEnumerateInstanceVersion)
	{
		vkEnumerateInstanceVersion(&loader_version);
	}
	assert_if(loader_version < VK_API_VERSION_1_4, "Vulkan loader does not support Vulkan 1.4");

	VkApplicationInfo application_info = {};
	application_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	application_info.pApplicationName = "lax";
	application_info.pEngineName = "lax";
	application_info.apiVersion = VK_API_VERSION_1_4;

	VkInstanceCreateInfo instance_create_info = {};
	instance_create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instance_create_info.pApplicationInfo = &application_info;
	for (const char *extension : window.get_required_surface_extensions())
	{
		add_extension(extension);
	}
	check_layers_available();
	instance_create_info.enabledLayerCount = m_layers.size();
	instance_create_info.ppEnabledLayerNames = m_layers.data();
	check_extensions_available();
	instance_create_info.enabledExtensionCount = m_extensions.size();
	instance_create_info.ppEnabledExtensionNames = m_extensions.data();

	VULKAN_ASSERT_SUCCESS(vkCreateInstance(&instance_create_info, nullptr, &m_handle));
	volkLoadInstance(m_handle);
	setup_debugging();
}

} /* namespace vulkan */
