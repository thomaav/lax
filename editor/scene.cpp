#include <algorithm>
#include <limits>

#include "scene.h"

static vulkan::sampler_info get_mesh_sampler_info(const settings &settings)
{
	return { .m_mipmapping = settings.enable_mipmapping, .m_max_anisotropy = settings.max_anisotropy };
}

void scene::build(vulkan::context &context, const settings &settings)
{
	/* Camera. */
	/* Sponza's nave runs along the x axis, about 30 m long. Start at one end, looking down it. */
	const glm::vec3 camera_position = glm::vec3(-10.0f, 2.0f, 0.0f);
	const glm::vec3 camera_target = glm::vec3(0.0f, 2.0f, 0.0f);
	m_camera.build(camera_position, camera_target);

	/* Static mesh objects. */
	m_mesh_pipelines.build(context, settings.hdr_color_format, settings.sample_count, sun_shadow_map_format);
	m_mesh_sampler_info = get_mesh_sampler_info(settings);
	m_mesh_sampler.build(context.m_device, m_mesh_sampler_info);
	m_shadow_sampler.build(context.m_device,
	                       { .m_mipmapping = false, .m_max_anisotropy = 1.0f, .m_depth_compare = true });
	ref<assets::model> sponza = make_ref<assets::model>();
	sponza->load("bin/assets/models/Sponza.glb");
	ref<static_mesh> sponza_mesh = make_ref<static_mesh>();
	sponza_mesh->build(context, sponza, m_mesh_pipelines, m_mesh_sampler);
	m_static_mesh_storage[create_entity()] = sponza_mesh;

	/* Skybox object. */
	entity skybox_e = create_entity();
	m_skybox_storage[skybox_e] = make_ref<skybox>();
	m_skybox_storage[skybox_e]->build(context, settings.hdr_color_format, settings.sample_count);
	m_default_pipeline = &m_skybox_storage[skybox_e]->m_pipeline;

	/* Lights. A faint blue sky ambient, a warm sun shining in through the open roof, a torch-like point light in the
	 * middle of the courtyard, and a cool spot light shining down on the floor in front of the camera. A white diffuse
	 * surface facing a light reflects 1/pi of it towards the camera, hence the factors of pi. The ambient light is
	 * already what reaches the camera off a white surface. */
	m_ambient_light_storage[create_entity()] = { .m_color = glm::vec3(0.6f, 0.7f, 1.0f), .m_intensity = 0.5f };
	m_directional_light_storage[create_entity()] = {
		.m_color = glm::vec3(1.0f, 0.95f, 0.85f),
		.m_intensity = 3.0f * glm::pi<float>(),
		.m_direction = glm::normalize(glm::vec3(0.3f, -1.0f, 0.2f)),
	};
	m_point_light_storage[create_entity()] = {
		.m_color = glm::vec3(1.0f, 0.7f, 0.4f),
		.m_intensity = 20.0f * glm::pi<float>(),
		.m_position = glm::vec3(0.0f, 3.0f, 0.0f),
		.m_range = 15.0f,
	};
	m_spot_light_storage[create_entity()] = {
		.m_color = glm::vec3(0.6f, 0.8f, 1.0f),
		.m_intensity = 60.0f * glm::pi<float>(),
		.m_position = glm::vec3(-4.0f, 6.0f, 0.0f),
		.m_direction = glm::normalize(glm::vec3(0.2f, -1.0f, 0.0f)),
		.m_range = 20.0f,
		.m_inner_cone_angle = glm::radians(15.0f),
		.m_outer_cone_angle = glm::radians(25.0f),
	};

	/* Grid. */
	m_grid_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_VERTEX_BIT, "bin/assets/shaders/grid.vert.spv");
	m_grid_pipeline.add_shader(context.m_device, VK_SHADER_STAGE_FRAGMENT_BIT, "bin/assets/shaders/grid.frag.spv");
	add_scene_bindings(m_grid_pipeline);
	m_grid_pipeline.set_color_format(settings.hdr_color_format);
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
	m_uniforms.camera_position = glm::vec4(m_camera.get_position(), 1.0f);
	m_uniforms.sun_shadow_pcf_radius = settings.shadow_pcf_radius;

	/* Update lights. Lights beyond what the shaders support are ignored. */
	m_uniforms.ambient = glm::vec4(0.0f);
	for (const auto &[e, light] : m_ambient_light_storage)
	{
		if (light.m_enabled)
		{
			m_uniforms.ambient += glm::vec4(light.m_color * light.m_intensity, 0.0f);
		}
	}
	/* The shadow map is for directional_lights[0], so the first enabled light that casts shadows goes there. */
	m_sun_shadow_light.reset();
	for (const auto &[e, light] : m_directional_light_storage)
	{
		if (light.m_enabled && light.m_cast_shadows)
		{
			m_sun_shadow_light = e;
			break;
		}
	}
	m_uniforms.sun_shadow_enabled = m_sun_shadow_light.has_value();
	m_uniforms.sun_shadow_cascade_debug = settings.shadow_cascade_debug;
	m_uniforms.normal_mapping = settings.enable_normal_mapping;
	m_uniforms.material_debug = (u32)settings.material_debug;
	m_uniforms.lighting_model = (u32)settings.lighting_model;
	m_uniforms.specular_anti_aliasing = settings.enable_specular_anti_aliasing;
	m_uniforms.directional_light_count = 0;
	auto add_directional_light = [this](const directional_light &light)
	{
		m_uniforms.directional_lights[m_uniforms.directional_light_count++] = {
			.direction = glm::vec4(-glm::normalize(light.m_direction), 0.0f),
			.radiance = glm::vec4(light.m_color * light.m_intensity, 0.0f),
		};
	};
	if (m_sun_shadow_light.has_value())
	{
		add_directional_light(m_directional_light_storage[*m_sun_shadow_light]);
	}
	for (const auto &[e, light] : m_directional_light_storage)
	{
		if (light.m_enabled && e != m_sun_shadow_light && m_uniforms.directional_light_count < max_directional_lights)
		{
			add_directional_light(light);
		}
	}
	m_uniforms.point_light_count = 0;
	for (const auto &[e, light] : m_point_light_storage)
	{
		if (light.m_enabled && m_uniforms.point_light_count < max_point_lights)
		{
			m_uniforms.point_lights[m_uniforms.point_light_count++] = {
				.position_range = glm::vec4(light.m_position, light.m_range),
				.radiance = glm::vec4(light.m_color * light.m_intensity, 0.0f),
			};
		}
	}
	m_uniforms.spot_light_count = 0;
	for (const auto &[e, light] : m_spot_light_storage)
	{
		if (light.m_enabled && m_uniforms.spot_light_count < max_spot_lights)
		{
			/* As in KHR_lights_punctual, a linear ramp in cos(angle) from 0 at the outer angle to 1 at the inner angle,
			 * squared in the shader. Clamped to avoid a division by zero when the angles are equal. */
			const float cos_outer = std::cos(light.m_outer_cone_angle);
			const float cos_inner = std::cos(light.m_inner_cone_angle);
			const float cone_scale = 1.0f / std::max(cos_inner - cos_outer, 0.001f);
			const float cone_offset = -cos_outer * cone_scale;
			m_uniforms.spot_lights[m_uniforms.spot_light_count++] = {
				.position_range = glm::vec4(light.m_position, light.m_range),
				.direction_cone_scale = glm::vec4(glm::normalize(light.m_direction), cone_scale),
				.radiance_cone_offset = glm::vec4(light.m_color * light.m_intensity, cone_offset),
			};
		}
	}
	update_sun_shadow(settings);

	/* Update materials. */
	m_mesh_pipelines.m_alpha_to_coverage = settings.enable_alpha_to_coverage;
	if (m_sample_count != settings.sample_count)
	{
		m_sample_count = settings.sample_count;

		m_mesh_pipelines.update(context, settings.sample_count);
		for (auto &[e, skybox] : m_skybox_storage)
		{
			skybox->update_material(context, settings.sample_count);
		}
		m_grid_pipeline.set_sample_count(settings.sample_count);
		m_grid_pipeline.update(context);
	}

	/* Update samplers. */
	const vulkan::sampler_info mesh_sampler_info = get_mesh_sampler_info(settings);
	if (m_mesh_sampler_info != mesh_sampler_info)
	{
		m_mesh_sampler_info = mesh_sampler_info;
		m_mesh_sampler.update(context, m_mesh_sampler_info);
	}
}

