#include "scene.h"

void scene::build(vulkan::context &context, const settings &settings)
{
	/* Camera. */
	const glm::vec3 camera_position = glm::vec3(3.0f, 2.0f, 5.0f);
	const glm::vec3 camera_target = glm::vec3(0.0f);
	m_camera.build(camera_position, camera_target);

	/* Static mesh objects. */
	ref<assets::model> model = make_ref<assets::model>();
	model->load("bin/assets/models/DamagedHelmet.glb");
	for (int x = -2; x <= 2; ++x)
	{
		for (int y = -1; y <= 1; ++y)
		{
			ref<static_mesh> new_static_mesh = make_ref<static_mesh>();
			new_static_mesh->build(context, model, settings.sample_count);
			new_static_mesh->m_uniforms.model =
			    glm::translate(new_static_mesh->m_uniforms.model, glm::vec3((float)x * 2.0f, 0.0f, (float)y * 2.0f));

			entity e = create_entity();
			m_static_mesh_storage[e] = new_static_mesh;
		}
	}

	/* Skybox object. */
	entity skybox_e = create_entity();
	m_skybox_storage[skybox_e] = make_ref<skybox>();
	m_skybox_storage[skybox_e]->build(context, settings.sample_count);
	m_default_pipeline = &m_skybox_storage[skybox_e]->m_pipeline;

	/* Grid. */
	m_grid_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/grid.vert.spv");
	m_grid_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/grid.frag.spv");
	m_grid_pipeline.set_sample_count(settings.sample_count);
	m_grid_pipeline.set_cull_mode(VK_CULL_MODE_NONE);
	m_grid_pipeline.set_blend_enable(VK_TRUE);
	m_grid_pipeline.build(context.m_device);

	m_sample_count = settings.sample_count;
}

void scene::update(vulkan::context &context, const settings &settings)
{
	/* Update camera. */
	m_camera.update((float)settings.viewport_width / (float)settings.viewport_height);

	/* Update uniforms. */
	m_uniforms.view = m_camera.m_view;
	m_uniforms.projection = m_camera.m_projection;
	m_uniforms.enable_mipmapping = settings.enable_mipmapping;

	/* Update materials. */
	if (m_sample_count != settings.sample_count)
	{
		m_sample_count = settings.sample_count;

		for (auto &[e, static_mesh] : m_static_mesh_storage)
		{
			static_mesh->update_material(context, settings.sample_count);
		}
		for (auto &[e, skybox] : m_skybox_storage)
		{
			skybox->update_material(context, settings.sample_count);
		}
		m_grid_pipeline.set_sample_count(settings.sample_count);
		m_grid_pipeline.update(context);
	}
}

entity scene::create_entity()
{
	return m_entity++;
}
