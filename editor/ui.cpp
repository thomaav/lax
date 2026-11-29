#include <algorithm>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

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

void frame_time_history::add(clock::time_point now, float frame_time_ms)
{
	const u64 bucket = (u64)((now - m_start) / (duration / bucket_count));

	/* Clear the buckets that passed without frames, at most all of them after a long stall. */
	m_newest_bucket = std::max(m_newest_bucket, bucket >= bucket_count ? bucket - bucket_count : 0);
	while (m_newest_bucket < bucket)
	{
		++m_newest_bucket;
		m_max_frame_time_ms[m_newest_bucket % bucket_count] = 0.0f;
	}

	float &max_frame_time_ms = m_max_frame_time_ms[bucket % bucket_count];
	max_frame_time_ms = std::max(max_frame_time_ms, frame_time_ms);
}

u32 frame_time_history::get_oldest_bucket() const
{
	return (u32)((m_newest_bucket + 1) % bucket_count);
}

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

void ui::generate_frame(const vulkan::texture &viewport_texture, const vulkan::texture &shadow_map_texture)
{
	assert_if(nullptr == m_editor, "UI has no editor reference");
	update_texture(m_viewport_texture, viewport_texture.m_image_view);
	update_texture(m_shadow_map_texture, *shadow_map_texture.m_layer_views[m_shadow_map_cascade]);

	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplGlfw_NewFrame();
	ImGui::NewFrame();

	/* Setup. */
	generate_docking();
	ImGui::GetStyle().WindowMenuButtonPosition = ImGuiDir_None;

	/* Generate UI. */
	generate_console();
	generate_scene();
	generate_properties();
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
		ImGuiID dock_left_bottom_id =
		    ImGui::DockBuilderSplitNode(dock_left_id, ImGuiDir_Down, 0.50f, nullptr, &dock_left_id);
		ImGuiID dock_right_id =
		    ImGui::DockBuilderSplitNode(central_node_id, ImGuiDir_Right, 0.15f, nullptr, &central_node_id);
		ImGuiID dock_right_bottom_id =
		    ImGui::DockBuilderSplitNode(dock_right_id, ImGuiDir_Down, 0.60f, nullptr, &dock_right_id);

		ImGui::DockBuilderDockWindow("Viewport", central_node_id);
		ImGui::DockBuilderDockWindow("Console", dock_bottom_id);
		ImGui::DockBuilderDockWindow("Scene", dock_left_id);
		ImGui::DockBuilderDockWindow("Properties", dock_left_bottom_id);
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

/* Clicking a light selects it, it is toggled in the properties. Disabled lights are dimmed. */
static void generate_light_entry(entity e, const char *name, bool enabled, std::optional<u64> &selected_entity)
{
	if (!enabled)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
	}
	char label[64];
	snprintf(label, sizeof(label), "[e%llu] %s", (unsigned long long)e, name);
	if (ImGui::Selectable(label, selected_entity == e))
	{
		selected_entity = e;
	}
	if (!enabled)
	{
		ImGui::PopStyleColor();
	}
}

static void generate_light_properties(bool &enabled, glm::vec3 &color, float &intensity)
{
	ImGui::Checkbox("Enabled", &enabled);
	ImGui::ColorEdit3("Color", &color.x);
	ImGui::DragFloat("Intensity", &intensity, 0.05f, 0.0f, FLT_MAX, "%.2f", ImGuiSliderFlags_AlwaysClamp);
}

/* Edited as elevation above the horizon and azimuth around it, which are easier to reason about than the components of
 * a vector. Elevation stops short of straight up or down, where the azimuth would be lost. */
