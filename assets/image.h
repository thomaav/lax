#pragma once

#include <cstddef>
#include <vector>

#include <utils/type.h>

namespace assets
{

class image
{
public:
	image() = default;
	~image() = default;

	image(const image &) = delete;
	image operator=(const image &) = delete;

	image(image &&) = default;
	image &operator=(image &&) = default;

	void load(const char *path);
	void load_from_memory(const void *data, size_t size);

	std::vector<u8> m_data = {};
	int m_width = -1;
	int m_height = -1;
	/* Colors are stored sRGB encoded, and decoded to linear when sampled. Data, such as normals, is stored as is. */
	bool m_srgb = true;

private:
};

} /* namespace assets */
