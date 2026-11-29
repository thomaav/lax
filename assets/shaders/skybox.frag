#version 460

layout(location = 0) in vec3 direction;

layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 1) uniform samplerCube skybox;

/* Must match encode_for_resolve() in basic.frag, see decode_after_resolve() in tonemap.frag. */
vec3 encode_for_resolve(vec3 color)
{
	return color / (1.0 + max(color.r, max(color.g, color.b)));
}

void main()
{
	out_color = vec4(encode_for_resolve(texture(skybox, direction).rgb), 1.0);
}
