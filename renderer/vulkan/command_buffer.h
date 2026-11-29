#pragma once

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include "buffer.h"
#include "device.h"
#include "image.h"
#include "linear_allocator.h"
#include "pipeline.h"

namespace vulkan
{

class command_pool
{
public:
	command_pool() = default;
	~command_pool();

	command_pool(const command_pool &) = delete;
	command_pool operator=(const command_pool &) = delete;

	void build(device &device);
	void reset();

	VkCommandPool m_handle = {};

private:
	VkDevice m_device_handle = {};
};

class command_buffer
{
public:
	command_buffer() = default;
	~command_buffer();

	command_buffer(const command_buffer &) = delete;
	command_buffer operator=(const command_buffer &) = delete;

	void build(device &device, command_pool &command_pool);
	void set_uniform_allocator(linear_allocator &allocator);
	void begin();
	void end();
	void memory_barrier(VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage,
	                    VkAccessFlags2 dst_access);
	/* Records several barriers as one, so they wait together. */
	void image_barriers(const std::vector<VkImageMemoryBarrier2> &barriers);
	void transition_image_layout(const image &image, VkImageLayout old_layout, VkImageLayout new_layout,
	                             VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
	                             VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access);
	void initialize_image(image &image, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access);
	void bind_pipeline(const pipeline &pipeline, VkPipelineBindPoint bind_point);
	void set_cull_mode(VkCullModeFlags cull_mode);
	/* Adds constant_factor times the smallest depth step, plus slope_factor times the triangle's depth slope. */
	void set_depth_bias(float constant_factor, float slope_factor);
	void set_uniform_buffer(u32 binding, const buffer &buffer, VkPipelineBindPoint bind_point);
	void set_uniform_data(u32 binding, const void *data, VkDeviceSize size, VkPipelineBindPoint bind_point);
	template <typename T> void set_uniform_data(u32 binding, const T &data, VkPipelineBindPoint bind_point)
	{
		set_uniform_data(binding, &data, sizeof(T), bind_point);
	}
	void set_texture(u32 binding, const texture &texture, const sampler &sampler, VkPipelineBindPoint bind_point);
	void push_constants(const void *data, u32 size);
	template <typename T> void push_constants(const T &data)
	{
		push_constants(&data, sizeof(T));
	}

	VkCommandBuffer m_handle = {};

private:
	void push_uniform_buffer(u32 binding, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize range,
	                         VkPipelineBindPoint bind_point);

	VkDevice m_device_handle = {};
	VkCommandPool m_command_pool_handle = {};
	const pipeline *m_pipeline = nullptr;
	linear_allocator *m_uniform_allocator = nullptr;
};

} /* namespace vulkan */