static bool generate_direction_properties(glm::vec3 &direction)
{
	const glm::vec3 d = glm::normalize(direction);
	float elevation = glm::degrees(std::asin(glm::clamp(d.y, -1.0f, 1.0f)));
	float azimuth = glm::degrees(std::atan2(d.z, d.x));
	bool changed =
	    ImGui::DragFloat("Elevation", &elevation, 0.5f, -89.0f, 89.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
	changed |= ImGui::DragFloat("Azimuth", &azimuth, 0.5f, -180.0f, 180.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
	if (changed)
	{
		const float e = glm::radians(elevation);
		const float a = glm::radians(azimuth);
		direction = glm::vec3(std::cos(e) * std::cos(a), std::sin(e), std::cos(e) * std::sin(a));
	}
	return changed;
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
			for (auto &[e, light] : m_editor->m_scene.m_ambient_light_storage)
			{
				generate_light_entry(e, "Ambient light", light.m_enabled, m_selected_entity);
			}
			for (auto &[e, light] : m_editor->m_scene.m_directional_light_storage)
			{
				generate_light_entry(e, "Directional light", light.m_enabled, m_selected_entity);
			}
			for (auto &[e, light] : m_editor->m_scene.m_point_light_storage)
			{
				generate_light_entry(e, "Point light", light.m_enabled, m_selected_entity);
			}
			for (auto &[e, light] : m_editor->m_scene.m_spot_light_storage)
			{
				generate_light_entry(e, "Spot light", light.m_enabled, m_selected_entity);
			}
			ImGui::TreePop();
		}
	}
	ImGui::End();
}

