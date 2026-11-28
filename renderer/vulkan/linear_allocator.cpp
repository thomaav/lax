#include <utils/util.h>

#include "linear_allocator.h"

namespace vulkan
{

linear_allocator::~linear_allocator()
{
	if (nullptr != m_data)
	{
		m_buffer.unmap();
	}
}

void linear_allocator::build(VmaAllocator allocator, VkBufferUsageFlags usage, VkDeviceSize capacity,
                             VkDeviceSize alignment)
{
	m_buffer.build(allocator, usage, capacity, buffer_memory::cpu_to_gpu);
	m_data = (u8 *)m_buffer.map();
	m_alignment = alignment;
	m_offset = 0;
}

linear_allocation linear_allocator::allocate(VkDeviceSize size)
{
	const VkDeviceSize offset = (m_offset + m_alignment - 1) & ~(m_alignment - 1);
	assert_if(offset + size > m_buffer.m_size, "Linear allocator out of memory (%llu bytes)",
	          (unsigned long long)m_buffer.m_size);
	m_offset = offset + size;

	return { .m_buffer = m_buffer.m_handle, .m_offset = offset, .m_data = m_data + offset };
}

void linear_allocator::flush()
{
	if (m_offset > 0)
	{
		m_buffer.flush(0, m_offset);
	}
}

void linear_allocator::reset()
{
	m_offset = 0;
}

} /* namespace vulkan */
