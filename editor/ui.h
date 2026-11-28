#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <utils/type.h>

namespace vulkan
{
class command_buffer;
class texture;
}

class editor;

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
	void generate_settings();
	void generate_debug();
	void generate_viewport();
	void update_viewport_texture(const vulkan::texture &viewport_texture);

	editor *m_editor = nullptr;

	VkImageView m_viewport_image_view = VK_NULL_HANDLE;
	VkDescriptorSet m_viewport_descriptor_set = VK_NULL_HANDLE;
};
