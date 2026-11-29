#include <cmath>
#include <functional>

#include <platform/input.h>

#include "editor.h"

struct tonemap_uniforms
{
	/* Linear scale, 2 to the power of the exposure in stops. */
	float exposure;
	u32 tone_mapper;
	u32 luma_in_alpha;
};

/* Draws one triangle covering all of target, with the pipeline and descriptors set up by bind. Every pixel is
 * written, so target's previous contents are neither loaded nor cleared. */
static void draw_full_screen(vulkan::command_buffer &cmd_buf, const render_texture &target,
                             const std::function<void()> &bind)
{
	const VkExtent2D extent = { target.m_info->width, target.m_info->height };
	VkViewport viewport = { 0.0f, 0.0f, (float)extent.width, (float)extent.height, 0.0f, 1.0f };
	VkRect2D scissor = { { 0, 0 }, extent };
	vkCmdSetViewport(cmd_buf.m_handle, 0, 1, &viewport);
	vkCmdSetScissor(cmd_buf.m_handle, 0, 1, &scissor);

	const VkRenderingAttachmentInfo color_attachment = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, //
		.pNext = nullptr,                                     //
		.imageView = target.m_texture->m_image_view.m_handle, //
		.imageLayout = VK_IMAGE_LAYOUT_GENERAL,               //
		.resolveMode = VK_RESOLVE_MODE_NONE,                  //
		.resolveImageView = VK_NULL_HANDLE,                   //
		.resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED,      //
		.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,            //
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,              //
		.clearValue = {},                                     //
	};
	const VkRenderingInfo rendering_info = {
		.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, //
		.pNext = nullptr,                          //
		.flags = 0,                                //
		.renderArea = { { 0, 0 }, extent },        //
		.layerCount = 1,                           //
		.viewMask = 0,                             //
		.colorAttachmentCount = 1,                 //
		.pColorAttachments = &color_attachment,    //
		.pDepthAttachment = nullptr,               //
		.pStencilAttachment = nullptr,             //
	};
	vkCmdBeginRendering(cmd_buf.m_handle, &rendering_info);
	bind();
	vkCmdDraw(cmd_buf.m_handle, 3, 1, 0, 0);
	vkCmdEndRendering(cmd_buf.m_handle);
}

void editor::build_default_settings()
{
	m_settings.enable_mipmapping = true;
	m_settings.max_anisotropy = 16.0f;
	m_settings.enable_skybox = true;
	m_settings.enable_grid = false;
	m_settings.sample_count = VK_SAMPLE_COUNT_4_BIT;
	m_settings.enable_alpha_to_coverage = true;
	m_settings.post_anti_aliasing = post_anti_aliasing::none;
	m_settings.enable_normal_mapping = true;
	m_settings.material_debug = material_debug::off;
	m_settings.lighting_model = lighting_model::cook_torrance;
	m_settings.enable_specular_anti_aliasing = true;
	m_settings.shadow_depth_bias_constant = 0.0f;
	m_settings.shadow_depth_bias_slope = 1.5f;
	m_settings.shadow_pcf_radius = 1;
	m_settings.shadow_map_size = 2048;
	m_settings.shadow_normal_offset = 0.5f;
	m_settings.shadow_distance = 50.0f;
	m_settings.shadow_cascade_split_lambda = 0.75f;
	m_settings.shadow_cascade_blend = 0.1f;
	m_settings.shadow_cascade_debug = false;
	m_settings.exposure = 0.0f;
	m_settings.tone_mapper = tone_mapper::aces;
	/* Half the size of RGBA16F, without the alpha and sign bits lit color doesn't need, but rendering to it is optional
	 * in Vulkan. The grid blends, and the tonemap pass samples it. */
	VkFormatProperties hdr_format_properties = {};
	vkGetPhysicalDeviceFormatProperties(m_context.m_device.m_physical.m_handle, VK_FORMAT_B10G11R11_UFLOAT_PACK32,
	                                    &hdr_format_properties);
	const VkFormatFeatureFlags hdr_format_features =
	    VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
	const bool small_hdr_format =
	    (hdr_format_properties.optimalTilingFeatures & hdr_format_features) == hdr_format_features;
	m_settings.hdr_color_format = small_hdr_format ? VK_FORMAT_B10G11R11_UFLOAT_PACK32 : VK_FORMAT_R16G16B16A16_SFLOAT;
	logger::info("HDR color format %s", small_hdr_format ? "B10G11R11_UFLOAT" : "R16G16B16A16_SFLOAT");
	m_settings.color_format = m_context.m_wsi.m_swapchain.m_format;
	m_settings.depth_format = VK_FORMAT_D32_SFLOAT;

	m_settings.viewport_width = 800;
	m_settings.viewport_height = 600;
}

