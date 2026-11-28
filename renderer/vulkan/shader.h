#pragma once

#include <vector>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include "device.h"

namespace vulkan
{

struct shader_resource_binding
{
	u32 set;
	u32 binding;
	VkDescriptorType type;
};

class shader_module
{
public:
	shader_module() = default;
	~shader_module();

	shader_module(const shader_module &) = delete;
	shader_module operator=(const shader_module &) = delete;

	void build(device &device, VkShaderStageFlagBits stage, const char *filename);
	VkPipelineShaderStageCreateInfo get_pipeline_shader_stage_create_info() const;

	VkShaderModule m_handle = {};
	VkShaderStageFlagBits m_stage = {};

	VkVertexInputBindingDescription m_vbd = {};
	std::vector<VkVertexInputAttributeDescription> m_vads = {};
	std::vector<shader_resource_binding> m_resource_bindings = {};
	u32 m_push_constants_size = 0;

private:
	void reflect(std::vector<u32> &binary);

	device *m_device = nullptr;
};

} /* namespace vulkan */
