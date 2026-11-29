#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <glm/glm.hpp>
#pragma clang diagnostic pop
// clang-format on

/* Light reaching every surface equally from all directions, standing in for indirect light. */
struct ambient_light
{
	bool m_enabled = true;
	glm::vec3 m_color = glm::vec3(1.0f);
	float m_intensity = 1.0f;
};

/* Light from infinitely far away, like the sun, so all its rays are parallel. */
struct directional_light
{
	bool m_enabled = true;
	glm::vec3 m_color = glm::vec3(1.0f);
	float m_intensity = 1.0f;
	/* The direction the light travels in. */
	glm::vec3 m_direction = glm::vec3(0.0f, -1.0f, 0.0f);
	/* There is one shadow map, for the first enabled light that casts shadows. */
	bool m_cast_shadows = true;
};

/* Light emitted equally in all directions from a point, fading with distance. */
struct point_light
{
	bool m_enabled = true;
	glm::vec3 m_color = glm::vec3(1.0f);
	float m_intensity = 1.0f;
	glm::vec3 m_position = glm::vec3(0.0f);
	/* Distance at which the light has faded out completely. */
	float m_range = 10.0f;
};

/* A point light limited to a cone, like a flashlight. */
struct spot_light
{
	bool m_enabled = true;
	glm::vec3 m_color = glm::vec3(1.0f);
	float m_intensity = 1.0f;
	glm::vec3 m_position = glm::vec3(0.0f);
	/* The direction the cone points in. */
	glm::vec3 m_direction = glm::vec3(0.0f, -1.0f, 0.0f);
	/* Distance at which the light has faded out completely. */
	float m_range = 10.0f;
	/* Angles from the cone's axis, in radians, as in glTF. Full intensity inside the inner angle, fading out to none at
	 * the outer angle. */
	float m_inner_cone_angle = 0.0f;
	float m_outer_cone_angle = glm::radians(45.0f);
};
