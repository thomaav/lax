#include <algorithm>
#include <cmath>

#include <utils/util.h>

#include "buffer.h"
#include "command_buffer.h"
#include "context.h"
#include "image.h"
#include "util.h"

namespace vulkan
{

static VkImageAspectFlags get_aspect_from_format(VkFormat format)
{
	switch (format)
	{
	case VK_FORMAT_D16_UNORM:
	case VK_FORMAT_X8_D24_UNORM_PACK32:
	case VK_FORMAT_D32_SFLOAT:
		return VK_IMAGE_ASPECT_DEPTH_BIT;
	case VK_FORMAT_S8_UINT:
		return VK_IMAGE_ASPECT_STENCIL_BIT;
	case VK_FORMAT_D16_UNORM_S8_UINT:
	case VK_FORMAT_D24_UNORM_S8_UINT:
	case VK_FORMAT_D32_SFLOAT_S8_UINT:
		assert_if(true, "Only split depth/stencil supported");
		break;
	default:
		return VK_IMAGE_ASPECT_COLOR_BIT;
	}

	return VK_IMAGE_ASPECT_NONE;
}

image::~image()
{
	if (VK_NULL_HANDLE != m_handle && !m_external)
	{
		vmaDestroyImage(m_allocator, m_handle, m_allocation);
	}
}

void image::build(VmaAllocator allocator, const image_info &image_info)
{
	m_allocator = allocator;
	m_info = image_info;

	m_mip_levels = m_info.m_mipmapped ? (u32)(std::floor(std::log2(std::max(m_info.m_width, m_info.m_height)))) + 1 : 1;
	m_initialized = false;

	const VkImageCreateInfo create_info = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,                                         //
		.pNext = nullptr,                                                                     //
		.flags = m_info.m_cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : (VkImageCreateFlags)0, //
		.imageType = VK_IMAGE_TYPE_2D,                                                        //
		.format = m_info.m_format,                                                            //
		.extent = { m_info.m_width, m_info.m_height, 1 },                                     //
		.mipLevels = m_mip_levels,                                                            //
		.arrayLayers = m_info.m_layers,                                                       //
		.samples = m_info.m_sample_count,                                                     //
		.tiling = VK_IMAGE_TILING_OPTIMAL,                                                    //
		.usage = m_info.m_usage,                                                              //
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,                                             //
		.queueFamilyIndexCount = 0,                                                           //
		.pQueueFamilyIndices = nullptr,                                                       //
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,                                           //
	};

	VmaAllocationCreateInfo alloc_info = {};
	alloc_info.usage = VMA_MEMORY_USAGE_AUTO;

	VULKAN_ASSERT_SUCCESS(vmaCreateImage(allocator, &create_info, &alloc_info, &m_handle, &m_allocation, nullptr));
}

void image::build_external(VkImage handle, VkFormat format, u32 width, u32 height)
{
	m_external = true;
	m_handle = handle;
	m_info.m_format = format;
	m_info.m_width = width;
	m_info.m_height = height;
	m_info.m_layers = 1;
	m_mip_levels = 1;
	m_initialized = false;
}

VkImageSubresourceRange image::get_subresource_range() const
{
	return {
		.aspectMask = get_aspect_from_format(m_info.m_format),
		.baseMipLevel = 0,
		.levelCount = m_mip_levels,
		.baseArrayLayer = 0,
		.layerCount = m_info.m_layers,
	};
}

/* (TODO, thoave01): There are multiple submissions in here. Could use VK_EXT_host_image_copy? */
void image::fill(context &context, const void *data, size_t size)
{
	fill_layer(context, data, size, 0);
}

void image::fill_layer(context &context, const void *data, size_t size, u32 layer)
{
	buffer staging_buffer =
	    context.m_resource_allocator.allocate_buffer(VK_BUFFER_USAGE_TRANSFER_SRC_BIT, size, buffer_memory::cpu_to_gpu);
	staging_buffer.fill(data, size);

	command_buffer command_buffer = {};
	command_buffer.build(context.m_device, context.m_immediate_command_pool);
	command_buffer.begin();
	if (!m_initialized)
	{
		command_buffer.initialize_image(*this, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	}

	VkBufferImageCopy region = {};
	region.bufferOffset = 0;
	region.bufferRowLength = 0;
	region.bufferImageHeight = 0;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = 0;
	region.imageSubresource.baseArrayLayer = layer;
	region.imageSubresource.layerCount = 1;
	region.imageOffset = { 0, 0, 0 };
	region.imageExtent = { m_info.m_width, m_info.m_height, 1 };
	vkCmdCopyBufferToImage(command_buffer.m_handle, staging_buffer.m_handle, m_handle, VK_IMAGE_LAYOUT_GENERAL, 1,
	                       &region);

	command_buffer.memory_barrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
	                              VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
	command_buffer.end();
	context.m_queue.submit_and_wait(command_buffer);
}

void image::generate_mipmaps(context &context)
{
	if (!m_info.m_mipmapped)
	{
		return;
	}
	assert_if(m_info.m_layers != 1, "No mipmap generation supported for layered images");
	assert_if(!m_initialized, "Image must be filled before generating mipmaps");

	int width = m_info.m_width;
	int height = m_info.m_height;
	command_buffer command_buffer = {};
	command_buffer.build(context.m_device, context.m_immediate_command_pool);
	command_buffer.begin();
	for (u32 i = 1; i < m_mip_levels; ++i)
	{
		command_buffer.memory_barrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		                              VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);

		VkImageBlit blit = {};
		blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blit.srcSubresource.mipLevel = i - 1;
		blit.srcSubresource.baseArrayLayer = 0;
		blit.srcSubresource.layerCount = 1;
		blit.srcOffsets[0] = { 0, 0, 0 };
		blit.srcOffsets[1] = { width, height, 1 };
		blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blit.dstSubresource.mipLevel = i;
		blit.dstSubresource.baseArrayLayer = 0;
		blit.dstSubresource.layerCount = 1;
		blit.dstOffsets[0] = { 0, 0, 0 };
		blit.dstOffsets[1] = { std::max(width / 2, 1), std::max(height / 2, 1), 1 };
		vkCmdBlitImage(command_buffer.m_handle, m_handle, VK_IMAGE_LAYOUT_GENERAL, m_handle, VK_IMAGE_LAYOUT_GENERAL, 1,
		               &blit, VK_FILTER_LINEAR);

		width = std::max(width / 2, 1);
		height = std::max(height / 2, 1);
	}
	command_buffer.memory_barrier(VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
	                              VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
	command_buffer.end();
	context.m_queue.submit_and_wait(command_buffer);
}

image_view::~image_view()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vkDestroyImageView(m_device_handle, m_handle, nullptr);
	}
}