void ui::generate_properties()
{
	ImGui::Begin("Properties", nullptr, default_window_flags);
	if (m_selected_entity.has_value())
	{
		const entity e = *m_selected_entity;
		scene &scene = m_editor->m_scene;
		if (auto it = scene.m_ambient_light_storage.find(e); it != scene.m_ambient_light_storage.end())
		{
			ambient_light &light = it->second;
			generate_light_properties(light.m_enabled, light.m_color, light.m_intensity);
		}
		else if (auto it = scene.m_directional_light_storage.find(e); it != scene.m_directional_light_storage.end())
		{
			directional_light &light = it->second;
			generate_light_properties(light.m_enabled, light.m_color, light.m_intensity);
			/* The sun is placed by where it shines from, its height in the sky. */
			glm::vec3 towards_light = -light.m_direction;
			if (generate_direction_properties(towards_light))
			{
				light.m_direction = -towards_light;
			}
			ImGui::Checkbox("Cast shadows", &light.m_cast_shadows);
			if (light.m_enabled && light.m_cast_shadows && scene.m_sun_shadow_light != e)
			{
				ImGui::TextDisabled("Only one directional light casts shadows");
			}
			if (scene.m_sun_shadow_light == e)
			{
				/* Square, filling the space left. Sized by the smaller side so it never overflows: a scrollbar would
				 * narrow the window, shrinking the image until the scrollbar went away again, every other frame. A
				 * depth image samples as red only. */
				ImGui::SeparatorText("Shadow map");
				ImGui::SliderInt("Cascade", &m_shadow_map_cascade, 0, (int)sun_shadow_cascade_count - 1);
				const ImVec2 available = ImGui::GetContentRegionAvail();
				const float shadow_map_size = std::max(std::min(available.x, available.y), 64.0f);
				ImGui::Image((ImTextureID)m_shadow_map_texture.m_descriptor_set,
				             ImVec2(shadow_map_size, shadow_map_size));
			}
		}
		else if (auto it = scene.m_point_light_storage.find(e); it != scene.m_point_light_storage.end())
		{
			point_light &light = it->second;
			generate_light_properties(light.m_enabled, light.m_color, light.m_intensity);
			ImGui::DragFloat3("Position", &light.m_position.x, 0.05f);
			ImGui::DragFloat("Range", &light.m_range, 0.05f, 0.01f, FLT_MAX, "%.2f", ImGuiSliderFlags_AlwaysClamp);
		}
		else if (auto it = scene.m_spot_light_storage.find(e); it != scene.m_spot_light_storage.end())
		{
			spot_light &light = it->second;
			generate_light_properties(light.m_enabled, light.m_color, light.m_intensity);
			ImGui::DragFloat3("Position", &light.m_position.x, 0.05f);
			/* The spot is aimed by where it points. */
			generate_direction_properties(light.m_direction);
			ImGui::DragFloat("Range", &light.m_range, 0.05f, 0.01f, FLT_MAX, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Outer angle", &light.m_outer_cone_angle, 0.0f, 90.0f);
			ImGui::SliderAngle("Inner angle", &light.m_inner_cone_angle, 0.0f, glm::degrees(light.m_outer_cone_angle));
			light.m_inner_cone_angle = std::min(light.m_inner_cone_angle, light.m_outer_cone_angle);
		}
	}
	ImGui::End();
}

void ui::generate_settings()
{
	/* Indexed by the sample count's bit, VK_SAMPLE_COUNT_1_BIT to VK_SAMPLE_COUNT_64_BIT. */
	static constexpr const char *sample_count_labels[] = { "1xMSAA",  "2xMSAA",  "4xMSAA", "8xMSAA",
		                                                   "16xMSAA", "32xMSAA", "64xMSAA" };
	static std::vector<const char *> post_anti_aliasing_modes = { "No post AA", "FXAA" };
	static std::vector<const char *> anisotropies = { "1xAF", "2xAF", "4xAF", "8xAF", "16xAF" };
	static int anisotropy_selection = 4;
	static std::vector<const char *> tone_mappers = { "No tone mapping", "Reinhard", "ACES" };
	static std::vector<const char *> lighting_models = { "Blinn-Phong (legacy)", "Blinn-Phong", "Cook-Torrance" };
	static std::vector<const char *> material_debug_views = { "Shaded", "Base color", "Metallic", "Roughness",
		                                                      "Normal" };
	static std::vector<const char *> pcf_kernels = { "1x1 PCF", "3x3 PCF", "5x5 PCF" };
	static std::vector<const char *> shadow_map_sizes = { "1024x1024 shadows", "2048x2048 shadows",
		                                                  "4096x4096 shadows" };
	ImGui::Begin("Settings", nullptr, default_window_flags);
	{
		ImGui::Checkbox("Skybox", &m_editor->m_settings.enable_skybox);
		ImGui::Checkbox("Mipmapping", &m_editor->m_settings.enable_mipmapping);
		if (ImGui::Combo("##AF", &anisotropy_selection, anisotropies.data(), anisotropies.size()))
		{
			m_editor->m_settings.max_anisotropy = (float)(1 << anisotropy_selection);
		}
		ImGui::Checkbox("Enable grid", &m_editor->m_settings.enable_grid);
		/* The scene pass renders color and depth with the same sample count, so both must support it. */
		const VkPhysicalDeviceLimits &limits = m_editor->m_context.m_device.m_physical.m_properties.limits;
		const VkSampleCountFlags supported_sample_counts =
		    limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;
		std::vector<const char *> sample_count_names = {};
		std::vector<VkSampleCountFlagBits> sample_count_values = {};
		int sample_count_selection = 0;
		for (u32 i = 0; i < std::size(sample_count_labels); ++i)
		{
			const VkSampleCountFlagBits sample_count = (VkSampleCountFlagBits)(1u << i);
			if (supported_sample_counts & sample_count)
			{
				if (sample_count == m_editor->m_settings.sample_count)
				{
					sample_count_selection = (int)sample_count_values.size();
				}
				sample_count_names.push_back(sample_count_labels[i]);
				sample_count_values.push_back(sample_count);
			}
		}
		if (ImGui::Combo("##MSAA", &sample_count_selection, sample_count_names.data(), sample_count_names.size()))
		{
			m_editor->m_settings.sample_count = sample_count_values[sample_count_selection];
		}
		int post_anti_aliasing_selection = (int)m_editor->m_settings.post_anti_aliasing;
		if (ImGui::Combo("##Post AA", &post_anti_aliasing_selection, post_anti_aliasing_modes.data(),
		                 post_anti_aliasing_modes.size()))
		{
			m_editor->m_settings.post_anti_aliasing = (post_anti_aliasing)post_anti_aliasing_selection;
		}
		ImGui::Checkbox("Alpha to coverage", &m_editor->m_settings.enable_alpha_to_coverage);
		ImGui::Checkbox("Normal maps", &m_editor->m_settings.enable_normal_mapping);
		int lighting_model_selection = (int)m_editor->m_settings.lighting_model;
		if (ImGui::Combo("##Lighting model", &lighting_model_selection, lighting_models.data(), lighting_models.size()))
		{
			m_editor->m_settings.lighting_model = (lighting_model)lighting_model_selection;
		}
		ImGui::Checkbox("Specular AA", &m_editor->m_settings.enable_specular_anti_aliasing);
		int material_debug_selection = (int)m_editor->m_settings.material_debug;
		if (ImGui::Combo("##Material debug", &material_debug_selection, material_debug_views.data(),
		                 material_debug_views.size()))
		{
			m_editor->m_settings.material_debug = (material_debug)material_debug_selection;
		}
		int tone_mapper_selection = (int)m_editor->m_settings.tone_mapper;
		if (ImGui::Combo("##Tone mapping", &tone_mapper_selection, tone_mappers.data(), tone_mappers.size()))
		{
			m_editor->m_settings.tone_mapper = (tone_mapper)tone_mapper_selection;
		}
		ImGui::DragFloat("Exposure", &m_editor->m_settings.exposure, 0.05f, -10.0f, 10.0f, "%+.2f EV",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::SeparatorText("Shadows");
		int pcf_selection = (int)m_editor->m_settings.shadow_pcf_radius;
		if (ImGui::Combo("##PCF", &pcf_selection, pcf_kernels.data(), pcf_kernels.size()))
		{
			m_editor->m_settings.shadow_pcf_radius = (u32)pcf_selection;
		}
		/* Powers of two from 1024. */
		int shadow_map_size_selection = std::countr_zero(m_editor->m_settings.shadow_map_size) - 10;
		if (ImGui::Combo("##Shadow map size", &shadow_map_size_selection, shadow_map_sizes.data(),
		                 shadow_map_sizes.size()))
		{
			m_editor->m_settings.shadow_map_size = 1024u << shadow_map_size_selection;
		}
		ImGui::DragFloat("Distance", &m_editor->m_settings.shadow_distance, 0.5f, 1.0f, 256.0f, "%.1f m",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Split", &m_editor->m_settings.shadow_cascade_split_lambda, 0.01f, 0.0f, 1.0f, "%.2f",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Blend", &m_editor->m_settings.shadow_cascade_blend, 0.01f, 0.0f, 0.5f, "%.2f",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::Checkbox("Show cascades", &m_editor->m_settings.shadow_cascade_debug);
		ImGui::SeparatorText("Shadow bias");
		ImGui::DragFloat("Constant", &m_editor->m_settings.shadow_depth_bias_constant, 1.0f, 0.0f, 1000.0f, "%.0f",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Slope", &m_editor->m_settings.shadow_depth_bias_slope, 0.05f, 0.0f, 20.0f, "%.2f",
		                 ImGuiSliderFlags_AlwaysClamp);
		ImGui::DragFloat("Normal", &m_editor->m_settings.shadow_normal_offset, 0.05f, 0.0f, 10.0f, "%.2f texels",
		                 ImGuiSliderFlags_AlwaysClamp);
	}
	ImGui::End();
}

void ui::generate_debug()
{
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::Begin("Debug", nullptr, default_window_flags);
	{
		const frame_time_history::clock::time_point now = frame_time_history::clock::now();
		if (m_last_frame_time.has_value())
		{
			m_frame_time_ms = std::chrono::duration<float, std::milli>(now - *m_last_frame_time).count();
			m_frame_time_history.add(now, m_frame_time_ms);
		}
		m_last_frame_time = now;

		const std::array<float, frame_time_history::bucket_count> &max_frame_times =
		    m_frame_time_history.m_max_frame_time_ms;
		const float max_frame_time = *std::max_element(max_frame_times.begin(), max_frame_times.end());
		char overlay[32] = {};
		snprintf(overlay, sizeof(overlay), "max %.2f ms", max_frame_time);
		/* Headroom above the highest spike so it doesn't touch the top. */
		const float scale_max = std::max(max_frame_time * 1.25f, 0.1f);
		ImGui::PlotLines("##frame_time", max_frame_times.data(), (int)max_frame_times.size(),
		                 (int)m_frame_time_history.get_oldest_bucket(), overlay, 0.0f, scale_max,
		                 ImVec2(ImGui::GetWindowWidth(), ImGui::GetWindowHeight() * 0.2f));

		float window_width = ImGui::GetWindowSize().x / 2.0f;
		float ms_text_width = ImGui::CalcTextSize(" MS %.1f").x;
		ImGui::SetCursorPosX((window_width - ms_text_width) * 0.5f);
		ImGui::Text(" MS %.1f", m_frame_time_ms);

		ImGui::SameLine(ImGui::GetWindowWidth() / 2.0f);
		float fps_text_width = ImGui::CalcTextSize("FPS %.1f").x;
		ImGui::SetCursorPosX(window_width + (window_width - fps_text_width) * 0.5f);
		ImGui::Text("FPS %.1f", ImGui::GetIO().Framerate);

		/* The render graph's passes in the order they run this frame, each with the textures it reads and writes, and
		 * the barriers it waits at before running. */
		ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4, 2));
		constexpr ImGuiTableFlags table_flags =
		    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX;
		if (ImGui::BeginTable("##passes", 2, table_flags))
		{
			ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("Waits", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableHeadersRow();
			const std::vector<render_pass *> &passes = m_editor->m_render_graph.get_execution_order();
			for (size_t pass_idx = 0; pass_idx < passes.size(); ++pass_idx)
			{
				const render_pass &pass = *passes[pass_idx];
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				const bool open = ImGui::TreeNodeEx(
				    pass.m_name.c_str(), ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_NoTreePushOnOpen,
				    "%zu. %s", pass_idx + 1, pass.m_name.c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%zu", pass.get_barrier_count());
				if (!open)
				{
					continue;
				}
				/* Less indented than a tree level, so long texture names fit. */
				constexpr float indent = 12.0f;
				for (const render_texture_access &access : pass.get_texture_accesses())
				{
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::Indent(indent);
					ImGui::TextDisabled("%s", access.is_write() ? "writes" : "reads");
					/* The window has no item spacing, so add a space between the words. */
					ImGui::SameLine(0.0f, ImGui::CalcTextSize(" ").x);
					ImGui::Text("%s", access.texture->m_name.c_str());
					ImGui::Unindent(indent);
					ImGui::TableNextColumn();
					if (access.barrier)
					{
						ImGui::Text("1");
					}
				}
			}
			ImGui::EndTable();
		}
		ImGui::PopStyleVar();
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
		ImGui::Image((ImTextureID)m_viewport_texture.m_descriptor_set, size);

		/* ImGui works in window coordinates, the viewport is rendered in pixels. */
		const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
		m_editor->m_settings.viewport_width = std::max((u32)(size.x * scale.x), 1u);
		m_editor->m_settings.viewport_height = std::max((u32)(size.y * scale.y), 1u);
	}
	ImGui::End();
	ImGui::PopStyleVar();
}

void ui::update_texture(ui_texture &ui_texture, const vulkan::image_view &image_view)
{
	if (image_view.m_handle == ui_texture.m_image_view)
	{
		return;
	}

	if (VK_NULL_HANDLE != ui_texture.m_descriptor_set)
	{
		m_editor->m_context.defer_destroy([descriptor_set = ui_texture.m_descriptor_set]()
		                                  { ImGui_ImplVulkan_RemoveTexture(descriptor_set); });
	}
	ui_texture.m_image_view = image_view.m_handle;
	ui_texture.m_descriptor_set = ImGui_ImplVulkan_AddTexture(m_editor->m_context.m_default_sampler.m_handle,
	                                                          ui_texture.m_image_view, VK_IMAGE_LAYOUT_GENERAL);
}
