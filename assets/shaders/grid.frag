#version 460

layout(location = 0) in vec2 grid_uv;

layout(location = 0) out vec4 out_color;

/* In grid cells. */
const vec2 line_width = vec2(0.02f);
const vec4 line_color = vec4(0.5f, 0.5f, 0.5f, 1.0f);
const vec4 background_color = vec4(0.1f, 0.1f, 0.1f, 0.8f);

/* Ben Golus' pristine grid: lines never get thinner than a pixel but fade by how much of it they cover, and fade to
 * the grid's average coverage once a cell is smaller than a pixel, which avoids moire in the distance. */
float pristine_grid(vec2 uv)
{
	vec4 uv_ddxy = vec4(dFdx(uv), dFdy(uv));
	vec2 uv_deriv = vec2(length(uv_ddxy.xz), length(uv_ddxy.yw));
	/* Not clamp(), which is undefined once uv_deriv exceeds the 0.5 upper bound. */
	vec2 draw_width = min(max(line_width, uv_deriv), vec2(0.5f));
	vec2 line_aa = max(uv_deriv, vec2(0.000001f)) * 1.5f;
	vec2 line_distance = 1.0f - abs(fract(uv) * 2.0f - 1.0f);

	vec2 grid = smoothstep(draw_width + line_aa, draw_width - line_aa, line_distance);
	grid *= clamp(line_width / draw_width, 0.0f, 1.0f);
	grid = mix(grid, line_width, clamp(uv_deriv * 2.0f - 1.0f, 0.0f, 1.0f));
	return mix(grid.x, 1.0f, grid.y);
}

/* Must match encode_for_resolve() in basic.frag, see decode_after_resolve() in tonemap.frag. Blending then happens
 * between encoded colors, which is close enough for the grid's dim colors. */
vec3 encode_for_resolve(vec3 color)
{
	return color / (1.0 + max(color.r, max(color.g, color.b)));
}

void main()
{
	const vec4 color = mix(background_color, line_color, pristine_grid(grid_uv));
	out_color = vec4(encode_for_resolve(color.rgb), color.a);
}
