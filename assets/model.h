#pragma once

#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <utils/type.h>

#include "image.h"

struct aiNode;
struct aiMesh;
struct aiScene;

struct vertex
{
	glm::vec3 position = {};
	glm::vec3 normal = {};
	glm::vec2 uv = {};
	/* Points along increasing u, as in glTF. w is 1 or -1: the bitangent, along v, is cross(normal, tangent) * w,
	 * which flips where the texture is mirrored. */
	glm::vec4 tangent = {};
};
static_assert(sizeof(vertex) == 48, "Unexpected struct vertex size");

namespace assets
{

enum class alpha_mode
{
	opaque,
	mask,
	blend,
};

struct material
{
	/* Multiplies the base color image. */
	glm::vec4 m_base_color_factor = glm::vec4(1.0f);
	/* Index into model::m_images. */
	u32 m_base_color_image = 0;
	/* Index into model::m_images. Directions in tangent space, flat (0, 0, 1) without a normal map. */
	u32 m_normal_image = 0;
	/* Index into model::m_images. Roughness in green and metallic in blue, as in glTF. */
	u32 m_metallic_roughness_image = 0;
	/* Multiply the metallic-roughness image. */
	float m_metallic_factor = 1.0f;
	float m_roughness_factor = 1.0f;

	alpha_mode m_alpha_mode = alpha_mode::opaque;
	/* With alpha_mode::mask, fragments with a lower base color alpha are discarded. */
	float m_alpha_cutoff = 0.5f;
	bool m_double_sided = false;
};

class mesh
{
public:
	mesh() = default;
	~mesh() = default;

	mesh(const mesh &) = default;
	mesh operator=(const mesh &) = delete;

	std::vector<vertex> m_vertices = {};
	std::vector<u32> m_indices = {};

	/* Index into model::m_materials. */
	u32 m_material = 0;
	glm::mat4 m_transform = {};

private:
};

class model
{
public:
	model() = default;
	~model() = default;

	model(const model &) = delete;
	model operator=(const model &) = delete;

	void load(const char *path);

	std::vector<mesh> m_meshes;
	std::vector<material> m_materials;
	std::vector<image> m_images;

private:
	void load_materials(const aiScene *scene, const char *path);
	void load_node(const aiScene *scene, const aiNode *node, const glm::mat4 &parent_transform);
	void load_mesh(const aiMesh *assimp_mesh, const glm::mat4 &transform);
};

} /* namespace assets */