editor::~editor()
{
	/* The scene and UI are destroyed before the context, so the GPU must be done with their resources first, and
	 * deferred destroys of UI resources must run while the UI still exists. */
	m_context.wait_idle();
}

void editor::build()
{
	logger::register_logger(&m_logger);

	m_context.build();
	m_ui.build(*this);

	input::register_window(m_context.m_window.m_window);

	build_default_settings();
	m_scene.build(m_context, m_settings);

	m_tonemap_pipeline.add_shader(m_context.m_device, VK_SHADER_STAGE_VERTEX_BIT,
	                              "bin/assets/shaders/fullscreen.vert.spv");
	m_tonemap_pipeline.add_shader(m_context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT,
	                              "bin/assets/shaders/tonemap.frag.spv");
	m_tonemap_pipeline.set_color_format(m_settings.color_format);
	m_tonemap_pipeline.set_depth_format(VK_FORMAT_UNDEFINED);
	m_tonemap_pipeline.set_cull_mode(VK_CULL_MODE_NONE);
	m_tonemap_pipeline.build(m_context.m_device);

	m_fxaa_pipeline.add_shader(m_context.m_device, VK_SHADER_STAGE_VERTEX_BIT,
	                           "bin/assets/shaders/fullscreen.vert.spv");
	m_fxaa_pipeline.add_shader(m_context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/fxaa.frag.spv");
	m_fxaa_pipeline.set_color_format(m_settings.color_format);
	m_fxaa_pipeline.set_depth_format(VK_FORMAT_UNDEFINED);
	m_fxaa_pipeline.set_cull_mode(VK_CULL_MODE_NONE);
	m_fxaa_pipeline.build(m_context.m_device);
	m_post_process_sampler.build(m_context.m_device,
	                             { .m_mipmapping = false, .m_max_anisotropy = 1.0f, .m_clamp_to_edge = true });
}

void editor::update()
{
	m_context.begin_frame();
	m_scene.update(m_context, m_settings);
}

void editor::draw()
{
	/* On resize. */
	m_context.m_wsi.update_swapchain(m_context.m_device);

	m_render_graph.reset();
	{
		/* The scene's depth as seen from the sun, once for each cascade, into the layers of an array texture. */
		render_pass &sun_shadow = m_render_graph.add_render_pass("sun_shadow");
		{
			render_texture &shadow_map =
			    sun_shadow.add_depth_stencil_texture("sun_shadow_map", {
			                                                               .format = sun_shadow_map_format,
			                                                               .width = m_settings.shadow_map_size,
			                                                               .height = m_settings.shadow_map_size,
			                                                               .layers = sun_shadow_cascade_count,
			                                                           });
			sun_shadow.set_execution(
			    [&, map_size = m_settings.shadow_map_size](vulkan::command_buffer &cmd_buf)
			    {
				    /* Flipped like the scene's viewport, so triangles keep their winding for culling. */
				    const float size = (float)map_size;
				    VkViewport viewport = { 0.0f, size, size, -size, 0.0f, 1.0f };
				    VkRect2D scissor = { { 0, 0 }, { map_size, map_size } };
				    vkCmdSetViewport(cmd_buf.m_handle, 0, 1, &viewport);
				    vkCmdSetScissor(cmd_buf.m_handle, 0, 1, &scissor);
				    cmd_buf.set_depth_bias(m_settings.shadow_depth_bias_constant, m_settings.shadow_depth_bias_slope);

				    for (u32 cascade = 0; cascade < sun_shadow_cascade_count; ++cascade)
				    {
					    VkClearValue clear_depth = {};
					    clear_depth.depthStencil = { 1.0f, 0 };
					    const VkRenderingAttachmentInfo depth_attachment = {
						    .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,                //
						    .pNext = nullptr,                                                    //
						    .imageView = shadow_map.m_texture->m_layer_views[cascade]->m_handle, //
						    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,                              //
						    .resolveMode = VK_RESOLVE_MODE_NONE,                                 //
						    .resolveImageView = VK_NULL_HANDLE,                                  //
						    .resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED,                     //
						    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,                               //
						    .storeOp = VK_ATTACHMENT_STORE_OP_STORE,                             //
						    .clearValue = clear_depth,                                           //
					    };
					    const VkRenderingInfo rendering_info = {
						    .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,          //
						    .pNext = nullptr,                                   //
						    .flags = 0,                                         //
						    .renderArea = { { 0, 0 }, { map_size, map_size } }, //
						    .layerCount = 1,                                    //
						    .viewMask = 0,                                      //
						    .colorAttachmentCount = 0,                          //
						    .pColorAttachments = nullptr,                       //
						    .pDepthAttachment = &depth_attachment,              //
						    .pStencilAttachment = nullptr,                      //
					    };
					    vkCmdBeginRendering(cmd_buf.m_handle, &rendering_info);
					    if (m_scene.m_sun_shadow_view_projections.has_value())
					    {
						    const shadow_uniforms uniforms = {
							    .view_projection = (*m_scene.m_sun_shadow_view_projections)[cascade],
						    };
						    for (const bool masked : { false, true })
						    {
							    const vulkan::pipeline &pipeline = masked ? m_scene.m_mesh_pipelines.m_shadow_masked :
							                                                m_scene.m_mesh_pipelines.m_shadow_opaque;
							    cmd_buf.bind_pipeline(pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
							    if (!masked)
							    {
								    /* Stays bound for the masked pipeline, which has the same layout. */
								    cmd_buf.set_uniform_data(0, uniforms, VK_PIPELINE_BIND_POINT_GRAPHICS);
							    }
							    for (auto &[e, static_mesh] : m_scene.m_static_mesh_storage)
							    {
								    static_mesh->draw_shadow(cmd_buf, masked);
							    }
						    }
					    }
					    vkCmdEndRendering(cmd_buf.m_handle);
				    }
			    });
		}

		render_pass &rp1 = m_render_graph.add_render_pass("rp1");
		{
			const bool msaa = m_settings.sample_count != VK_SAMPLE_COUNT_1_BIT;
			const render_texture_info resolve_info = {
				.format = m_settings.hdr_color_format,
				.width = m_settings.viewport_width,
				.height = m_settings.viewport_height,
			};
			render_texture *viewport_color = nullptr;
			render_texture *viewport_resolve = nullptr;
			if (msaa)
			{
				viewport_color = &rp1.add_color_texture("hdr_color", {
				                                                         .format = m_settings.hdr_color_format,
				                                                         .width = m_settings.viewport_width,
				                                                         .height = m_settings.viewport_height,
				                                                         .sample_count = m_settings.sample_count,
				                                                     });
				viewport_resolve = &rp1.add_resolve_texture("hdr_resolve", resolve_info);
			}
			else
			{
				viewport_color = &rp1.add_color_texture("hdr_resolve", resolve_info);
			}
			render_texture &viewport_depth =
			    rp1.add_depth_stencil_texture("viewport_depth", {
			                                                        .format = m_settings.depth_format,
			                                                        .width = m_settings.viewport_width,
			                                                        .height = m_settings.viewport_height,
			                                                        .sample_count = m_settings.sample_count,
			                                                    });
			render_texture &sun_shadow_map = rp1.add_sampled_texture("sun_shadow_map");
			rp1.set_execution(
			    [&, msaa, viewport_color, viewport_resolve,
			     extent = VkExtent2D{ resolve_info.width, resolve_info.height }](vulkan::command_buffer &cmd_buf)
			    {
				    VkViewport viewport = {
					    0.0f, (float)extent.height, (float)extent.width, -(float)extent.height, 0.0f, 1.0f
				    };
				    VkRect2D scissor = { { 0, 0 }, extent };
				    vkCmdSetViewport(cmd_buf.m_handle, 0, 1, &viewport);
				    vkCmdSetScissor(cmd_buf.m_handle, 0, 1, &scissor);

				    VkClearValue clear_color = {};
				    clear_color.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
				    const VkImageView resolve_view =
				        msaa ? viewport_resolve->m_texture->m_image_view.m_handle : VK_NULL_HANDLE;
				    const VkRenderingAttachmentInfo color_attachment = {
					    .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,                              //
					    .pNext = nullptr,                                                                  //
					    .imageView = viewport_color->m_texture->m_image_view.m_handle,                     //
					    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,                                            //
					    .resolveMode = msaa ? VK_RESOLVE_MODE_AVERAGE_BIT : VK_RESOLVE_MODE_NONE,          //
					    .resolveImageView = resolve_view,                                                  //
					    .resolveImageLayout = msaa ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,  //
					    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,                                             //
					    .storeOp = msaa ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE, //
					    .clearValue = clear_color,                                                         //
				    };
				    VkClearValue clear_depth = {};
				    clear_depth.depthStencil = { 1.0f, 0 };
				    const VkRenderingAttachmentInfo depth_attachment = {
					    .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,         //
					    .pNext = nullptr,                                             //
					    .imageView = viewport_depth.m_texture->m_image_view.m_handle, //
					    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,                       //
					    .resolveMode = VK_RESOLVE_MODE_NONE,                          //
					    .resolveImageView = VK_NULL_HANDLE,                           //
					    .resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED,              //
					    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,                        //
					    .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,                  //
					    .clearValue = clear_depth,                                    //
				    };
				    const VkRenderingInfo rendering_info = {
					    .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, //
					    .pNext = nullptr,                          //
					    .flags = 0,                                //
					    .renderArea = { { 0, 0 }, extent },        //
					    .layerCount = 1,                           //
					    .viewMask = 0,                             //
					    .colorAttachmentCount = 1,                 //
					    .pColorAttachments = &color_attachment,    //
					    .pDepthAttachment = &depth_attachment,     //
					    .pStencilAttachment = nullptr,             //
				    };

				    /* Render. */
				    vkCmdBeginRendering(cmd_buf.m_handle, &rendering_info);
				    {
					    /* Every pipeline in this pass has the same layout, so the uniforms are pushed once. */
					    cmd_buf.bind_pipeline(*m_scene.m_default_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
					    cmd_buf.set_uniform_data(0, m_scene.m_uniforms, VK_PIPELINE_BIND_POINT_GRAPHICS);
					    cmd_buf.set_texture(2, *sun_shadow_map.m_texture, m_scene.m_shadow_sampler,
					                        VK_PIPELINE_BIND_POINT_GRAPHICS);

					    for (auto &[e, static_mesh] : m_scene.m_static_mesh_storage)
					    {
						    static_mesh->draw(cmd_buf);
					    }
					    for (auto &[e, skybox] : m_scene.m_skybox_storage)
					    {
						    if (m_settings.enable_skybox)
						    {
							    skybox->draw(cmd_buf);
						    }
					    }
					    if (m_settings.enable_grid)
					    {
						    /* Last, since it's blended. */
						    cmd_buf.bind_pipeline(m_scene.m_grid_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
						    vkCmdDraw(cmd_buf.m_handle, 6, 1, 0, 0);
					    }
				    }
				    vkCmdEndRendering(cmd_buf.m_handle);
			    });
		}

		/* With FXAA, the tone mapped image goes through one more pass before it's shown. */
		const bool fxaa = m_settings.post_anti_aliasing == post_anti_aliasing::fxaa;
		const render_texture_info display_info = {
			.format = m_settings.color_format,
			.width = m_settings.viewport_width,
			.height = m_settings.viewport_height,
		};

		render_pass &tonemap = m_render_graph.add_render_pass("tonemap");
		{
			render_texture &hdr_resolve = tonemap.add_sampled_texture("hdr_resolve");
			render_texture &target = tonemap.add_color_texture(fxaa ? "ldr_color" : "viewport_resolve", display_info);
			tonemap.set_execution(
			    [&, fxaa](vulkan::command_buffer &cmd_buf)
			    {
				    draw_full_screen(cmd_buf, target,
				                     [&]()
				                     {
					                     cmd_buf.bind_pipeline(m_tonemap_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
					                     cmd_buf.set_texture(0, *hdr_resolve.m_texture, m_context.m_default_sampler,
					                                         VK_PIPELINE_BIND_POINT_GRAPHICS);
					                     /* The material debug views are values to show as they are, not light. */
					                     const bool raw = m_settings.material_debug != material_debug::off;
					                     cmd_buf.push_constants(tonemap_uniforms{
					                         .exposure = raw ? 1.0f : std::exp2(m_settings.exposure),
					                         .tone_mapper = (u32)(raw ? tone_mapper::none : m_settings.tone_mapper),
					                         .luma_in_alpha = fxaa,
					                     });
				                     });
			    });
		}

		if (fxaa)
		{
			render_pass &fxaa_pass = m_render_graph.add_render_pass("fxaa");
			render_texture &ldr_color = fxaa_pass.add_sampled_texture("ldr_color");
			render_texture &target = fxaa_pass.add_color_texture("viewport_resolve", display_info);
			fxaa_pass.set_execution(
			    [&](vulkan::command_buffer &cmd_buf)
			    {
				    draw_full_screen(cmd_buf, target,
				                     [&]()
				                     {
					                     cmd_buf.bind_pipeline(m_fxaa_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
					                     cmd_buf.set_texture(0, *ldr_color.m_texture, m_post_process_sampler,
					                                         VK_PIPELINE_BIND_POINT_GRAPHICS);
				                     });
			    });
		}

		render_pass &rp2 = m_render_graph.add_render_pass("ui");
		{
			rp2.add_sampled_texture("viewport_resolve");
			rp2.add_sampled_texture("sun_shadow_map");
			rp2.set_execution(
			    [&](vulkan::command_buffer &cmd_buf)
			    {
				    const vulkan::image_view &swapchain_view = m_context.acquire_swapchain_image();
				    const VkExtent2D extent = m_context.m_wsi.m_swapchain.m_extent;

				    VkClearValue clear_color = {};
				    clear_color.color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
				    const VkRenderingAttachmentInfo color_attachment = {
					    .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, //
					    .pNext = nullptr,                                     //
					    .imageView = swapchain_view.m_handle,                 //
					    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,               //
					    .resolveMode = VK_RESOLVE_MODE_NONE,                  //
					    .resolveImageView = VK_NULL_HANDLE,                   //
					    .resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED,      //
					    .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,                //
					    .storeOp = VK_ATTACHMENT_STORE_OP_STORE,              //
					    .clearValue = clear_color,                            //
				    };
				    const VkRenderingInfo rendering_info = {
					    .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, //
					    .pNext = nullptr,                          //
					    .flags = 0,                                //
					    .renderArea = { { 0, 0 }, extent },        //
					    .layerCount = 1,                           //
					    .viewMask = 0,                             //
					    .colorAttachmentCount = 1,                 //
					    .pColorAttachments = &color_attachment,    //
					    .pDepthAttachment = VK_NULL_HANDLE,        //
					    .pStencilAttachment = nullptr,             //
				    };
				    vkCmdBeginRendering(cmd_buf.m_handle, &rendering_info);
				    {
					    m_ui.draw(cmd_buf);
				    }
				    vkCmdEndRendering(cmd_buf.m_handle);
			    });
		}
	}
	m_render_graph.compile();
	/* The UI is generated after compile(), so it can show the viewport texture rendered this frame. */
	m_ui.generate_frame(*m_render_graph.get_render_texture("viewport_resolve").m_texture,
	                    *m_render_graph.get_render_texture("sun_shadow_map").m_texture);
	m_render_graph.execute(m_context.get_command_buffer());
	m_context.end_frame();
}
