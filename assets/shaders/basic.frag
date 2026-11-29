#version 460

layout(location = 0) in vec2 uv;
layout(location = 1) in vec3 normal_in;
layout(location = 2) in vec3 position;
/* Tangent in xyz, the bitangent's sign in w. */
layout(location = 3) in vec4 tangent_in;

layout(location = 0) out vec4 out_color;

/* Must match max_directional_lights, max_point_lights and max_spot_lights in scene.h. */
#define MAX_DIRECTIONAL_LIGHTS 4
#define MAX_POINT_LIGHTS 16
#define MAX_SPOT_LIGHTS 16
/* Must match sun_shadow_cascade_count in scene.h. */
#define SUN_SHADOW_CASCADE_COUNT 4
/* Must match material_debug in settings.h. */
#define MATERIAL_DEBUG_OFF 0
#define MATERIAL_DEBUG_BASE_COLOR 1
#define MATERIAL_DEBUG_METALLIC 2
#define MATERIAL_DEBUG_ROUGHNESS 3
#define MATERIAL_DEBUG_NORMAL 4

struct directional_light
{
	/* Towards the light. */
	vec4 direction;
	vec4 radiance;
};

struct point_light
{
	/* Position in xyz, range in w. */
	vec4 position_range;
	vec4 radiance;
};

struct spot_light
{
	/* Position in xyz, range in w. */
	vec4 position_range;
	/* The direction the cone points in in xyz, cone scale in w. */
	vec4 direction_cone_scale;
	/* Radiance in xyz, cone offset in w. */
	vec4 radiance_cone_offset;
};

layout(std140, set = 0, binding = 0) uniform uniforms_block
{
	mat4 view;
	mat4 projection;
	mat4 sun_shadow_view_projections[SUN_SHADOW_CASCADE_COUNT];
	vec4 camera_position;
	vec4 ambient;
	/* Distance along the camera's view direction where each cascade ends. */
	vec4 sun_shadow_cascade_splits;
	vec4 sun_shadow_normal_offsets;
	/* Width of the band before the end of each cascade where it is blended with the next. */
	vec4 sun_shadow_cascade_blend_widths;
	uint directional_light_count;
	uint point_light_count;
	uint spot_light_count;
	uint sun_shadow_pcf_radius;
	uint sun_shadow_enabled;
	uint sun_shadow_cascade_debug;
	uint normal_mapping;
	uint material_debug;
	directional_light directional_lights[MAX_DIRECTIONAL_LIGHTS];
	point_light point_lights[MAX_POINT_LIGHTS];
	spot_light spot_lights[MAX_SPOT_LIGHTS];
} scene_uniforms;
layout(set = 0, binding = 1) uniform sampler2D diffuse;
/* For directional_lights[0], a layer per cascade. A comparison sampler, so sampling compares depths instead of
 * returning them. */
layout(set = 0, binding = 2) uniform sampler2DArrayShadow sun_shadow_map;
layout(set = 0, binding = 3) uniform sampler2D normal_map;
/* Roughness in green and metallic in blue. */
layout(set = 0, binding = 4) uniform sampler2D metallic_roughness_map;

layout(push_constant) uniform push_constants_block
{
	mat4 model;
	vec4 base_color_factor;
	float alpha_cutoff;
	float metallic_factor;
	float roughness_factor;
} mesh_uniforms;

/* Placeholders until materials provide these, e.g. from glTF's metallic-roughness textures. */
#define SPECULAR_STRENGTH 0.2
#define SHININESS 32.0

struct lighting_terms
{
	vec3 diffuse;
	vec3 specular;
};

/* Blinn-Phong for one light, with light_direction pointing towards the light. */
void add_light(inout lighting_terms lighting, vec3 normal, vec3 view_direction, vec3 light_direction, vec3 radiance)
{
	const float n_dot_l = max(dot(normal, light_direction), 0.0);
	const vec3 half_vector = normalize(light_direction + view_direction);
	lighting.diffuse += radiance * n_dot_l;
	/* Scaling by n_dot_l fades the highlight out as the surface turns away from the light, instead of cutting it off. */
	lighting.specular += radiance * pow(max(dot(normal, half_vector), 0.0), SHININESS) * n_dot_l;
}

vec3 srgb_to_linear(vec3 color)
{
	return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)), greaterThan(color, vec3(0.04045)));
}

/* Inverse square falloff, windowed to reach zero at the range, as in KHR_lights_punctual. */
float distance_attenuation(float distance, float range)
{
	const float window = clamp(1.0 - pow(distance / range, 4.0), 0.0, 1.0);
	return window * window / (distance * distance);
}

/* The cascade this point falls in, by its distance along the camera's view direction, or SUN_SHADOW_CASCADE_COUNT
 * beyond the last one. Near the end of a cascade, blend is how far across the band before the next one the point
 * is, from 0 to 1, so the two can be blended instead of switching abruptly. After the last cascade comes no shadow,
 * so shadows fade out towards the shadow distance. */
