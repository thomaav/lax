#include <renderer/vulkan/buffer.h>
#include <renderer/vulkan/command_buffer.h>
#include <renderer/vulkan/context.h>
#include <renderer/vulkan/image.h>

#include "render_graph.h"

render_pass::render_pass(render_graph &rg, std::string_view name)
    : m_name(name)
    , m_render_graph(rg)
{
}

void render_pass::execute(vulkan::command_buffer &cmd_buf)
{
	m_execution_function(cmd_buf);
}

render_buffer &render_pass::add_buffer(std::string_view name)
{
	return m_render_graph.get_render_buffer(name);
}

render_texture &render_pass::add_color_texture(std::string_view name)
{
	m_read_textures.emplace_back(name);
	m_written_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name);
	rt.m_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	return rt;
}

render_texture &render_pass::add_color_texture(std::string_view name, const render_texture_info &info)
{
	m_written_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name, info);
	rt.m_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	return rt;
}

render_texture &render_pass::add_depth_stencil_texture(std::string_view name, const render_texture_info &info)
{
	m_written_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name, info);
	rt.m_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	return rt;
}

render_texture &render_pass::add_resolve_texture(std::string_view name, const render_texture_info &info)
{
	m_written_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name, info);
	rt.m_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	return rt;
}

render_texture &render_pass::add_sampled_texture(std::string_view name)
{
	m_read_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name);
	rt.m_usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
	return rt;
}

render_texture &render_pass::add_transfer_src_texture(std::string_view name)
{
	m_read_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name);
	rt.m_usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	return rt;
}

render_texture &render_pass::add_transfer_dst_texture(std::string_view name, const render_texture_info &info)
{
	m_written_textures.emplace_back(name);

	render_texture &rt = m_render_graph.get_render_texture(name, info);
	rt.m_usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	return rt;
}

void render_pass::set_execution(std::function<void(vulkan::command_buffer &)> f)
{
	m_execution_function = std::move(f);
}

render_graph::render_graph(vulkan::context &context)
    : m_context(context)
{
}

render_graph::~render_graph()
{
	release_textures(m_render_textures);
	release_textures(m_previous_render_textures);
}

void render_graph::reset()
{
	m_render_passes.clear();
	m_render_buffers.clear();
	release_textures(m_previous_render_textures);
	m_previous_render_textures = std::move(m_render_textures);
	m_render_textures.clear();
}

void render_graph::compile()
{
	for (auto &[name, render_texture] : m_render_textures)
	{
		auto previous = m_previous_render_textures.find(name);
		if (previous != m_previous_render_textures.end() && previous->second->m_texture &&
		    previous->second->m_info == render_texture->m_info && previous->second->m_usage == render_texture->m_usage)
		{
			render_texture->m_texture = std::move(previous->second->m_texture);
			continue;
		}

		render_texture->m_texture = make_uref<vulkan::texture>();
		render_texture->m_texture->build(m_context, { .m_format = render_texture->m_info.format,
		                                              .m_width = render_texture->m_info.width,
		                                              .m_height = render_texture->m_info.height,
		                                              .m_usage = render_texture->m_usage,
		                                              .m_sample_count = render_texture->m_info.sample_count });
	}

	release_textures(m_previous_render_textures);
}

void render_graph::execute(vulkan::command_buffer &cmd_buf)
{
	for (const auto &[_, render_texture] : m_render_textures)
	{
		vulkan::image &image = render_texture->m_texture->m_image;
		if (!image.m_initialized)
		{
			cmd_buf.initialize_image(image, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
			                         VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
		}
	}

	for (const uref<render_pass> &render_pass : m_render_passes)
	{
		cmd_buf.memory_barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
		                       VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
		                       VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
		render_pass->execute(cmd_buf);
	}
}

void render_graph::release_textures(render_graph_map<uref<render_texture>> &render_textures)
{
	for (auto &[_, render_texture] : render_textures)
	{
		if (render_texture->m_texture)
		{
			m_context.defer_destroy(std::move(render_texture->m_texture));
		}
	}
	render_textures.clear();
}

render_pass &render_graph::add_render_pass(std::string_view name)
{
	return *m_render_passes.emplace_back(make_uref<render_pass>(*this, name));
}

render_texture &render_graph::get_render_texture(std::string_view name)
{
	auto it = m_render_textures.find(name);
	assert_if(it == m_render_textures.end(), "Requested texture %.*s does not exist", (int)name.size(), name.data());
	return *it->second;
}

render_texture &render_graph::get_render_texture(std::string_view name, const render_texture_info &info)
{
	auto it = m_render_textures.find(name);
	if (it == m_render_textures.end())
	{
		it = m_render_textures.emplace(name, make_uref<render_texture>()).first;
		it->second->m_info = info;
	}
	assert_if(it->second->m_info != info, "Existing render texture %.*s info differs", (int)name.size(), name.data());
	return *it->second;
}

render_buffer &render_graph::get_render_buffer(std::string_view name)
{
	auto it = m_render_buffers.find(name);
	if (it == m_render_buffers.end())
	{
		it = m_render_buffers.emplace(name, make_uref<render_buffer>()).first;
	}
	return *it->second;
}
