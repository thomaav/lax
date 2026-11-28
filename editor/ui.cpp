#include <algorithm>
#include <chrono>

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#include <third_party/imgui/imgui.h>
#include <third_party/imgui/imgui_internal.h>
#include <third_party/imgui/backends/imgui_impl_glfw.h>
#include <third_party/imgui/backends/imgui_impl_vulkan.h>
#pragma clang diagnostic pop
// clang-format on

#include <renderer/vulkan/command_buffer.h>

#include "editor.h"
#include "ui.h"

static constexpr ImGuiWindowFlags default_window_flags =
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize;

ui::~ui()
{
	ImGui_ImplVulkan_Shutdown();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
}

void ui::build(editor &editor)
{
	m_editor = &editor;

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &io = ImGui::GetIO();
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

	ImGui::StyleColorsDark();

	ImGui_ImplGlfw_InitForVulkan(m_editor->m_context.m_window.m_window, true);
	ImGui_ImplVulkan_InitInfo init_info = {};
	init_info.Instance = m_editor->m_context.m_instance.m_handle;
	init_info.PhysicalDevice = m_editor->m_context.m_device.m_physical.m_handle;
	init_info.Device = m_editor->m_context.m_device.m_logical.m_handle;
	init_info.QueueFamily = m_editor->m_context.m_device.m_physical.m_queue_family;
	init_info.Queue = m_editor->m_context.m_queue.m_handle;
	init_info.PipelineCache = VK_NULL_HANDLE;
	init_info.DescriptorPoolSize = 1024; /* Number of combined image samplers. */
	init_info.UseDynamicRendering = VK_TRUE;
	init_info.PipelineRenderingCreateInfo = {};
	init_info.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	init_info.PipelineRenderingCreateInfo.pNext = nullptr;
	init_info.PipelineRenderingCreateInfo.viewMask = 0;
	init_info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
	init_info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &m_editor->m_context.m_wsi.m_swapchain.m_format;
	init_info.PipelineRenderingCreateInfo.depthAttachmentFormat = VK_FORMAT_UNDEFINED;
	init_info.PipelineRenderingCreateInfo.stencilAttachmentFormat = VK_FORMAT_UNDEFINED;
	/* ImGui reuses its per-frame vertex buffers every ImageCount frames. */
	init_info.MinImageCount = m_editor->m_context.m_wsi.m_swapchain.m_images.size();
	init_info.ImageCount = std::max(init_info.MinImageCount, m_editor->m_context.get_frames_in_flight());
	init_info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
	init_info.Allocator = nullptr;
	init_info.CheckVkResultFn = nullptr;
	ImGui_ImplVulkan_Init(&init_info);
}

void ui::generate_frame(const vulkan::texture &viewport_texture)
{
	assert_if(nullptr == m_editor, "UI has no editor reference");
	update_viewport_texture(viewport_texture);

	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplGlfw_NewFrame();
	ImGui::NewFrame();

	/* Setup. */
	generate_docking();
	ImGui::GetStyle().WindowMenuButtonPosition = ImGuiDir_None;

	/* Generate UI. */
	generate_console();
	generate_scene();
	generate_settings();
	generate_debug();
	generate_viewport();
	ImGui::Render();
}

void ui::draw(vulkan::command_buffer &command_buffer)
{
	ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), command_buffer.m_handle);
}

static ImGuiID get_dockspace_id()
{
	return ImGui::GetID("DockSpace");
}

void ui::generate_docking()
{
	static bool first_frame = true;
	ImGuiID dockspace_id = get_dockspace_id();
	if (first_frame)
	{
		first_frame = false;

		ImGui::DockBuilderRemoveNode(dockspace_id);
		ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_CentralNode);
		ImGui::DockBuilderSetNodeSize(dockspace_id, ImGui::GetMainViewport()->Size);

		ImGuiID central_node_id = dockspace_id;
		ImGuiID dock_bottom_id =
		    ImGui::DockBuilderSplitNode(central_node_id, ImGuiDir_Down, 0.15f, nullptr, &central_node_id);
		ImGuiID dock_left_id =
		    ImGui::DockBuilderSplitNode(central_node_id, ImGuiDir_Left, 0.15f, nullptr, &central_node_id);
		ImGuiID dock_right_id =
		    ImGui::DockBuilderSplitNode(central_node_id, ImGuiDir_Right, 0.15f, nullptr, &central_node_id);
		ImGuiID dock_right_bottom_id =
		    ImGui::DockBuilderSplitNode(dock_right_id, ImGuiDir_Down, 0.60f, nullptr, &dock_right_id);

		ImGui::DockBuilderDockWindow("Viewport", central_node_id);
		ImGui::DockBuilderDockWindow("Console", dock_bottom_id);
		ImGui::DockBuilderDockWindow("Scene", dock_left_id);
		ImGui::DockBuilderDockWindow("Settings", dock_right_id);
		ImGui::DockBuilderDockWindow("Debug", dock_right_bottom_id);

		ImGui::DockBuilderFinish(dockspace_id);
	}
	ImGui::DockSpaceOverViewport(dockspace_id, nullptr, ImGuiDockNodeFlags_PassthruCentralNode);
}

