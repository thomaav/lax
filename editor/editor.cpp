#include <platform/input.h>

#include "editor.h"

void editor::build_default_settings()
{
	/* No dependencies. */
	m_settings.enable_mipmapping = true;
	m_settings.enable_skybox = true;
	m_settings.enable_grid = true;
	m_settings.sample_count = VK_SAMPLE_COUNT_4_BIT;

	m_settings.viewport_width = 800;
	m_settings.viewport_height = 600;

	/* Dependencies. */
	if (VK_NULL_HANDLE != m_context.m_wsi.m_swapchain.m_handle)
	{
		m_settings.color_format = m_context.m_wsi.m_swapchain.m_images[0]->m_info.m_format;
		m_settings.depth_format = VK_FORMAT_D32_SFLOAT;
	}
	else
	{
		logger::warn("Swapchain not initialized when setting default framebuffer formats, using defaults");
		m_settings.color_format = VK_FORMAT_B8G8R8A8_SRGB;
		m_settings.depth_format = VK_FORMAT_D32_SFLOAT;
	}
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
		render_pass &rp1 = m_render_graph.add_render_pass("rp1");
		{
			const bool msaa = m_settings.sample_count != VK_SAMPLE_COUNT_1_BIT;
			const render_texture_info resolve_info = {
				.format = m_settings.color_format,
				.width = m_settings.viewport_width,
				.height = m_settings.viewport_height,
			};
			render_texture *viewport_color = nullptr;
			render_texture *viewport_resolve = nullptr;
			if (msaa)
			{
				viewport_color = &rp1.add_color_texture("viewport_color", {
				                                                              .format = m_settings.color_format,
				                                                              .width = m_settings.viewport_width,
				                                                              .height = m_settings.viewport_height,
				                                                              .sample_count = m_settings.sample_count,
				                                                          });
				viewport_resolve = &rp1.add_resolve_texture("viewport_resolve", resolve_info);
			}
			else
			{
				viewport_color = &rp1.add_color_texture("viewport_resolve", resolve_info);
			}
			render_texture &viewport_depth =
			    rp1.add_depth_stencil_texture("viewport_depth", {
			                                                        .format = m_settings.depth_format,
			                                                        .width = m_settings.viewport_width,
			                                                        .height = m_settings.viewport_height,
			                                                        .sample_count = m_settings.sample_count,
			                                                    });
			rp1.set_execution(
			    [&, msaa, viewport_color, viewport_resolve,
			     extent = VkExtent2D{ resolve_info.width, resolve_info.height }](vulkan::command_buffer &cmd_buf)
			    {
				    VkViewport viewport = {
					    0.0f, (float)extent.height, (float)extent.width, -(float)extent.height, 0.0f, 1.0f
				    };
				    VkRect2D scissor = { { 0.0f, 0.0f }, extent };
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
					    cmd_buf.bind_pipeline(*m_scene.m_default_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
					    cmd_buf.set_uniform_data(0, m_scene.m_uniforms, VK_PIPELINE_BIND_POINT_GRAPHICS);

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
						    /* Draw grid. */
						    cmd_buf.bind_pipeline(m_scene.m_grid.m_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
						    constexpr VkDeviceSize offset = 0;
						    vkCmdBindVertexBuffers(cmd_buf.m_handle, 0, 1, &m_scene.m_grid.m_vertex_buffer.m_handle,
						                           &offset);
						    cmd_buf.set_uniform_data(0, m_scene.m_uniforms, VK_PIPELINE_BIND_POINT_GRAPHICS);
						    vkCmdDraw(cmd_buf.m_handle, m_scene.m_grid.m_vertex_count, 1, 0, 0);

						    /* Draw plane. */
						    cmd_buf.bind_pipeline(m_scene.m_plane.m_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
						    vkCmdBindVertexBuffers(cmd_buf.m_handle, 0, 1, &m_scene.m_plane.m_vertex_buffer.m_handle,
						                           &offset);
						    cmd_buf.set_uniform_data(0, m_scene.m_uniforms, VK_PIPELINE_BIND_POINT_GRAPHICS);
						    vkCmdDraw(cmd_buf.m_handle, 6, 1, 0, 0);
					    }
				    }
				    vkCmdEndRendering(cmd_buf.m_handle);
			    });
		}

		render_pass &rp2 = m_render_graph.add_render_pass("ui");
		{
			rp2.add_sampled_texture("viewport_resolve");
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
	m_ui.generate_frame(*m_render_graph.get_render_texture("viewport_resolve").m_texture);
	m_render_graph.execute(m_context.get_command_buffer());
	m_context.end_frame();
}