void scene::update_sun_shadow(const settings &settings)
{
	m_sun_shadow_view_projections.reset();
	if (!m_sun_shadow_light.has_value() || m_static_mesh_storage.empty())
	{
		return;
	}

	/* The sun's rays are parallel, so its shadow map is an orthographic projection looking along them. Only the
	 * direction matters, so the view sits at the origin. lookAt needs an up vector that isn't parallel to it. */
	const glm::vec3 towards_light = glm::vec3(m_uniforms.directional_lights[0].direction);
	const glm::vec3 up = std::abs(towards_light.y) > 0.999f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	const glm::mat4 view = glm::lookAt(glm::vec3(0.0f), -towards_light, up);

	/* Every mesh's bounding box, as seen by the light. Each cascade's depth range covers all of it, so anything
	 * between the sun and a cascade's part of the view casts shadows into it. */
	glm::vec3 scene_min = glm::vec3(std::numeric_limits<float>::max());
	glm::vec3 scene_max = glm::vec3(std::numeric_limits<float>::lowest());
	for (const auto &[e, static_mesh] : m_static_mesh_storage)
	{
		const glm::mat4 model_to_light = view * static_mesh->m_uniforms.model;
		for (u32 corner = 0; corner < 8; ++corner)
		{
			const glm::vec3 position =
			    glm::vec3(corner & 1 ? static_mesh->m_bounds_max.x : static_mesh->m_bounds_min.x,
			              corner & 2 ? static_mesh->m_bounds_max.y : static_mesh->m_bounds_min.y,
			              corner & 4 ? static_mesh->m_bounds_max.z : static_mesh->m_bounds_min.z);
			const glm::vec3 light_position = glm::vec3(model_to_light * glm::vec4(position, 1.0f));
			scene_min = glm::min(scene_min, light_position);
			scene_max = glm::max(scene_max, light_position);
		}
	}

	/* Split the view by distance from the camera, up to the shadow distance. Perspective makes things shrink with
	 * distance, so even splits waste resolution far away, while splits growing by a constant factor (logarithmic) give
	 * every cascade texels of the same size on screen but leave the first one tiny. Blend between the two. */
	const float near = m_camera.get_near();
	const float far = m_camera.get_far();
	const float shadow_distance = std::clamp(settings.shadow_distance, near, far);
	std::array<float, sun_shadow_cascade_count + 1> splits = { near };
	for (u32 cascade = 1; cascade <= sun_shadow_cascade_count; ++cascade)
	{
		const float fraction = (float)cascade / (float)sun_shadow_cascade_count;
		const float even = near + (shadow_distance - near) * fraction;
		const float logarithmic = near * std::pow(shadow_distance / near, fraction);
		splits[cascade] = glm::mix(even, logarithmic, settings.shadow_cascade_split_lambda);
	}

	/* How far the frustum's corners are from the view axis, per unit of distance along it: half the diagonal of the
	 * view at distance 1. */
	const float tan_half_fov = std::tan(m_camera.get_fov() / 2.0f);
	const float corner_spread =
	    tan_half_fov * std::sqrt(1.0f + m_camera.get_aspect_ratio() * m_camera.get_aspect_ratio());

	m_sun_shadow_view_projections.emplace();
	for (u32 cascade = 0; cascade < sun_shadow_cascade_count; ++cascade)
	{
		/* Fit a sphere around the part of the frustum between this cascade's splits, rather than a box. The slice keeps
		 * its shape however the camera turns, so the sphere's radius, and with it the size of the shadow map's texels,
		 * stays the same. A box fitted to the slice would change size as it turns, scaling the texels and making shadow
		 * edges shimmer.
		 *
		 * The slice's corners are start * corner_spread from the view axis at its start, and end * corner_spread at its
		 * end. The tightest sphere is centered on the view axis, x past the start, where it is as far from the corners
		 * at the start as from those at the end: x^2 + start_radius^2 = (length - x)^2 + end_radius^2. It's no further
		 * along than the end, as then the corners at the end alone decide its size.
		 *
		 * It's computed from the camera's field of view rather than from the frustum's corners in world space. Those
		 * come from inverting the camera's matrices, which rounds differently as the camera moves, changing the radius
		 * by centimeters from frame to frame. */
		const float end = splits[cascade + 1];
		/* Blended with the next cascade over the end of its length. That band is also drawn from the next cascade, so
		 * each cascade starts that far before its split. */
		const float blend_width = settings.shadow_cascade_blend * (end - splits[cascade]);
		m_uniforms.sun_shadow_cascade_blend_widths[cascade] = blend_width;
		const float start =
		    cascade == 0 ? splits[0] : splits[cascade] - m_uniforms.sun_shadow_cascade_blend_widths[cascade - 1];
		const float length = end - start;
		const float start_radius = start * corner_spread;
		const float end_radius = end * corner_spread;
		const float x = std::min(
		    (length * length + end_radius * end_radius - start_radius * start_radius) / (2.0f * length), length);
		const float radius = std::sqrt(
		    std::max(x * x + start_radius * start_radius, (length - x) * (length - x) + end_radius * end_radius));
		const glm::vec3 center = m_camera.get_position() + m_camera.get_forward() * (start + x);

		/* Half the width of the square the shadow map covers, as seen by the light, and its center. */
		float half_size = radius;
		glm::vec2 light_center = glm::vec2(view * glm::vec4(center, 1.0f));
		float texel_size = 2.0f * half_size / (float)settings.shadow_map_size;
		const glm::vec2 scene_size = glm::vec2(scene_max - scene_min);
		if (std::max(scene_size.x, scene_size.y) < 2.0f * radius)
		{
			/* The whole scene fits in a smaller square than the sphere's, so cover that instead: nothing outside it
			 * casts or receives shadows. It only moves when the light turns or the scene changes, not with the camera,
			 * so it's as stable as the sphere. */
			half_size = std::max(scene_size.x, scene_size.y) / 2.0f;
			light_center = glm::vec2(scene_min + scene_max) / 2.0f;
			texel_size = 2.0f * half_size / (float)settings.shadow_map_size;
		}
		else
		{
			/* Move the sphere's center, as seen by the light, onto a whole texel. The light's view sits at the origin
			 * and only turns with the light, so texel boundaries then fall on the same places in the world every
			 * frame. As the camera moves, the box jumps a whole texel at a time, and every texel keeps covering exactly
			 * what it covered before, instead of sliding over shadow edges. The radius is a whole number of texels, so
			 * the box's sides land on texel boundaries too. */
			light_center = glm::floor(light_center / texel_size) * texel_size;
		}

		/* The view looks down -z, so the nearest point has the largest z. */
		const glm::mat4 projection =
		    glm::orthoRH_ZO(light_center.x - half_size, light_center.x + half_size, light_center.y - half_size,
		                    light_center.y + half_size, -scene_max.z, -scene_min.z);
		(*m_sun_shadow_view_projections)[cascade] = projection * view;
		m_uniforms.sun_shadow_view_projections[cascade] = projection * view;
		m_uniforms.sun_shadow_cascade_splits[cascade] = splits[cascade + 1];

		/* Wider PCF kernels compare against texels farther from the point, so they need a larger offset. */
		m_uniforms.sun_shadow_normal_offsets[cascade] =
		    settings.shadow_normal_offset * texel_size * (float)(settings.shadow_pcf_radius + 1);
	}
}

entity scene::create_entity()
{
	return m_entity++;
}