void ui::generate_console()
{
	ImGui::Begin("Console", nullptr, default_window_flags);
	{
		ImGui::PushTextWrapPos();
		ImGui::TextUnformatted(m_editor->m_logger.m_buffer.begin(), m_editor->m_logger.m_buffer.end());
		ImGui::PopTextWrapPos();
		if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
		{
			ImGui::SetScrollHereY(1.0f);
		}
	}
	ImGui::End();
}

void ui::generate_scene()
{
	ImGui::Begin("Scene", nullptr, default_window_flags);
	{
		if (ImGui::TreeNodeEx("Root", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (ImGui::TreeNodeEx("Static meshes", ImGuiTreeNodeFlags_DefaultOpen))
			{
				for (auto &[e, static_mesh] : m_editor->m_scene.m_static_mesh_storage)
				{
					ImGui::Text("[e%llu] Static mesh", (unsigned long long)e);
				}
				ImGui::TreePop();
			}
			for (auto &[e, skybox] : m_editor->m_scene.m_skybox_storage)
			{
				ImGui::Text("[e%llu] Skybox", (unsigned long long)e);
			}
			ImGui::TreePop();
		}
	}
	ImGui::End();
}

void ui::generate_settings()
{
	static std::vector<const char *> sample_counts = { "1xMSAA", "4xMSAA" };
	static int sample_count_selection = 1;
	ImGui::Begin("Settings", nullptr, default_window_flags);
	{
		ImGui::Checkbox("Skybox", &m_editor->m_settings.enable_skybox);
		ImGui::Checkbox("Mipmapping", &m_editor->m_settings.enable_mipmapping);
		ImGui::Checkbox("Enable grid", &m_editor->m_settings.enable_grid);
		if (ImGui::Combo("##MSAA", &sample_count_selection, sample_counts.data(), sample_counts.size()))
		{
			switch (sample_count_selection)
			{
			case 0:
				m_editor->m_settings.sample_count = VK_SAMPLE_COUNT_1_BIT;
				break;
			case 1:
				m_editor->m_settings.sample_count = VK_SAMPLE_COUNT_4_BIT;
				break;
			}
		}
	}
	ImGui::End();
}

void ui::generate_debug()
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::Begin("Debug", nullptr, default_window_flags);
	{
		static bool first = true;
		static auto last = std::chrono::steady_clock::now();
		static std::vector<float> frame_times = {};

		auto now = std::chrono::steady_clock::now();
		float ms = std::chrono::duration<float, std::ratio<1, 1000>>(now - last).count();
		last = now;

		if (!first)
		{
			frame_times.push_back(ms);
			if (frame_times.size() > 100)
			{
				frame_times.erase(frame_times.begin());
			}
			auto [min, max] = std::minmax_element(frame_times.begin(), frame_times.end());
			ImGui::PlotLines("##frame_time", frame_times.data(), frame_times.size(), 0, "Frame time", 0.0, 33.3,
			                 ImVec2(ImGui::GetWindowWidth(), ImGui::GetWindowHeight() * 0.2f));
		}
		else
		{
			first = false;
		}

		float window_width = ImGui::GetWindowSize().x / 2.0f;
		float ms_text_width = ImGui::CalcTextSize(" MS %.1f").x;
		ImGui::SetCursorPosX((window_width - ms_text_width) * 0.5f);
		ImGui::Text(" MS %.1f", ms);

		ImGui::SameLine(ImGui::GetWindowWidth() / 2.0f);
		float fps_text_width = ImGui::CalcTextSize("FPS %.1f").x;
		ImGui::SetCursorPosX(window_width + (window_width - fps_text_width) * 0.5f);
		ImGui::Text("FPS %.1f", ImGui::GetIO().Framerate);
	}
	ImGui::End();
	ImGui::PopStyleVar();
	ImGui::PopStyleVar();
}

void ui::generate_viewport()
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("Viewport", nullptr,
	             default_window_flags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	{
		/* The texture shown was rendered at last frame's size, so a resize shows it stretched for a frame. */
		const ImVec2 size = ImGui::GetContentRegionAvail();
		ImGui::Image((ImTextureID)m_viewport_descriptor_set, size);

		/* ImGui works in window coordinates, the viewport is rendered in pixels. */
		const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
		m_editor->m_settings.viewport_width = std::max((u32)(size.x * scale.x), 1u);
		m_editor->m_settings.viewport_height = std::max((u32)(size.y * scale.y), 1u);
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void ui::update_viewport_texture(const vulkan::texture &viewport_texture)
{
	if (viewport_texture.m_image_view.m_handle == m_viewport_image_view)
	{
		return;
	}

	if (VK_NULL_HANDLE != m_viewport_descriptor_set)
	{
		m_editor->m_context.defer_destroy([descriptor_set = m_viewport_descriptor_set]()
		                                  { ImGui_ImplVulkan_RemoveTexture(descriptor_set); });
	}
	m_viewport_image_view = viewport_texture.m_image_view.m_handle;
	m_viewport_descriptor_set =
	    ImGui_ImplVulkan_AddTexture(viewport_texture.m_sampler, m_viewport_image_view, VK_IMAGE_LAYOUT_GENERAL);
}
