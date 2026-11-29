#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#pragma clang diagnostic pop
// clang-format on

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <utils/type.h>

class render_graph;

namespace vulkan
{
class buffer;
class texture;
class command_buffer;
class context;
}

struct render_graph_string_hash
{
	using is_transparent = void;
	size_t operator()(std::string_view string) const
	{
		return std::hash<std::string_view>{}(string);
	}
};
template <typename T>
using render_graph_map = std::unordered_map<std::string, T, render_graph_string_hash, std::equal_to<>>;

class render_resource
{
public:
	virtual ~render_resource() = default;
};

struct render_buffer_info
{
	auto operator<=>(const render_buffer_info &) const = default;
};

class render_buffer : public render_resource
{
public:
	render_buffer() = default;
	~render_buffer() = default;

	render_buffer(render_buffer &) = delete;
	render_buffer operator=(const render_buffer &) = delete;

	render_buffer_info m_info = {};
};

struct render_texture_info
{
	auto operator<=>(const render_texture_info &) const = default;

	VkFormat format;
	u32 width;
	u32 height;
	VkSampleCountFlagBits sample_count = VK_SAMPLE_COUNT_1_BIT;
	/* More than one makes an array texture, with a view of each layer to render into. Barriers cover all layers. */
	u32 layers = 1;
};

class render_texture : public render_resource
{
public:
	render_texture() = default;
	~render_texture() = default;

	render_texture(render_texture &) = delete;
	render_texture operator=(const render_texture &) = delete;

	/* Given by the passes that create it, so a pass that only reads it may be declared before them. */
	std::string m_name = {};
	std::optional<render_texture_info> m_info = {};
	VkImageUsageFlags m_usage = {};
	uref<vulkan::texture> m_texture = {};

	/* How the physical texture was last used, to decide the barrier before its next use. Kept across frames with the
	 * physical texture, since each frame's first use must wait for the previous frame's last. */
	struct sync_state
	{
		bool initialized = false;
		VkPipelineStageFlags2 write_stage = VK_PIPELINE_STAGE_2_NONE;
		VkAccessFlags2 write_access = VK_ACCESS_2_NONE;
		/* Reads since the last write, which the write has already been made visible to. */
		VkPipelineStageFlags2 read_stage = VK_PIPELINE_STAGE_2_NONE;
		VkAccessFlags2 read_access = VK_ACCESS_2_NONE;
	};
	sync_state m_sync = {};
};

/* How a pass uses a texture: the pipeline stages that touch it, and how. */
struct render_texture_access
{
	render_texture *texture;
	VkPipelineStageFlags2 stage;
	VkAccessFlags2 access;
	/* Whether compile() placed a barrier for this access before the pass. */
	bool barrier = false;

	bool is_write() const;
};

class render_pass
{
	friend class render_graph;

public:
	render_pass(render_graph &rg, std::string_view name);
	~render_pass() = default;

	render_pass(render_pass &) = delete;
	render_pass operator=(const render_pass &) = delete;

	void execute(vulkan::command_buffer &cmd_buf);

	render_buffer &add_buffer(std::string_view name);

	render_texture &add_color_texture(std::string_view name);
	render_texture &add_color_texture(std::string_view name, const render_texture_info &info);
	render_texture &add_depth_stencil_texture(std::string_view name, const render_texture_info &info);
	render_texture &add_resolve_texture(std::string_view name, const render_texture_info &info);
	render_texture &add_sampled_texture(std::string_view name,
	                                    VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
	render_texture &add_transfer_src_texture(std::string_view name);
	render_texture &add_transfer_dst_texture(std::string_view name, const render_texture_info &info);

	void set_execution(std::function<void(vulkan::command_buffer &)> f);

	/* Barriers recorded before the pass, decided by compile(). */
	const std::vector<render_texture_access> &get_texture_accesses() const
	{
		return m_texture_accesses;
	}
	size_t get_barrier_count() const
	{
		return m_barriers.size();
	}

	const std::string m_name;

private:
	render_texture &add_texture_access(render_texture &texture, VkImageUsageFlags usage, VkPipelineStageFlags2 stage,
	                                   VkAccessFlags2 access);

	/* Execution. */
	render_graph &m_render_graph;
	std::function<void(vulkan::command_buffer &)> m_execution_function;

	/* Resources. */
	std::vector<render_texture_access> m_texture_accesses = {};
	std::vector<VkImageMemoryBarrier2> m_barriers = {};
};

/* Passes and resources are declared anew every frame, between reset() and compile(). The physical resources behind
 * them persist across frames, and are only recreated when their declaration changes.
 *
 * compile() orders the passes by how they use textures: passes that write a texture run in the order they were
 * declared, and all of them before any pass that only reads it, wherever that pass was declared. Independent passes
 * are moved between dependent ones where possible, to give the GPU work to overlap. It then places
 * barriers only where a pass uses a texture in a way that conflicts with its previous use, so passes that don't
 * share textures can overlap on the GPU. */
class render_graph
{
public:
	render_graph(vulkan::context &context);
	~render_graph();

	render_graph(const render_graph &) = delete;
	render_graph operator=(const render_graph &) = delete;

	void reset();
	void compile();
	void execute(vulkan::command_buffer &cmd_buf);

	/* Render pass API. */
	render_pass &add_render_pass(std::string_view name);

	/* Resource API. */
	render_texture &get_render_texture(std::string_view name);
	render_texture &get_render_texture(std::string_view name, const render_texture_info &info);
	render_buffer &get_render_buffer(std::string_view name);

	/* The order compile() chose for this frame's passes. */
	const std::vector<render_pass *> &get_execution_order() const
	{
		return m_execution_order;
	}

private:
	void release_textures(render_graph_map<uref<render_texture>> &render_textures);
	void order_render_passes();
	void plan_barriers();

	vulkan::context &m_context;

	/* Render passes, in declaration order. */
	std::vector<uref<render_pass>> m_render_passes = {};
	std::vector<render_pass *> m_execution_order = {};

	/* Resources declared this frame. */
	render_graph_map<uref<render_buffer>> m_render_buffers = {};
	render_graph_map<uref<render_texture>> m_render_textures = {};

	/* Resources declared last frame, kept until compile() can reuse their physical resources. */
	render_graph_map<uref<render_texture>> m_previous_render_textures = {};
};
