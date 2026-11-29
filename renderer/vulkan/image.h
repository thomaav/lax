#pragma once

// clang-format off
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <third_party/volk/volk.h>
#include <third_party/vma/include/vk_mem_alloc.h>
#pragma clang diagnostic pop
// clang-format on

#include <vector>

#include <utils/type.h>
#include <utils/util.h>

#include "device.h"

namespace vulkan
{

class context;

struct image_info
{
	VkFormat m_format;
	u32 m_width;
	u32 m_height;
	VkImageUsageFlags m_usage;

	u32 m_layers = 1;
	/* Six layers viewed as the faces of a cube, rather than as an array. */
	bool m_cube = false;
	bool m_mipmapped = false;
	VkSampleCountFlagBits m_sample_count = VK_SAMPLE_COUNT_1_BIT;
};

class image
{
public:
	image() = default;
	~image();

	image(const image &) = delete;
	image operator=(const image &) = delete;

	void build(VmaAllocator allocator, const image_info &texture_info);
	void build_external(VkImage handle, VkFormat format, u32 width, u32 height);

	void fill(context &context, const void *data, size_t size);
	void fill_layer(context &context, const void *data, size_t size, u32 layer);
	void generate_mipmaps(context &context);
	VkImageSubresourceRange get_subresource_range() const;

	VkImage m_handle = VK_NULL_HANDLE;
	image_info m_info = {};
	u32 m_mip_levels = 1;
	bool m_initialized = false;

private:
	/* External images, such as swapchain images, are owned by someone else. */
	bool m_external = false;
	VmaAllocator m_allocator = VK_NULL_HANDLE;
	VmaAllocation m_allocation = VK_NULL_HANDLE;
};

class image_view
{
public:
	image_view() = default;
	~image_view();

	image_view(const image_view &) = delete;
	image_view operator=(const image_view &) = delete;

	/* Views every layer: as a cube, an array, or a single image. */
	void build(device &device, const image &image);
	/* Views one layer as a single image, such as for rendering into it. */
	void build_layer(device &device, const image &image, u32 layer);

	VkImageView m_handle = {};
	const image *m_image = nullptr;

private:
	void build(device &device, const image &image, VkImageViewType type, u32 base_layer, u32 layer_count);

	VkDevice m_device_handle = {};
};

class texture
{
public:
	texture() = default;
	~texture() = default;

	texture(const texture &) = delete;
	texture operator=(const texture &) = delete;

	void build(context &context, const image_info &image_info);

	image m_image = {};
	image_view m_image_view = {};
	/* For layered images, a view of each layer. */
	std::vector<uref<image_view>> m_layer_views = {};
};

struct sampler_info
{
	auto operator<=>(const sampler_info &) const = default;

	/* Without mipmapping, only the base level is sampled. */
	bool m_mipmapping = true;
	/* 1 disables anisotropic filtering. Clamped to what the device supports. */
	float m_max_anisotropy = 16.0f;
	/* For shadow maps: sampling compares a reference depth against the stored depths, returning the fraction of
	 * texels that pass, filtered between the four nearest. Outside the image, every comparison passes. */
	bool m_depth_compare = false;
	/* Outside the image, the nearest edge texel instead of repeating the image. For full screen passes that read
	 * around each pixel. */
	bool m_clamp_to_edge = false;
};

class sampler
{
public:
	sampler() = default;
	~sampler();

	sampler(const sampler &) = delete;
	sampler operator=(const sampler &) = delete;

	/* Linear filtering, with repeat addressing unless sampler_info says otherwise. */
	void build(device &device, const sampler_info &info);
	/* Rebuilds in place, destroying the old sampler once the GPU is done with it. */
	void update(context &context, const sampler_info &info);

	VkSampler m_handle = VK_NULL_HANDLE;

private:
	VkDevice m_device_handle = VK_NULL_HANDLE;
};

} /* namespace vulkan */
