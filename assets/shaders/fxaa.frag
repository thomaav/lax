#version 460

/* FXAA: anti-aliasing on the final image, with nothing but its pixels. Finds edges by their contrast in luma, works out
 * which way each runs and how long the stair step it belongs to is, then blends each pixel with its neighbor across
 * the edge by how far along the step it is, which turns stairs into slopes. Follows the quality version of Timothy
 * Lottes' FXAA 3.11 with its default preset 12, the default for PC. */

layout(location = 0) out vec4 out_color;

/* The tone mapped image, with luma in alpha, see tonemap.frag. A bilinear sampler: sampling between two texels
 * averages them. */
layout(set = 0, binding = 0) uniform sampler2D ldr_color;

/* Skip pixels whose local contrast is below this fraction of their brightest neighbor... */
#define EDGE_THRESHOLD 0.166
/* ...or below this absolute contrast, which leaves dark areas alone. */
#define EDGE_THRESHOLD_MIN 0.0833
/* How much to soften single pixel details, from 0 to 1. */
#define SUBPIXEL_QUALITY 0.75
/* How far each step of the search along an edge goes, in pixels. The last step is a guess past the end. */
#define SEARCH_STEP_COUNT 5
const float search_steps[SEARCH_STEP_COUNT] = float[](1.0, 1.5, 2.0, 4.0, 12.0);

float luma_at(vec2 uv)
{
	return textureLod(ldr_color, uv, 0.0).a;
}

/* A macro, since texel offsets must be compile time constants. */
#define LUMA_OFFSET(x, y) textureLodOffset(ldr_color, uv, 0.0, ivec2(x, y)).a

