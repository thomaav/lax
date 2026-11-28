#include <string.h>

#include <utils/util.h>

#include "buffer.h"
#include "command_buffer.h"
#include "context.h"
#include "util.h"

namespace vulkan
{

buffer::~buffer()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vmaDestroyBuffer(m_allocator, m_handle, m_allocation);
	}
}

buffer::buffer(buffer &&o) noexcept
    : m_handle(o.m_handle)
    , m_size(o.m_size)
    , m_memory(o.m_memory)
    , m_allocator(o.m_allocator)
    , m_allocation(o.m_allocation)
{
	o.m_handle = VK_NULL_HANDLE;
	o.m_size = 0;
	o.m_allocator = VK_NULL_HANDLE;
	o.m_allocation = VK_NULL_HANDLE;
}

buffer &buffer::operator=(buffer &&o) noexcept
{
	if (this != &o)
	{
		m_handle = o.m_handle;
		m_size = o.m_size;
		m_memory = o.m_memory;
		m_allocator = o.m_allocator;
		m_allocation = o.m_allocation;

		o.m_handle = VK_NULL_HANDLE;
		o.m_size = 0;
		o.m_allocator = VK_NULL_HANDLE;
		o.m_allocation = VK_NULL_HANDLE;
	}
	return *this;
}

void buffer::build(VmaAllocator allocator, VkBufferUsageFlags usage, VkDeviceSize size, buffer_memory memory)
{
	m_allocator = allocator;
	m_size = size;
	m_memory = memory;

	VmaAllocationCreateInfo alloc_create_info = {};
	switch (memory)
	{
	case buffer_memory::gpu_only:
		usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		alloc_create_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
		break;
	case buffer_memory::cpu_to_gpu:
		/* Write-combined, and device local when the whole of VRAM is host visible (resizable BAR). */
		alloc_create_info.usage = VMA_MEMORY_USAGE_AUTO;
		alloc_create_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
		break;
	case buffer_memory::gpu_to_cpu:
		alloc_create_info.usage = VMA_MEMORY_USAGE_AUTO;
		alloc_create_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
		break;
	}

	VkBufferCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	create_info.size = size;
	create_info.usage = usage;

	VULKAN_ASSERT_SUCCESS(
	    vmaCreateBuffer(allocator, &create_info, &alloc_create_info, &m_handle, &m_allocation, nullptr));
}

void buffer::upload(context &context, const void *data, VkDeviceSize size)
{
	assert_if(buffer_memory::gpu_only != m_memory, "Only gpu_only buffers are uploaded, others are mapped");

	buffer staging_buffer =
	    context.m_resource_allocator.allocate_buffer(VK_BUFFER_USAGE_TRANSFER_SRC_BIT, size, buffer_memory::cpu_to_gpu);
	staging_buffer.fill(data, size);

	command_buffer command_buffer = {};
	command_buffer.build(context.m_device, context.m_immediate_command_pool);
	command_buffer.begin();
	const VkBufferCopy region = { .srcOffset = 0, .dstOffset = 0, .size = size };
	vkCmdCopyBuffer(command_buffer.m_handle, staging_buffer.m_handle, m_handle, 1, &region);
	command_buffer.memory_barrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
	                              VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
	command_buffer.end();
	context.m_queue.submit_and_wait(command_buffer);
}

void buffer::fill(const void *data, VkDeviceSize size)
{
	assert_if(buffer_memory::cpu_to_gpu != m_memory, "Only cpu_to_gpu buffers can be filled from the CPU");
	memcpy(map(), data, size);
	flush(0, size);
	unmap();
}

void *buffer::map()
{
	assert_if(buffer_memory::gpu_only == m_memory, "gpu_only buffers cannot be mapped");
	void *content = nullptr;
	VULKAN_ASSERT_SUCCESS(vmaMapMemory(m_allocator, m_allocation, &content));
	return content;
}

void buffer::unmap()
{
	vmaUnmapMemory(m_allocator, m_allocation);
}

void buffer::flush(VkDeviceSize offset, VkDeviceSize size)
{
	VULKAN_ASSERT_SUCCESS(vmaFlushAllocation(m_allocator, m_allocation, offset, size));
}

void buffer::invalidate(VkDeviceSize offset, VkDeviceSize size)
{
	VULKAN_ASSERT_SUCCESS(vmaInvalidateAllocation(m_allocator, m_allocation, offset, size));
}

} /* namespace vulkan */
