#include <cstring>

#include "command_buffer.h"
#include "util.h"

namespace vulkan
{

command_pool::~command_pool()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vkDestroyCommandPool(m_device_handle, m_handle, nullptr);
	}
}

void command_pool::build(device &device)
{
	VkCommandPoolCreateInfo pool_info = {};
	pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	pool_info.queueFamilyIndex = device.m_physical.m_queue_family;
	pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;

	VULKAN_ASSERT_SUCCESS(vkCreateCommandPool(device.m_logical.m_handle, &pool_info, nullptr, &m_handle));

	m_device_handle = device.m_logical.m_handle;
}

void command_pool::reset()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vkResetCommandPool(m_device_handle, m_handle, 0);
	}
}

command_buffer::~command_buffer()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vkFreeCommandBuffers(m_device_handle, m_command_pool_handle, 1, &m_handle);
	}
}

void command_buffer::build(device &device, command_pool &command_pool)
{
	VkCommandBufferAllocateInfo alloc_info = {};
	alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	alloc_info.commandPool = command_pool.m_handle;
	alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	alloc_info.commandBufferCount = 1;

	VULKAN_ASSERT_SUCCESS(vkAllocateCommandBuffers(device.m_logical.m_handle, &alloc_info, &m_handle));

	m_device_handle = device.m_logical.m_handle;
	m_command_pool_handle = command_pool.m_handle;
}

void command_buffer::set_uniform_allocator(linear_allocator &allocator)
{
	m_uniform_allocator = &allocator;
}

void command_buffer::begin()
{
	VkCommandBufferBeginInfo begin_info = {};
	begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	begin_info.pInheritanceInfo = nullptr;

	VULKAN_ASSERT_SUCCESS(vkBeginCommandBuffer(m_handle, &begin_info));
}

void command_buffer::end()
{
	VULKAN_ASSERT_SUCCESS(vkEndCommandBuffer(m_handle));
}

void command_buffer::memory_barrier(VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                                    VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
	const VkMemoryBarrier2 barrier = {
		.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
		.pNext = nullptr,
		.srcStageMask = src_stage,
		.srcAccessMask = src_access,
		.dstStageMask = dst_stage,
		.dstAccessMask = dst_access,
	};
	const VkDependencyInfo dependency_info = {
		.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.pNext = nullptr,
		.dependencyFlags = 0,
		.memoryBarrierCount = 1,
		.pMemoryBarriers = &barrier,
		.bufferMemoryBarrierCount = 0,
		.pBufferMemoryBarriers = nullptr,
		.imageMemoryBarrierCount = 0,
		.pImageMemoryBarriers = nullptr,
	};
	vkCmdPipelineBarrier2(m_handle, &dependency_info);
}

void command_buffer::image_barriers(const std::vector<VkImageMemoryBarrier2> &barriers)
{
	const VkDependencyInfo dependency_info = {
		.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.pNext = nullptr,
		.dependencyFlags = 0,
		.memoryBarrierCount = 0,
		.pMemoryBarriers = nullptr,
		.bufferMemoryBarrierCount = 0,
		.pBufferMemoryBarriers = nullptr,
		.imageMemoryBarrierCount = (u32)barriers.size(),
		.pImageMemoryBarriers = barriers.data(),
	};
	vkCmdPipelineBarrier2(m_handle, &dependency_info);
}

void command_buffer::transition_image_layout(const image &image, VkImageLayout old_layout, VkImageLayout new_layout,
                                             VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                                             VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
	const VkImageMemoryBarrier2 image_barrier = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
		.pNext = nullptr,
		.srcStageMask = src_stage,
		.srcAccessMask = src_access,
		.dstStageMask = dst_stage,
		.dstAccessMask = dst_access,
		.oldLayout = old_layout,
		.newLayout = new_layout,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = image.m_handle,
		.subresourceRange = image.get_subresource_range(),
	};
	const VkDependencyInfo dependency_info = {
		.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.pNext = nullptr,
		.dependencyFlags = 0,
		.memoryBarrierCount = 0,
		.pMemoryBarriers = nullptr,
		.bufferMemoryBarrierCount = 0,
		.pBufferMemoryBarriers = nullptr,
		.imageMemoryBarrierCount = 1,
		.pImageMemoryBarriers = &image_barrier,
	};
	vkCmdPipelineBarrier2(m_handle, &dependency_info);
}

void command_buffer::initialize_image(image &image, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access)
{
	transition_image_layout(image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE,
	                        VK_ACCESS_2_NONE, dst_stage, dst_access);
	image.m_initialized = true;
}

void command_buffer::bind_pipeline(const pipeline &pipeline, VkPipelineBindPoint bind_point)
{
	m_pipeline = &pipeline;
	vkCmdBindPipeline(m_handle, bind_point, pipeline.m_handle);
}

void command_buffer::set_cull_mode(VkCullModeFlags cull_mode)
{
	vkCmdSetCullMode(m_handle, cull_mode);
}

void command_buffer::set_depth_bias(float constant_factor, float slope_factor)
{
	/* A clamp other than 0 needs the depthBiasClamp feature. */
	vkCmdSetDepthBias(m_handle, constant_factor, /* depthBiasClamp = */ 0.0f, slope_factor);
}

void command_buffer::set_uniform_buffer(u32 binding, const buffer &buffer, VkPipelineBindPoint bind_point)
{
	push_uniform_buffer(binding, buffer.m_handle, 0, VK_WHOLE_SIZE, bind_point);
}

void command_buffer::set_uniform_data(u32 binding, const void *data, VkDeviceSize size, VkPipelineBindPoint bind_point)
{
	assert_if(nullptr == m_uniform_allocator, "Command buffer has no uniform allocator");
	const linear_allocation allocation = m_uniform_allocator->allocate(size);
	memcpy(allocation.m_data, data, size);
	push_uniform_buffer(binding, allocation.m_buffer, allocation.m_offset, size, bind_point);
}

void command_buffer::push_uniform_buffer(u32 binding, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize range,
                                         VkPipelineBindPoint bind_point)
{
	VkDescriptorBufferInfo buffer_info = {};
	buffer_info.buffer = buffer;
	buffer_info.offset = offset;
	buffer_info.range = range;

	VkWriteDescriptorSet write = {};
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.pNext = nullptr;
	write.dstSet = 0;
	write.dstBinding = binding;
	write.dstArrayElement = 0;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	write.pBufferInfo = &buffer_info;
	vkCmdPushDescriptorSet(m_handle, bind_point, m_pipeline->m_pipeline_layout.m_handle, 0, 1, &write);
}

void command_buffer::set_texture(u32 binding, const texture &texture, const sampler &sampler,
                                 VkPipelineBindPoint bind_point)
{
	VkDescriptorImageInfo image_info = {};
	image_info.sampler = sampler.m_handle;
	image_info.imageView = texture.m_image_view.m_handle;
	image_info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;

	VkWriteDescriptorSet write = {};
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.pNext = nullptr;
	write.dstSet = 0;
	write.dstBinding = binding;
	write.dstArrayElement = 0;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	write.pImageInfo = &image_info;
	vkCmdPushDescriptorSet(m_handle, bind_point, m_pipeline->m_pipeline_layout.m_handle, 0, 1, &write);
}

void command_buffer::push_constants(const void *data, u32 size)
{
	const pipeline_layout &layout = m_pipeline->m_pipeline_layout;
	assert_if(size > layout.m_push_constants_size, "Push constants exceed the pipeline layout's range");
	vkCmdPushConstants(m_handle, layout.m_handle, pipeline_layout::resource_stages, 0, size, data);
}

} /* namespace vulkan */
