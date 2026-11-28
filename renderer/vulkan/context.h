#pragma once

#include <functional>
#include <optional>
#include <vector>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop

#include <platform/window.h>
#include <utils/type.h>

#include "command_buffer.h"
#include "device.h"
#include "fence.h"
#include "instance.h"
#include "linear_allocator.h"
#include "queue.h"
#include "resource_allocator.h"
#include "semaphore.h"
#include "wsi.h"

namespace vulkan
{

class context
{
public:
	static constexpr u32 default_frames_in_flight = 3;

	context() = default;
	~context();

	context(const context &) = delete;
	context operator=(const context &) = delete;

	void add_instance_extension(const char *extension);
	void add_device_extension(const char *extension);

	void build(u32 frames_in_flight = default_frames_in_flight);

	void begin_frame();
	command_buffer &get_command_buffer();
	/* Acquires the image presented by end_frame(), ready to be rendered to as a color attachment. */
	const image_view &acquire_swapchain_image();
	void end_frame();
	u32 get_frames_in_flight() const;

	/* Waits for the GPU and runs all deferred destroys. */
	void wait_idle();

	/* Destroys the resource once the GPU has finished all frames that may be using it. */
	void defer_destroy(std::function<void()> destroy);
	template <typename T> void defer_destroy(uref<T> resource)
	{
		defer_destroy([resource = ref<T>(std::move(resource))]() mutable { resource.reset(); });
	}

	glfw_window m_window = {};
	instance m_instance = {};
	device m_device = {};
	wsi m_wsi = {};
	queue m_queue = {};
	resource_allocator m_resource_allocator = {};

	/* For one-off submissions that block until completion, such as uploads. */
	command_pool m_immediate_command_pool = {};
	sampler m_default_sampler = {};

private:
	struct frame
	{
		command_pool m_command_pool = {};
		command_buffer m_command_buffer = {};
		linear_allocator m_uniform_allocator = {};
		fence m_fence = {};
		semaphore m_acquire_semaphore = {};
		std::vector<std::function<void()>> m_deferred_destroys = {};
	};

	frame &get_current_frame();
	void run_deferred_destroys(frame &frame);

	std::vector<frame> m_frames = {};
	u32 m_frame_index = 0;
	std::optional<u32> m_swapchain_image_index = {};
};

} /* namespace vulkan */
