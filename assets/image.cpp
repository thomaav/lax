#include <third_party/stb/stb_image.h>

#include <utils/util.h>

#include "image.h"

namespace assets
{

void image::load(const char *path)
{
	int channels;
	unsigned char *data = stbi_load(path, &m_width, &m_height, &channels, STBI_rgb_alpha);
	assert_if(nullptr == data, "Could not stbi_load image %s\n", path);
	m_data.assign(data, data + m_width * m_height * 4);
	stbi_image_free(data);
}

void image::load_from_memory(const void *data, size_t size)
{
	int channels;
	unsigned char *pixels =
	    stbi_load_from_memory((const stbi_uc *)data, (int)size, &m_width, &m_height, &channels, STBI_rgb_alpha);
	assert_if(nullptr == pixels, "Could not stbi_load_from_memory image\n");
	m_data.assign(pixels, pixels + m_width * m_height * 4);
	stbi_image_free(pixels);
}

} /* namespace assets */
