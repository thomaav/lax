#pragma once

#include <unordered_map>
#include <vector>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include <utils/util.h>

#include "descriptor_set.h"
#include "device.h"
#include "shader.h"

namespace vulkan
{

class context;

class pipeline_layout
{
public:
	pipeline_layout() = default;
	~pipeline_layout();

	pipeline_layout(const pipeline_layout &) = delete;
	pipeline_layout operator=(const pipeline_layout &) = delete;

	void add_shader(const shader_module &shader);
	void add_binding(u32 binding, VkDescriptorType type);
	void build(device &device);

	/* Resources are visible to all stages, so layouts with the same resources are compatible and descriptors or push
	 * constants set for one pipeline stay bound when another is bound. */
	static constexpr VkShaderStageFlags resource_stages = VK_SHADER_STAGE_ALL;
	/* Layouts are only compatible with identical push constant ranges, so every layout declares the full range Vulkan
	 * guarantees, however much its shaders use. */
	static constexpr u32 max_push_constants_size = 128;

	VkPipelineLayout m_handle = {};
	u32 m_push_constants_size = 0;

private:
	VkDevice m_device_handle = {};
	std::vector<shader_resource_binding> m_resource_bindings = {};
	descriptor_set_layout m_dset_layout = {};
};

class pipeline
{
public:
	pipeline();
	~pipeline();

	pipeline(const pipeline &) = delete;
	pipeline operator=(const pipeline &) = delete;

	void add_shader(device &device, VkShaderStageFlagBits stage, const char *path);
	void add_shader(const ref<shader_module> &shader);
	/* Declares a binding the shaders may not use, so that pipelines drawn together can share a layout and the
	 * descriptors pushed for one stay bound for the next. Must be called before build(). */
	void add_binding(u32 binding, VkDescriptorType type);

	void set_sample_count(VkSampleCountFlagBits sample_count);
	void set_topology(VkPrimitiveTopology topology);
	void set_cull_mode(VkCullModeFlags cull_mode);
	/* The cull mode must then be set with command_buffer::set_cull_mode() after binding the pipeline. */
	void set_dynamic_cull_mode();
	/* Offsets the depth written, e.g. to push shadow casters away from the light. The bias must then be set with
	 * command_buffer::set_depth_bias() after binding the pipeline. */
	void set_dynamic_depth_bias();
	void set_blend_enable(VkBool32 blend_enable);
	/* Alpha only decides sample coverage, so it is not written. */
	void set_alpha_to_coverage(VkBool32 alpha_to_coverage);
	void set_color_format(VkFormat format);
	void set_depth_format(VkFormat format);

	void build(device &device);
	void update(context &context);

	VkPipeline m_handle = {};
	pipeline_layout m_pipeline_layout = {};

private:
	void finalize();

	VkDevice m_device_handle = {};
	std::unordered_map<VkShaderStageFlagBits, ref<shader_module>> m_shader_modules = {};

	VkPipelineVertexInputStateCreateInfo m_vertex_input_info;
	VkPipelineInputAssemblyStateCreateInfo m_input_assembly;
	VkPipelineViewportStateCreateInfo m_viewport_info;
	VkPipelineRasterizationStateCreateInfo m_rasterizer_info;
	VkPipelineMultisampleStateCreateInfo m_multisampling_info;
	VkPipelineDepthStencilStateCreateInfo m_depth_stencil_info;
	VkPipelineColorBlendAttachmentState m_blend_attachment_state;
	VkPipelineColorBlendStateCreateInfo m_blending_info;
	std::vector<VkDynamicState> m_dynamic_states;

	VkPipelineDynamicStateCreateInfo m_dynamic_state_info = {};
	std::vector<VkPipelineShaderStageCreateInfo> m_stage_create_infos = {};

	VkFormat m_color_format = {};
	VkPipelineRenderingCreateInfo m_rendering_info = {};
};

} /* namespace vulkan */