void main()
{
	const vec2 texel = 1.0 / vec2(textureSize(ldr_color, 0));
	vec2 uv = gl_FragCoord.xy * texel;
	const vec4 center = textureLod(ldr_color, uv, 0.0);

	/* 1. Is there an edge? The contrast between this pixel and its four direct neighbors. */
	const float luma_m = center.a;
	float luma_n = LUMA_OFFSET(0, -1);
	float luma_s = LUMA_OFFSET(0, 1);
	const float luma_w = LUMA_OFFSET(-1, 0);
	const float luma_e = LUMA_OFFSET(1, 0);
	const float luma_max = max(max(max(luma_n, luma_s), max(luma_w, luma_e)), luma_m);
	const float luma_min = min(min(min(luma_n, luma_s), min(luma_w, luma_e)), luma_m);
	const float range = luma_max - luma_min;
	if (range < max(EDGE_THRESHOLD_MIN, luma_max * EDGE_THRESHOLD))
	{
		out_color = vec4(center.rgb, 1.0);
		return;
	}

	/* 2. Which way does it run? Second differences across the 3x3 neighborhood: a horizontal edge changes a lot from
	 * row to row, a vertical one from column to column. The center row and column count double. */
	const float luma_nw = LUMA_OFFSET(-1, -1);
	const float luma_ne = LUMA_OFFSET(1, -1);
	const float luma_sw = LUMA_OFFSET(-1, 1);
	const float luma_se = LUMA_OFFSET(1, 1);
	const float edge_horizontal = abs(luma_nw + luma_sw - 2.0 * luma_w) + 2.0 * abs(luma_n + luma_s - 2.0 * luma_m) +
	                              abs(luma_ne + luma_se - 2.0 * luma_e);
	const float edge_vertical = abs(luma_nw + luma_ne - 2.0 * luma_n) + 2.0 * abs(luma_w + luma_e - 2.0 * luma_m) +
	                            abs(luma_sw + luma_se - 2.0 * luma_s);
	const bool horizontal = edge_horizontal >= edge_vertical;
	/* For step 6, before the neighbors are renamed. */
	const float luma_average =
	    (2.0 * (luma_n + luma_s + luma_w + luma_e) + (luma_nw + luma_ne + luma_sw + luma_se)) / 12.0;

	/* 3. On which side of this pixel is the edge? Of the two neighbors across it, the one that differs more. From
	 * here on, "n" and "s" are those two neighbors, whichever way the edge runs. */
	if (!horizontal)
	{
		luma_n = luma_w;
		luma_s = luma_e;
	}
	const float gradient_n = luma_n - luma_m;
	const float gradient_s = luma_s - luma_m;
	const bool towards_n = abs(gradient_n) >= abs(gradient_s);
	const float gradient = max(abs(gradient_n), abs(gradient_s));
	/* One pixel across the edge, towards the side it's on. */
	const float step_across = (horizontal ? texel.y : texel.x) * (towards_n ? -1.0 : 1.0);
	/* The luma halfway across the edge, between this pixel and its neighbor on the other side. */
	const float luma_edge = 0.5 * (luma_m + (towards_n ? luma_n : luma_s));

	/* 4. How long is the stair step? Walk along the edge in both directions, sampling exactly halfway across it, where
	 * the bilinear filter averages the two sides. The step ends where that average changes by more than a quarter
	 * of the contrast across the edge. */
	const vec2 step_along = horizontal ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);
	const vec2 uv_edge = uv + (horizontal ? vec2(0.0, step_across) : vec2(step_across, 0.0)) * 0.5;
	const float gradient_scaled = gradient * 0.25;
	vec2 uv_n = uv_edge - step_along * search_steps[0];
	vec2 uv_p = uv_edge + step_along * search_steps[0];
	float luma_end_n = luma_at(uv_n) - luma_edge;
	float luma_end_p = luma_at(uv_p) - luma_edge;
	bool done_n = abs(luma_end_n) >= gradient_scaled;
	bool done_p = abs(luma_end_p) >= gradient_scaled;
	for (int i = 1; i < SEARCH_STEP_COUNT && !(done_n && done_p); ++i)
	{
		if (!done_n)
		{
			uv_n -= step_along * search_steps[i];
		}
		if (!done_p)
		{
			uv_p += step_along * search_steps[i];
		}
		if (i == SEARCH_STEP_COUNT - 1)
		{
			break;
		}
		if (!done_n)
		{
			luma_end_n = luma_at(uv_n) - luma_edge;
			done_n = abs(luma_end_n) >= gradient_scaled;
		}
		if (!done_p)
		{
			luma_end_p = luma_at(uv_p) - luma_edge;
			done_p = abs(luma_end_p) >= gradient_scaled;
		}
	}

	/* 5. Blend by position along the step. Of the two ends, the nearer one is where this pixel's stair step starts
	 * or stops. That end only counts if the edge changes there the way it would if this pixel were on the step,
	 * rather than the step ending on the other side of the edge. A pixel right at the end blends half way across, one
	 * in the middle of a long step not at all, which is what turns the stair into a slope. */
	const float distance_n = horizontal ? (uv.x - uv_n.x) : (uv.y - uv_n.y);
	const float distance_p = horizontal ? (uv_p.x - uv.x) : (uv_p.y - uv.y);
	const bool nearer_n = distance_n < distance_p;
	const float distance = min(distance_n, distance_p);
	const float step_length = distance_n + distance_p;
	const bool luma_m_below_edge = luma_m - luma_edge < 0.0;
	const bool good_end = ((nearer_n ? luma_end_n : luma_end_p) < 0.0) != luma_m_below_edge;
	const float edge_offset = good_end ? 0.5 - distance / step_length : 0.0;

	/* 6. Details smaller than a pixel, like a lone bright dot, have no step to measure. Blend those by how much the
	 * pixel differs from the average of its neighborhood, relative to the local contrast, smoothed into an S-curve. */
	const float subpixel = clamp(abs(luma_average - luma_m) / range, 0.0, 1.0);
	const float subpixel_smooth = (-2.0 * subpixel + 3.0) * subpixel * subpixel;
	const float subpixel_offset = subpixel_smooth * subpixel_smooth * SUBPIXEL_QUALITY;

	/* Move the sample towards the neighbor across the edge, and let the bilinear filter blend the two. */
	const float offset = max(edge_offset, subpixel_offset);
	uv += (horizontal ? vec2(0.0, step_across) : vec2(step_across, 0.0)) * offset;
	out_color = vec4(textureLod(ldr_color, uv, 0.0).rgb, 1.0);
}
