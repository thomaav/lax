#include <algorithm>
#include <array>
#include <future>
#include <limits>

#include <platform/input.h>
#include <renderer/vulkan/context.h>

#include "log.h"
#include "object.h"

void add_scene_bindings(vulkan::pipeline &pipeline)
{
	pipeline.add_binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
	pipeline.add_binding(1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
	pipeline.add_binding(2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
	pipeline.add_binding(3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
	pipeline.add_binding(4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
}

void skybox::build(vulkan::context &context, VkFormat color_format, VkSampleCountFlagBits sample_count)
{
	static constexpr const char *face_paths[6] = {
		"bin/assets/images/skybox/right.jpg", "bin/assets/images/skybox/left.jpg",
		"bin/assets/images/skybox/top.jpg",   "bin/assets/images/skybox/bottom.jpg",
		"bin/assets/images/skybox/front.jpg", "bin/assets/images/skybox/back.jpg",
	};
	std::array<assets::image, 6> faces = {};
	{
		std::array<std::future<void>, 6> loads = {};
		for (size_t i = 0; i < faces.size(); ++i)
		{
			loads[i] = std::async(std::launch::async, [&faces, i]() { faces[i].load(face_paths[i]); });
		}
		for (auto &load : loads)
		{
			load.wait();
		}
	}

	m_sampler = &context.m_default_sampler;
	m_texture.build(context, {
	                             .m_format = VK_FORMAT_R8G8B8A8_SRGB,
	                             .m_width = (u32)faces[0].m_width,
	                             .m_height = (u32)faces[0].m_height,
	                             .m_usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
	                             .m_layers = 6,
	                             .m_cube = true,
	                         });

	/* (TODO, thoave01): Add `fill` etc. to texture as well. */
	for (u32 i = 0; i < faces.size(); ++i)
	{
		m_texture.m_image.fill_layer(context, faces[i].m_data.data(), faces[i].m_data.size(), i);
	}

	/* Pipeline. */
	m_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/skybox.vert.spv");
	m_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/skybox.frag.spv");
	add_scene_bindings(m_pipeline);
	m_pipeline.set_color_format(color_format);
	m_pipeline.set_sample_count(sample_count);
	m_pipeline.build(context.m_device);

	/* Uniforms. */
	m_uniforms.model = glm::mat4(1.0f);
}

void skybox::draw(vulkan::command_buffer &command_buffer)
{
	command_buffer.bind_pipeline(m_pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
	command_buffer.push_constants(m_uniforms);
	command_buffer.set_texture(1, m_texture, *m_sampler, VK_PIPELINE_BIND_POINT_GRAPHICS);
	vkCmdDraw(command_buffer.m_handle, 36, 1, /* firstVertex = */ 0, /* firstInstance = */ 0);
}

void skybox::update_material(vulkan::context &context, VkSampleCountFlagBits sample_count)
{
	m_pipeline.set_sample_count(sample_count);
	m_pipeline.update(context);
}

void mesh_pipelines::build(vulkan::context &context, VkFormat color_format, VkSampleCountFlagBits sample_count,
                           VkFormat shadow_map_format)
{
	/* Masked materials get their own fragment shader, since a shader that can discard prevents some early depth test
	 * optimizations even for fragments it keeps. */
	m_opaque.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/basic.vert.spv");
	m_opaque.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/basic.frag.spv");
	m_masked.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/basic.vert.spv");
	m_masked.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/basic_mask.frag.spv");
	m_masked_alpha_to_coverage.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT,
	                                      "bin/assets/shaders/basic.vert.spv");
	m_masked_alpha_to_coverage.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT,
	                                      "bin/assets/shaders/basic_mask_a2c.frag.spv");
	m_masked_alpha_to_coverage.set_alpha_to_coverage(VK_TRUE);
	for (vulkan::pipeline *pipeline : { &m_opaque, &m_masked, &m_masked_alpha_to_coverage })
	{
		add_scene_bindings(*pipeline);
		pipeline->set_dynamic_cull_mode();
		pipeline->set_color_format(color_format);
		pipeline->set_sample_count(sample_count);
		pipeline->build(context.m_device);
	}
	m_sample_count = sample_count;

	/* Opaque meshes need no fragment shader for depth alone. */
	m_shadow_opaque.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/shadow.vert.spv");
	m_shadow_masked.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/shadow.vert.spv");
	m_shadow_masked.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT,
	                           "bin/assets/shaders/shadow_mask.frag.spv");
	for (vulkan::pipeline *pipeline : { &m_shadow_opaque, &m_shadow_masked })
	{
		add_scene_bindings(*pipeline);
		pipeline->set_dynamic_cull_mode();
		pipeline->set_dynamic_depth_bias();
		pipeline->set_color_format(VK_FORMAT_UNDEFINED);
		pipeline->set_depth_format(shadow_map_format);
		pipeline->build(context.m_device);
	}
}

void mesh_pipelines::update(vulkan::context &context, VkSampleCountFlagBits sample_count)
{
	for (vulkan::pipeline *pipeline : { &m_opaque, &m_masked, &m_masked_alpha_to_coverage })
	{
		pipeline->set_sample_count(sample_count);
		pipeline->update(context);
	}
	m_sample_count = sample_count;
}

const vulkan::pipeline &mesh_pipelines::get_masked() const
{
	return m_alpha_to_coverage && m_sample_count != VK_SAMPLE_COUNT_1_BIT ? m_masked_alpha_to_coverage : m_masked;
}

void static_mesh::build(vulkan::context &context, ref<assets::model> model, const mesh_pipelines &pipelines,
                        const vulkan::sampler &sampler)
{
	m_model = model;
	m_sampler = &sampler;
	m_pipelines = &pipelines;

	/* Vertex and index buffers. */
	m_meshes.reserve(m_model->m_meshes.size());
	m_bounds_min = glm::vec3(std::numeric_limits<float>::max());
	m_bounds_max = glm::vec3(std::numeric_limits<float>::lowest());
	for (const assets::mesh &mesh : m_model->m_meshes)
	{
		gpu_mesh &gpu_mesh = m_meshes.emplace_back();
		for (const vertex &vertex : mesh.m_vertices)
		{
			const glm::vec3 position = glm::vec3(mesh.m_transform * glm::vec4(vertex.position, 1.0f));
			m_bounds_min = glm::min(m_bounds_min, position);
			m_bounds_max = glm::max(m_bounds_max, position);
		}

		const VkDeviceSize vertices_size = sizeof(mesh.m_vertices[0]) * mesh.m_vertices.size();
		gpu_mesh.m_vertex_buffer = context.m_resource_allocator.allocate_buffer(
		    VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertices_size, vulkan::buffer_memory::gpu_only);
		gpu_mesh.m_vertex_buffer.upload(context, mesh.m_vertices.data(), vertices_size);

		/* Halve the index buffer when every index fits in 16 bits. */
		std::vector<u16> indices_u16 = {};
		const void *indices = mesh.m_indices.data();
		VkDeviceSize indices_size = sizeof(u32) * mesh.m_indices.size();
		if (mesh.m_vertices.size() <= 65536)
		{
			indices_u16.assign(mesh.m_indices.begin(), mesh.m_indices.end());
			indices = indices_u16.data();
			indices_size = sizeof(u16) * indices_u16.size();
			gpu_mesh.m_index_type = VK_INDEX_TYPE_UINT16;
		}
		gpu_mesh.m_index_buffer = context.m_resource_allocator.allocate_buffer(
		    VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indices_size, vulkan::buffer_memory::gpu_only);
		gpu_mesh.m_index_buffer.upload(context, indices, indices_size);
		gpu_mesh.m_index_count = mesh.m_indices.size();
	}

	/* Textures. */
	m_textures.reserve(m_model->m_images.size());
	for (const assets::image &image : m_model->m_images)
	{
		uref<vulkan::texture> &texture = m_textures.emplace_back(make_uref<vulkan::texture>());
		texture->build(context, { .m_format = image.m_srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM,
		                          .m_width = (u32)image.m_width,
		                          .m_height = (u32)image.m_height,
		                          .m_usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
		                                     VK_IMAGE_USAGE_SAMPLED_BIT,
		                          .m_mipmapped = true });
		texture->m_image.fill(context, image.m_data.data(), image.m_data.size());
		texture->m_image.generate_mipmaps(context);
	}
}

void static_mesh::draw(vulkan::command_buffer &command_buffer)
{
	/* Opaque meshes first, so their depth can reject hidden masked fragments, which are more expensive. Blended
	 * materials are not supported yet, and are drawn as opaque. */
	const vulkan::pipeline *bound_pipeline = nullptr;
	for (const bool masked : { false, true })
	{
		for (size_t mesh_idx = 0; mesh_idx < m_meshes.size(); ++mesh_idx)
		{
			const assets::mesh &mesh = m_model->m_meshes[mesh_idx];
			const assets::material &material = m_model->m_materials[mesh.m_material];
			if ((material.m_alpha_mode == assets::alpha_mode::mask) != masked)
			{
				continue;
			}

			const vulkan::pipeline &pipeline = masked ? m_pipelines->get_masked() : m_pipelines->m_opaque;
			if (&pipeline != bound_pipeline)
			{
				command_buffer.bind_pipeline(pipeline, VK_PIPELINE_BIND_POINT_GRAPHICS);
				bound_pipeline = &pipeline;
			}
			draw_mesh(command_buffer, mesh_idx, material_textures::all);
		}
	}
}

void static_mesh::draw_shadow(vulkan::command_buffer &command_buffer, bool masked)
{
	for (size_t mesh_idx = 0; mesh_idx < m_meshes.size(); ++mesh_idx)
	{
		const assets::mesh &mesh = m_model->m_meshes[mesh_idx];
		const assets::material &material = m_model->m_materials[mesh.m_material];
		if ((material.m_alpha_mode == assets::alpha_mode::mask) == masked)
		{
			/* Only the masked shadow pipeline samples the base color, for its alpha. */
			draw_mesh(command_buffer, mesh_idx, masked ? material_textures::base_color : material_textures::none);
		}
	}
}

void static_mesh::draw_mesh(vulkan::command_buffer &command_buffer, size_t mesh_idx, material_textures textures)
{
	const assets::mesh &mesh = m_model->m_meshes[mesh_idx];
	const assets::material &material = m_model->m_materials[mesh.m_material];
	const gpu_mesh &gpu_mesh = m_meshes[mesh_idx];

	command_buffer.set_cull_mode(material.m_double_sided ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
	const mesh_uniforms uniforms = {
		.model = m_uniforms.model * mesh.m_transform,
		.base_color_factor = material.m_base_color_factor,
		.alpha_cutoff = material.m_alpha_cutoff,
		.metallic_factor = material.m_metallic_factor,
		.roughness_factor = material.m_roughness_factor,
	};
	command_buffer.push_constants(uniforms);
	constexpr VkDeviceSize offset = 0;
	vkCmdBindVertexBuffers(command_buffer.m_handle, 0, 1, &gpu_mesh.m_vertex_buffer.m_handle, &offset);
	vkCmdBindIndexBuffer(command_buffer.m_handle, gpu_mesh.m_index_buffer.m_handle, 0, gpu_mesh.m_index_type);
	if (textures != material_textures::none)
	{
		command_buffer.set_texture(1, *m_textures[material.m_base_color_image], *m_sampler,
		                           VK_PIPELINE_BIND_POINT_GRAPHICS);
	}
	if (textures == material_textures::all)
	{
		command_buffer.set_texture(3, *m_textures[material.m_normal_image], *m_sampler,
		                           VK_PIPELINE_BIND_POINT_GRAPHICS);
		command_buffer.set_texture(4, *m_textures[material.m_metallic_roughness_image], *m_sampler,
		                           VK_PIPELINE_BIND_POINT_GRAPHICS);
	}
	vkCmdDrawIndexed(command_buffer.m_handle, gpu_mesh.m_index_count,
	                 /* instanceCount = */ 1, /* firstIndex = */ 0, /* vertexOffset = */ 0,
	                 /* firstInstance = */ 0);
}

void camera::build(glm::vec3 position, glm::vec3 target)
{
	m_position = position;
	m_forward = glm::normalize(target - position);

	m_up = glm::vec3(0.0f, 1.0f, 0.0f);
	m_yaw = glm::degrees(atan2(m_forward.z, m_forward.x));
	m_pitch = glm::degrees(asin(m_forward.y));
	m_view = glm::lookAt(m_position, m_position + m_forward, m_up);

	m_fov = glm::radians(75.0f);
	m_aspect_ratio = 16.0f / 9.0f;
	m_near = 0.1f;
	m_far = 256.0f;
	m_projection = glm::perspectiveRH_ZO(m_fov, m_aspect_ratio, m_near, m_far);
}

void camera::update(float aspect_ratio)
{
	m_aspect_ratio = aspect_ratio;

	bool w_pressed = input::is_key_pressed(GLFW_KEY_W);
	bool a_pressed = input::is_key_pressed(GLFW_KEY_A);
	bool s_pressed = input::is_key_pressed(GLFW_KEY_S);
	bool d_pressed = input::is_key_pressed(GLFW_KEY_D);
	double mouse_x, mouse_y;
	input::get_mouse_position(mouse_x, mouse_y);
	bool right_mouse_pressed = input::is_mouse_button_pressed(GLFW_MOUSE_BUTTON_RIGHT);
	bool middle_mouse_pressed = input::is_mouse_button_pressed(GLFW_MOUSE_BUTTON_MIDDLE);

	static float last_frame = glfwGetTime();
	float current_frame = glfwGetTime();
	float delta_frame = current_frame - last_frame;
	float camera_speed = m_speed * delta_frame;
	last_frame = current_frame;

	static double last_mouse_x = mouse_x;
	static double last_mouse_y = mouse_y;
	if (right_mouse_pressed)
	{
		m_yaw += (float)(mouse_x - last_mouse_x) * m_rotate_degrees_per_pixel;
		m_pitch = std::clamp(m_pitch + (float)(last_mouse_y - mouse_y) * m_rotate_degrees_per_pixel, -89.0f, 89.0f);
		m_forward.x = cos(glm::radians(m_yaw)) * cos(glm::radians(m_pitch));
		m_forward.y = sin(glm::radians(m_pitch));
		m_forward.z = sin(glm::radians(m_yaw)) * cos(glm::radians(m_pitch));
	}
	if (middle_mouse_pressed)
	{
		m_position += m_up * (float)(last_mouse_y - mouse_y) * m_pan_units_per_pixel;
		m_position +=
		    glm::normalize(glm::cross(m_forward, m_up)) * (float)(mouse_x - last_mouse_x) * m_pan_units_per_pixel;
	}
	last_mouse_x = mouse_x;
	last_mouse_y = mouse_y;

	if (w_pressed)
	{
		m_position += m_forward * camera_speed;
	}
	if (a_pressed)
	{
		m_position -= glm::normalize(glm::cross(m_forward, m_up)) * camera_speed;
	}
	if (s_pressed)
	{
		m_position -= m_forward * camera_speed;
	}
	if (d_pressed)
	{
		m_position += glm::normalize(glm::cross(m_forward, m_up)) * camera_speed;
	}

	m_view = glm::lookAt(m_position, m_position + m_forward, m_up);
	m_projection = glm::perspectiveRH_ZO(m_fov, m_aspect_ratio, m_near, m_far);
}
