#pragma once

#include <renderer/render_graph.h>

#include "log.h"
#include "scene.h"
#include "settings.h"
#include "ui.h"

class editor
{
public:
	editor() = default;
	~editor();

	editor(const editor &) = delete;
	editor operator=(const editor &) = delete;

	void build();
	void update();
	void draw();

	vulkan::context m_context = {};
	render_graph m_render_graph{ m_context };
	settings m_settings = {};
	scene m_scene = {};
	/* Tone maps the lit scene for display, see draw(). */
	vulkan::pipeline m_tonemap_pipeline = {};
	/* Anti-aliases the tone mapped image, when settings::post_anti_aliasing asks for it. */
	vulkan::pipeline m_fxaa_pipeline = {};
	/* Bilinear and clamped to the edge, for full screen passes that sample around each pixel. */
	vulkan::sampler m_post_process_sampler = {};
	ui m_ui = {};
	console_logger m_logger = {};

private:
	void build_default_settings();
};
