#include <algorithm>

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

/* Loads the existing contents, so reads them too. */
render_texture &render_pass::add_color_texture(std::string_view name)
{
	return add_texture_access(m_render_graph.get_render_texture(name), VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
	                          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
	                          VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}

/* Blending also reads the attachment. */
render_texture &render_pass::add_color_texture(std::string_view name, const render_texture_info &info)
{
	return add_texture_access(m_render_graph.get_render_texture(name, info), VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
	                          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
	                          VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}

/* Depth is tested and written before and after the fragment shader, depending on whether it can run early. */
render_texture &render_pass::add_depth_stencil_texture(std::string_view name, const render_texture_info &info)
{
	return add_texture_access(
	    m_render_graph.get_render_texture(name, info), VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
	    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
	    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
}

/* Multisample resolves happen in the color attachment output stage, as color attachment writes. */
render_texture &render_pass::add_resolve_texture(std::string_view name, const render_texture_info &info)
{
	return add_texture_access(m_render_graph.get_render_texture(name, info), VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
	                          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
}

render_texture &render_pass::add_sampled_texture(std::string_view name, VkPipelineStageFlags2 stage)
{
	return add_texture_access(m_render_graph.get_render_texture(name), VK_IMAGE_USAGE_SAMPLED_BIT, stage,
	                          VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

render_texture &render_pass::add_transfer_src_texture(std::string_view name)
{
	return add_texture_access(m_render_graph.get_render_texture(name), VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
	                          VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
}

render_texture &render_pass::add_transfer_dst_texture(std::string_view name, const render_texture_info &info)
{
	return add_texture_access(m_render_graph.get_render_texture(name, info), VK_IMAGE_USAGE_TRANSFER_DST_BIT,
	                          VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
}

render_texture &render_pass::add_texture_access(render_texture &texture, VkImageUsageFlags usage,
                                                VkPipelineStageFlags2 stage, VkAccessFlags2 access)
{
	texture.m_usage |= usage;
	/* One access per texture, covering everything the pass does with it. */
	auto existing = std::find_if(m_texture_accesses.begin(), m_texture_accesses.end(),
	                             [&texture](const render_texture_access &a) { return a.texture == &texture; });
	if (existing != m_texture_accesses.end())
	{
		existing->stage |= stage;
		existing->access |= access;
	}
	else
	{
		m_texture_accesses.push_back({ .texture = &texture, .stage = stage, .access = access });
	}
	return texture;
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
	m_execution_order.clear();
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
		assert_if(!render_texture->m_info.has_value(), "Render texture %s is used, but no pass creates it",
		          name.c_str());
		auto previous = m_previous_render_textures.find(name);
		if (previous != m_previous_render_textures.end() && previous->second->m_texture &&
		    previous->second->m_info == render_texture->m_info && previous->second->m_usage == render_texture->m_usage)
		{
			render_texture->m_texture = std::move(previous->second->m_texture);
			render_texture->m_sync = previous->second->m_sync;
			continue;
		}

		render_texture->m_texture = make_uref<vulkan::texture>();
		render_texture->m_texture->build(m_context, { .m_format = render_texture->m_info->format,
		                                              .m_width = render_texture->m_info->width,
		                                              .m_height = render_texture->m_info->height,
		                                              .m_usage = render_texture->m_usage,
		                                              .m_layers = render_texture->m_info->layers,
		                                              .m_sample_count = render_texture->m_info->sample_count });
	}

	release_textures(m_previous_render_textures);
	order_render_passes();
	plan_barriers();
}

static constexpr VkAccessFlags2 write_access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                                    VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                                                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;

bool render_texture_access::is_write() const
{
	return (access & write_access_mask) != 0;
}

void render_graph::plan_barriers()
{
	for (render_pass *pass : m_execution_order)
	{
		pass->m_barriers.clear();
		for (render_texture_access &access : pass->m_texture_accesses)
		{
			render_texture::sync_state &sync = access.texture->m_sync;
			const vulkan::image &image = access.texture->m_texture->m_image;
			/* Layouts stay GENERAL, so barriers only order the accesses and make writes visible. */
			VkImageMemoryBarrier2 barrier = {
				.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
				.pNext = nullptr,
				.srcStageMask = VK_PIPELINE_STAGE_2_NONE,
				.srcAccessMask = VK_ACCESS_2_NONE,
				.dstStageMask = access.stage,
				.dstAccessMask = access.access,
				.oldLayout = VK_IMAGE_LAYOUT_GENERAL,
				.newLayout = VK_IMAGE_LAYOUT_GENERAL,
				.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
				.image = image.m_handle,
				.subresourceRange = image.get_subresource_range(),
			};

			bool needed = false;
			if (!sync.initialized)
			{
				/* A new image has no contents to keep, it only needs moving to GENERAL. */
				barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
				needed = true;
				sync.initialized = true;
			}
			else if (access.is_write())
			{
				/* Overwriting: wait for the previous write, so the writes land in order, and for the reads since, so
				 * they see the old contents. */
				barrier.srcStageMask = sync.write_stage | sync.read_stage;
				barrier.srcAccessMask = sync.write_access;
				needed = barrier.srcStageMask != VK_PIPELINE_STAGE_2_NONE;
			}
			else
			{
				/* Reading: wait for the last write, unless an earlier barrier already made it visible to these
				 * stages and accesses. */
				const bool visible = (access.stage & ~sync.read_stage) == 0 && (access.access & ~sync.read_access) == 0;
				barrier.srcStageMask = sync.write_stage;
				barrier.srcAccessMask = sync.write_access;
				needed = !visible && sync.write_stage != VK_PIPELINE_STAGE_2_NONE;
			}
			access.barrier = needed;
			if (needed)
			{
				pass->m_barriers.push_back(barrier);
			}

			if (access.is_write())
			{
				sync.write_stage = access.stage;
				sync.write_access = access.access & write_access_mask;
				sync.read_stage = VK_PIPELINE_STAGE_2_NONE;
				sync.read_access = VK_ACCESS_2_NONE;
			}
			else
			{
				sync.read_stage |= access.stage;
				sync.read_access |= access.access;
			}
		}
	}
}

void render_graph::order_render_passes()
{
	/* Which passes must run before which, by index into m_render_passes. */
	const size_t pass_count = m_render_passes.size();
	std::vector<std::vector<size_t>> dependents(pass_count);
	std::vector<u32> dependency_count(pass_count, 0);
	auto add_dependency = [&](size_t before, size_t after)
	{
		dependents[before].push_back(after);
		++dependency_count[after];
	};

	/* Writers chain in declaration order, and the last one comes before every pass that only reads. */
	std::unordered_map<const render_texture *, std::vector<size_t>> writers = {};
	std::unordered_map<const render_texture *, std::vector<size_t>> readers = {};
	for (size_t pass_idx = 0; pass_idx < pass_count; ++pass_idx)
	{
		for (const render_texture_access &access : m_render_passes[pass_idx]->m_texture_accesses)
		{
			(access.is_write() ? writers : readers)[access.texture].push_back(pass_idx);
		}
	}
	for (const auto &[texture, texture_writers] : writers)
	{
		for (size_t i = 1; i < texture_writers.size(); ++i)
		{
			add_dependency(texture_writers[i - 1], texture_writers[i]);
		}
		if (auto texture_readers = readers.find(texture); texture_readers != readers.end())
		{
			for (size_t reader : texture_readers->second)
			{
				add_dependency(texture_writers.back(), reader);
			}
		}
	}

	/* Repeatedly run a pass whose dependencies have all run. Prefer one that doesn't depend on the pass just run, so
	 * the GPU can overlap the two instead of waiting at a barrier between them. Otherwise, the earliest declared. */
	m_execution_order.clear();
	std::vector<bool> scheduled(pass_count, false);
	size_t previous = pass_count;
	while (m_execution_order.size() < pass_count)
	{
		size_t next = pass_count;
		bool next_waits = true;
		for (size_t pass_idx = 0; pass_idx < pass_count; ++pass_idx)
		{
			if (scheduled[pass_idx] || dependency_count[pass_idx] != 0)
			{
				continue;
			}
			const bool waits = previous != pass_count &&
			                   std::find(dependents[previous].begin(), dependents[previous].end(), pass_idx) !=
			                       dependents[previous].end();
			if (next == pass_count || (next_waits && !waits))
			{
				next = pass_idx;
				next_waits = waits;
			}
		}
		assert_if(next == pass_count, "Render passes depend on each other in a cycle");
		previous = next;
		scheduled[next] = true;
		m_execution_order.push_back(m_render_passes[next].get());
		for (size_t dependent : dependents[next])
		{
			--dependency_count[dependent];
		}
	}
}

void render_graph::execute(vulkan::command_buffer &cmd_buf)
{
	for (render_pass *render_pass : m_execution_order)
	{
		if (!render_pass->m_barriers.empty())
		{
			cmd_buf.image_barriers(render_pass->m_barriers);
		}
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
	if (it == m_render_textures.end())
	{
		it = m_render_textures.emplace(name, make_uref<render_texture>()).first;
		it->second->m_name = name;
	}
	return *it->second;
}

render_texture &render_graph::get_render_texture(std::string_view name, const render_texture_info &info)
{
	render_texture &texture = get_render_texture(name);
	if (!texture.m_info.has_value())
	{
		texture.m_info = info;
	}
	assert_if(*texture.m_info != info, "Existing render texture %.*s info differs", (int)name.size(), name.data());
	return texture;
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
