// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/util.h>

#include "context.h"
#include "util.h"

namespace vulkan
{

static constexpr VkDeviceSize uniform_allocator_capacity = 1024 * 1024;

context::~context()
{
	if (VK_NULL_HANDLE == m_device.m_logical.m_handle)
	{
		return;
	}

	m_device.wait();
	for (frame &frame : m_frames)
	{
		run_deferred_destroys(frame);
	}
}

void context::add_instance_extension(const char *extension)
{
	m_instance.add_extension(extension);
}

void context::add_device_extension(const char *extension)
{
	m_device.add_extension(extension);
}

void context::build(u32 frames_in_flight)
{
	assert_if(frames_in_flight == 0, "At least one frame in flight is required");

	/* Initialize loading. */
	VULKAN_ASSERT_SUCCESS(volkInitialize());

	m_device.add_extension(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);

	/* Instance initialization. */
	m_window.init();
	m_instance.build(m_window);
	m_wsi.build_surface(m_window, m_instance);

	/* Device initialization. */
	m_device.build(m_instance, m_wsi.m_surface.handle);
	m_wsi.build_swapchain(m_device);
	m_queue.build(m_device);

	/* Resource management initialization. */
	m_resource_allocator.build(m_instance, m_device);
	m_immediate_command_pool.build(m_device);

	m_frames = std::vector<frame>(frames_in_flight);
	for (frame &frame : m_frames)
	{
		frame.m_command_pool.build(m_device);
		frame.m_command_buffer.build(m_device, frame.m_command_pool);
		frame.m_uniform_allocator.build(m_resource_allocator.m_allocator, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		                                uniform_allocator_capacity,
		                                m_device.m_physical.m_properties.limits.minUniformBufferOffsetAlignment);
		frame.m_command_buffer.set_uniform_allocator(frame.m_uniform_allocator);
		frame.m_fence.build(m_device);
		frame.m_acquire_semaphore.build(m_device);
	}
}

void context::begin_frame()
{
	m_frame_index = (m_frame_index + 1) % m_frames.size();
	frame &frame = get_current_frame();

	frame.m_fence.wait();
	run_deferred_destroys(frame);
	frame.m_uniform_allocator.reset();
	frame.m_command_pool.reset();
	frame.m_command_buffer.begin();
}

command_buffer &context::get_command_buffer()
{
	return get_current_frame().m_command_buffer;
}

void context::end_frame(texture &frame_texture)
{
	frame &frame = get_current_frame();
	command_buffer &command_buffer = frame.m_command_buffer;

	u32 image_index = 0;
	m_wsi.acquire_image(frame.m_acquire_semaphore, &image_index);
	image &swapchain_image = *m_wsi.m_swapchain.m_images[image_index];
	semaphore &present_semaphore = *m_wsi.m_swapchain.m_present_semaphores[image_index];

	/* Copy the frame to the swapchain. The submission waits for the acquire at the transfer stage, so the first
	 * barrier on the swapchain image must start there to be ordered after the acquire. Its old contents can be
	 * discarded since the copy overwrites all of it. */
	command_buffer.memory_barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
	                              VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
	command_buffer.transition_image_layout(swapchain_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
	                                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_NONE,
	                                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

	VkImageCopy copy_info = {};
	copy_info.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy_info.srcSubresource.mipLevel = 0;
	copy_info.srcSubresource.baseArrayLayer = 0;
	copy_info.srcSubresource.layerCount = 1;
	copy_info.srcOffset = { 0, 0, 0 };
	copy_info.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy_info.dstSubresource.mipLevel = 0;
	copy_info.dstSubresource.baseArrayLayer = 0;
	copy_info.dstSubresource.layerCount = 1;
	copy_info.dstOffset = { 0, 0, 0 };
	copy_info.extent = { frame_texture.m_image.m_info.m_width, frame_texture.m_image.m_info.m_height, 1 };
	vkCmdCopyImage(command_buffer.m_handle, frame_texture.m_image.m_handle, VK_IMAGE_LAYOUT_GENERAL,
	               swapchain_image.m_handle, VK_IMAGE_LAYOUT_GENERAL, 1, &copy_info);

	command_buffer.transition_image_layout(swapchain_image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
	                                       VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
	                                       VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
	command_buffer.end();

	frame.m_uniform_allocator.flush();
	frame.m_fence.reset();
	m_queue.submit(command_buffer, frame.m_acquire_semaphore, VK_PIPELINE_STAGE_TRANSFER_BIT, present_semaphore,
	               frame.m_fence);
	m_queue.present(present_semaphore, m_wsi, image_index);
}

u32 context::get_frames_in_flight() const
{
	return (u32)m_frames.size();
}

void context::defer_destroy(std::function<void()> destroy)
{
	get_current_frame().m_deferred_destroys.push_back(std::move(destroy));
}

context::frame &context::get_current_frame()
{
	return m_frames[m_frame_index];
}

void context::run_deferred_destroys(frame &frame)
{
	for (std::function<void()> &destroy : frame.m_deferred_destroys)
	{
		destroy();
	}
	frame.m_deferred_destroys.clear();
}

} /* namespace vulkan */
