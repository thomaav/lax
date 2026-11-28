#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#include <third_party/vma/include/vk_mem_alloc.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/type.h>

#include "buffer.h"

namespace vulkan
{

struct linear_allocation
{
	VkBuffer m_buffer = VK_NULL_HANDLE;
	VkDeviceSize m_offset = 0;
	void *m_data = nullptr;
};

class linear_allocator
{
public:
	linear_allocator() = default;
	~linear_allocator();

	linear_allocator(const linear_allocator &) = delete;
	linear_allocator operator=(const linear_allocator &) = delete;

	void build(VmaAllocator allocator, VkBufferUsageFlags usage, VkDeviceSize capacity, VkDeviceSize alignment);
	linear_allocation allocate(VkDeviceSize size);
	void flush();
	void reset();

private:
	buffer m_buffer = {};
	u8 *m_data = nullptr;
	VkDeviceSize m_alignment = 1;
	VkDeviceSize m_offset = 0;
};

} /* namespace vulkan */
