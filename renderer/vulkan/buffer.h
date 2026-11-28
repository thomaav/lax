#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#include <third_party/vma/include/vk_mem_alloc.h>
#pragma clang diagnostic pop
// clang-format on

#include "device.h"

namespace vulkan
{

class context;

enum class buffer_memory
{
	/* Written once through upload(), then only accessed by the GPU. */
	gpu_only,
	/* Written by the CPU, e.g. every frame or as a staging source, and read by the GPU. */
	cpu_to_gpu,
	/* Written by the GPU and read back by the CPU. */
	gpu_to_cpu,
};

class buffer
{
public:
	buffer() = default;
	~buffer();

	buffer(const buffer &) = delete;
	buffer operator=(const buffer &) = delete;

	buffer(buffer &&o) noexcept;
	buffer &operator=(buffer &&o) noexcept;

	void build(VmaAllocator allocator, VkBufferUsageFlags usage, VkDeviceSize size, buffer_memory memory);

	/* gpu_only. */
	void upload(context &context, const void *data, VkDeviceSize size);

	/* cpu_to_gpu and gpu_to_cpu. */
	void fill(const void *data, VkDeviceSize size);
	void *map();
	void unmap();
	void flush(VkDeviceSize offset, VkDeviceSize size);
	void invalidate(VkDeviceSize offset, VkDeviceSize size);

	VkBuffer m_handle = {};
	VkDeviceSize m_size = 0;
	buffer_memory m_memory = buffer_memory::gpu_only;

private:
	VmaAllocator m_allocator = VK_NULL_HANDLE;
	VmaAllocation m_allocation = VK_NULL_HANDLE;
};

} /* namespace vulkan */