uint sun_shadow_cascade(out float blend)
{
	const float depth = -(scene_uniforms.view * vec4(position, 1.0)).z;
	uint cascade = 0;
	while (cascade < SUN_SHADOW_CASCADE_COUNT && depth > scene_uniforms.sun_shadow_cascade_splits[cascade])
	{
		++cascade;
	}
	blend = 0.0;
	if (cascade < SUN_SHADOW_CASCADE_COUNT)
	{
		const float width = scene_uniforms.sun_shadow_cascade_blend_widths[cascade];
		const float band_start = scene_uniforms.sun_shadow_cascade_splits[cascade] - width;
		blend = width > 0.0 ? clamp((depth - band_start) / width, 0.0, 1.0) : 0.0;
	}
	return cascade;
}

/* How much of the sun reaches this point in one cascade, from 0 in shadow to 1 lit. */
float sun_shadow_cascade_lit(uint cascade, vec3 normal)
{
	/* Looking up a point slightly off the surface keeps the surface from shadowing itself, where its own depths in
	 * nearby texels are nearer to the sun than the point. */
	const vec3 offset_position = position + normal * scene_uniforms.sun_shadow_normal_offsets[cascade];
	/* The projection is orthographic, so w is 1 and clip space is already normalized device coordinates. */
	const vec3 light_ndc = (scene_uniforms.sun_shadow_view_projections[cascade] * vec4(offset_position, 1.0)).xyz;
	/* The shadow pass's viewport is flipped like the scene's, so y = 1 is the top row, v = 0. */
	const vec2 uv = vec2(light_ndc.x * 0.5 + 0.5, 0.5 - light_ndc.y * 0.5);
	/* Each tap compares this point's depth from the sun against what the sun saw nearest around uv: lit where it is
	 * less or equal. The four nearest texels are compared separately, then the results are filtered. Averaging a grid
	 * of taps, one texel apart, widens the soft edge to a few texels. */
	const vec2 texel = 1.0 / vec2(textureSize(sun_shadow_map, 0).xy);
	const int radius = int(scene_uniforms.sun_shadow_pcf_radius);
	float lit = 0.0;
	for (int y = -radius; y <= radius; ++y)
	{
		for (int x = -radius; x <= radius; ++x)
		{
			lit += texture(sun_shadow_map, vec4(uv + vec2(x, y) * texel, float(cascade), light_ndc.z));
		}
	}
	const int width = 2 * radius + 1;
	return lit / float(width * width);
}

/* How much of the sun reaches this point, from 0 in shadow to 1 lit. Beyond the shadow distance, everything is lit. */
float sun_shadow(vec3 normal)
{
	float blend;
	const uint cascade = sun_shadow_cascade(blend);
	if (cascade == SUN_SHADOW_CASCADE_COUNT)
	{
		return 1.0;
	}
	const float lit = sun_shadow_cascade_lit(cascade, normal);
	if (blend == 0.0)
	{
		return lit;
	}
	const float next_lit = cascade + 1 < SUN_SHADOW_CASCADE_COUNT ? sun_shadow_cascade_lit(cascade + 1, normal) : 1.0;
	return mix(lit, next_lit, blend);
}

/* Lights with the normal from the normal map. Shadows are looked up off the actual surface, along its geometric
 * normal: the shadow map holds the triangles, not the bumps. */
lighting_terms compute_lighting(vec3 normal, vec3 geometric_normal)
{
	const vec3 view_direction = normalize(scene_uniforms.camera_position.xyz - position);
	lighting_terms lighting = lighting_terms(scene_uniforms.ambient.rgb, vec3(0.0));
	for (uint i = 0; i < scene_uniforms.directional_light_count; ++i)
	{
		const directional_light light = scene_uniforms.directional_lights[i];
		const float shadow =
		    i == 0 && scene_uniforms.sun_shadow_enabled != 0 ? sun_shadow(geometric_normal) : 1.0;
		add_light(lighting, normal, view_direction, light.direction.xyz, light.radiance.rgb * shadow);
	}
	for (uint i = 0; i < scene_uniforms.point_light_count; ++i)
	{
		const point_light light = scene_uniforms.point_lights[i];
		const vec3 to_light = light.position_range.xyz - position;
		const float distance = max(length(to_light), 0.0001);
		const float attenuation = distance_attenuation(distance, light.position_range.w);
		add_light(lighting, normal, view_direction, to_light / distance, light.radiance.rgb * attenuation);
	}
	for (uint i = 0; i < scene_uniforms.spot_light_count; ++i)
	{
		const spot_light light = scene_uniforms.spot_lights[i];
		const vec3 to_light = light.position_range.xyz - position;
		const float distance = max(length(to_light), 0.0001);
		const vec3 light_direction = to_light / distance;
		/* The cosine of the angle between the cone's axis and the direction from the light to this point. */
		const float cos_angle = dot(light.direction_cone_scale.xyz, -light_direction);
		float cone = clamp(cos_angle * light.direction_cone_scale.w + light.radiance_cone_offset.w, 0.0, 1.0);
		cone *= cone;
		const float attenuation = distance_attenuation(distance, light.position_range.w) * cone;
		add_light(lighting, normal, view_direction, light_direction, light.radiance_cone_offset.rgb * attenuation);
	}
	return lighting;
}