void image_view::build(device &device, const image &image)
{
	const VkImageViewType type = image.m_info.m_cube       ? VK_IMAGE_VIEW_TYPE_CUBE :
	                             image.m_info.m_layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY :
	                                                         VK_IMAGE_VIEW_TYPE_2D;
	build(device, image, type, 0, image.m_info.m_layers);
}

void image_view::build_layer(device &device, const image &image, u32 layer)
{
	build(device, image, VK_IMAGE_VIEW_TYPE_2D, layer, 1);
}

void image_view::build(device &device, const image &image, VkImageViewType type, u32 base_layer, u32 layer_count)
{
	m_image = &image;

	VkImageViewCreateInfo create_info = {};
	create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	create_info.image = m_image->m_handle;

	create_info.viewType = type;
	create_info.format = m_image->m_info.m_format;

	create_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
	create_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
	create_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
	create_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;

	create_info.subresourceRange.aspectMask = get_aspect_from_format(m_image->m_info.m_format);
	create_info.subresourceRange.baseMipLevel = 0;
	create_info.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
	create_info.subresourceRange.baseArrayLayer = base_layer;
	create_info.subresourceRange.layerCount = layer_count;

	VULKAN_ASSERT_SUCCESS(vkCreateImageView(device.m_logical.m_handle, &create_info, nullptr, &m_handle));

	m_device_handle = device.m_logical.m_handle;
}

void texture::build(context &context, const image_info &image_info)
{
	m_image.build(context.m_resource_allocator.m_allocator, image_info);
	m_image_view.build(context.m_device, m_image);
	if (image_info.m_layers > 1)
	{
		for (u32 layer = 0; layer < image_info.m_layers; ++layer)
		{
			m_layer_views.push_back(make_uref<image_view>());
			m_layer_views.back()->build_layer(context.m_device, m_image, layer);
		}
	}
}

sampler::~sampler()
{
	if (VK_NULL_HANDLE != m_handle)
	{
		vkDestroySampler(m_device_handle, m_handle, nullptr);
	}
}

void sampler::build(device &device, const sampler_info &info)
{
	m_device_handle = device.m_logical.m_handle;

	const float max_anisotropy =
	    std::min(info.m_max_anisotropy, device.m_physical.m_properties.limits.maxSamplerAnisotropy);
	const bool anisotropy = device.m_sampler_anisotropy && max_anisotropy > 1.0f;
	/* A border of depth 1, the farthest, which every reference depth is less than or equal to. */
	const VkSamplerAddressMode address_mode = info.m_depth_compare ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER :
	                                          info.m_clamp_to_edge ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE :
	                                                                 VK_SAMPLER_ADDRESS_MODE_REPEAT;
	const VkSamplerCreateInfo create_info = {
		.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,                                                              //
		.pNext = nullptr,                                                                                            //
		.flags = 0,                                                                                                  //
		.magFilter = VK_FILTER_LINEAR,                                                                               //
		.minFilter = VK_FILTER_LINEAR,                                                                               //
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,                                                                 //
		.addressModeU = address_mode,                                                                                //
		.addressModeV = address_mode,                                                                                //
		.addressModeW = address_mode,                                                                                //
		.mipLodBias = 0.0f,                                                                                          //
		.anisotropyEnable = anisotropy,                                                                              //
		.maxAnisotropy = anisotropy ? max_anisotropy : 1.0f,                                                         //
		.compareEnable = info.m_depth_compare,                                                                       //
		.compareOp = info.m_depth_compare ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_ALWAYS,                      //
		.minLod = 0.0f,                                                                                              //
		.maxLod = info.m_mipmapping ? VK_LOD_CLAMP_NONE : 0.0f,                                                      //
		.borderColor = info.m_depth_compare ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_INT_OPAQUE_BLACK, //
		.unnormalizedCoordinates = VK_FALSE,                                                                         //
	};
	VULKAN_ASSERT_SUCCESS(vkCreateSampler(m_device_handle, &create_info, nullptr, &m_handle));
}

void sampler::update(context &context, const sampler_info &info)
{
	context.defer_destroy([device = m_device_handle, handle = m_handle]()
	                      { vkDestroySampler(device, handle, nullptr); });
	m_handle = VK_NULL_HANDLE;
	build(context.m_device, info);
}

} /* namespace vulkan */
