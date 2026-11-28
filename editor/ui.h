#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <array>
#include <chrono>
#include <optional>

#include <utils/type.h>

namespace vulkan
{
class command_buffer;
class texture;
}

class editor;

/* The slowest frame in each interval of the last few seconds, so short spikes stay visible at any frame rate. */
class frame_time_history
{
public:
	using clock = std::chrono::steady_clock;
	static constexpr std::chrono::milliseconds duration = std::chrono::milliseconds(4000);
	static constexpr u32 bucket_count = 200;

	void add(clock::time_point now, float frame_time_ms);
	/* Index of the oldest bucket, for plotting the buckets from oldest to newest. */
	u32 get_oldest_bucket() const;

	std::array<float, bucket_count> m_max_frame_time_ms = {};

private:
	clock::time_point m_start = clock::now();
	u64 m_newest_bucket = 0;
};

class ui
{
public:
	ui() = default;
	~ui();

	ui(const ui &) = delete;
	ui operator=(const ui &) = delete;

	void build(editor &editor);
	void generate_frame(const vulkan::texture &viewport_texture);
	void draw(vulkan::command_buffer &command_buffer);

private:
	void generate_docking();
	void generate_console();
	void generate_scene();
	void generate_properties();
	void generate_settings();
	void generate_debug();
	void generate_viewport();
	void update_viewport_texture(const vulkan::texture &viewport_texture);

	editor *m_editor = nullptr;
	/* The entity whose properties are shown, picked in the scene tree. */
	std::optional<u64> m_selected_entity = {};

	VkImageView m_viewport_image_view = VK_NULL_HANDLE;
	VkDescriptorSet m_viewport_descriptor_set = VK_NULL_HANDLE;

	std::optional<frame_time_history::clock::time_point> m_last_frame_time = {};
	float m_frame_time_ms = 0.0f;
	frame_time_history m_frame_time_history = {};
};