void main()
{
	vec4 base_color = texture(diffuse, uv) * mesh_uniforms.base_color_factor;
#if defined(ALPHA_MASK) && !defined(ALPHA_TO_COVERAGE)
	if (base_color.a < mesh_uniforms.alpha_cutoff)
	{
		discard;
	}
#endif

	/* The tangent frame: tangent along u, bitangent along v, normal out of the surface. Interpolation across the
	 * triangle shortens these and bends them apart, so they're normalized and the tangent is made perpendicular to the
	 * normal again. The bitangent follows from the other two, with the tangent's sign saying which way v runs. */
	vec3 geometric_normal = normalize(normal_in);
	vec3 tangent = normalize(tangent_in.xyz - geometric_normal * dot(geometric_normal, tangent_in.xyz));
	vec3 bitangent = cross(geometric_normal, tangent) * tangent_in.w;
	/* Double sided materials are lit on their back faces too, from the other side. Seen from behind, the surface is
	 * mirrored, so the whole frame turns around with it. */
	if (!gl_FrontFacing)
	{
		geometric_normal = -geometric_normal;
		tangent = -tangent;
		bitangent = -bitangent;
	}
	/* The normal map holds directions in that frame, with each component mapped from -1..1 to 0..1. */
	vec3 normal = geometric_normal;
	if (scene_uniforms.normal_mapping != 0)
	{
		const vec3 tangent_space_normal = texture(normal_map, uv).xyz * 2.0 - 1.0;
		normal = normalize(mat3(tangent, bitangent, geometric_normal) * tangent_space_normal);
	}
	const vec2 metallic_roughness = texture(metallic_roughness_map, uv).bg *
	                                vec2(mesh_uniforms.metallic_factor, mesh_uniforms.roughness_factor);
	const float metallic = metallic_roughness.x;
	const float roughness = metallic_roughness.y;

	vec3 color;
	if (scene_uniforms.material_debug != MATERIAL_DEBUG_OFF)
	{
		/* Tone mapping is skipped for these, but the output is still encoded to sRGB for display. Data views undo that
		 * encoding, so the screen shows the stored values. */
		switch (scene_uniforms.material_debug)
		{
		case MATERIAL_DEBUG_METALLIC:
			color = srgb_to_linear(vec3(metallic));
			break;
		case MATERIAL_DEBUG_ROUGHNESS:
			color = srgb_to_linear(vec3(roughness));
			break;
		case MATERIAL_DEBUG_NORMAL:
			color = srgb_to_linear(normal * 0.5 + 0.5);
			break;
		default:
			color = base_color.rgb;
			break;
		}
	}
	else
	{
		/* Specular is reflected off the surface rather than scattered inside it, so it is not tinted by the base
		 * color. */
		const lighting_terms lighting = compute_lighting(normal, geometric_normal);
		color = base_color.rgb * lighting.diffuse + SPECULAR_STRENGTH * lighting.specular;
	}
	if (scene_uniforms.material_debug == MATERIAL_DEBUG_OFF && scene_uniforms.sun_shadow_enabled != 0 &&
	    scene_uniforms.sun_shadow_cascade_debug != 0)
	{
		const vec3 tints[SUN_SHADOW_CASCADE_COUNT] =
		    vec3[](vec3(1.0, 0.3, 0.3), vec3(0.3, 1.0, 0.3), vec3(0.3, 0.3, 1.0), vec3(1.0, 1.0, 0.3));
		float blend;
		const uint cascade = sun_shadow_cascade(blend);
		const vec3 tint = cascade < SUN_SHADOW_CASCADE_COUNT ? tints[cascade] : vec3(1.0);
		const vec3 next_tint = cascade + 1 < SUN_SHADOW_CASCADE_COUNT ? tints[cascade + 1] : vec3(1.0);
		color *= mix(tint, next_tint, blend);
	}

#if defined(ALPHA_TO_COVERAGE)
	/* Sharpen alpha into a ramp about one pixel wide around the cutoff, which the hardware turns into sample coverage. */
	float alpha = (base_color.a - mesh_uniforms.alpha_cutoff) / max(fwidth(base_color.a), 0.0001) + 0.5;
	out_color = vec4(color, clamp(alpha, 0.0, 1.0));
#else
	out_color = vec4(color, 1.0);
#endif
}
