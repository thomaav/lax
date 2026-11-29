#include <string_view>
#include <unordered_map>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <assimp/GltfMaterial.h>
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <glm/gtc/type_ptr.hpp>
#pragma clang diagnostic pop

#include <utils/log.h>
#include <utils/type.h>
#include <utils/util.h>

#include "model.h"

namespace assets
{

void model::load(const char *path)
{
	Assimp::Importer importer = {};
	/* Assimp's glTF importer flips v, and aiProcess_FlipUVs flips it back to glTF's, with v = 0 at the top of the
	 * image. Tangents come from the file where it has them, and are generated from the UVs where it doesn't. */
	const aiScene *scene = importer.ReadFile(path, aiProcess_FlipUVs | aiProcess_CalcTangentSpace);
	assert_if(nullptr == scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || nullptr == scene->mRootNode,
	          "Assimp could not load %s", path);

	load_materials(scene, path);
	load_node(scene, scene->mRootNode, glm::mat4(1.0f));

	logger::info("Loaded %s: %zu meshes, %zu materials, %zu images", path, m_meshes.size(), m_materials.size(),
	             m_images.size());
}

void model::load_materials(const aiScene *scene, const char *path)
{
	/* Several materials may use the same embedded texture, which should only be decoded once. A missing texture is
	 * replaced by a single texel of a fallback color, stored under the nullptr key, one per fallback. */
	std::unordered_map<const aiTexture *, u32> image_indices = {};
	std::unordered_map<u32, u32> fallback_image_indices = {};
	auto get_image = [&](const aiMaterial *assimp_material, aiTextureType type, bool srgb, u32 fallback_rgba) -> u32
	{
		aiString texture_path = {};
		if (AI_SUCCESS != assimp_material->GetTexture(type, 0, &texture_path))
		{
			auto [it, inserted] = fallback_image_indices.try_emplace(fallback_rgba, (u32)m_images.size());
			if (inserted)
			{
				image &image = m_images.emplace_back();
				image.m_data = { (u8)(fallback_rgba >> 24), (u8)(fallback_rgba >> 16), (u8)(fallback_rgba >> 8),
					             (u8)fallback_rgba };
				image.m_width = 1;
				image.m_height = 1;
				image.m_srgb = srgb;
			}
			return it->second;
		}

		const aiTexture *texture = scene->GetEmbeddedTexture(texture_path.C_Str());
		assert_if(nullptr == texture, "Texture %s of %s is not embedded", texture_path.C_Str(), path);
		assert_if(texture->mHeight != 0, "Found raw texture data with Assimp, handling not implemented");
		auto [it, inserted] = image_indices.try_emplace(texture, (u32)m_images.size());
		if (inserted)
		{
			image &image = m_images.emplace_back();
			/* For compressed textures, mWidth is the size in bytes. */
			image.load_from_memory(texture->pcData, texture->mWidth);
			image.m_srgb = srgb;
		}
		assert_if(m_images[it->second].m_srgb != srgb, "Texture %s of %s is used both as color and as data",
		          texture_path.C_Str(), path);
		return it->second;
	};

	m_materials.reserve(scene->mNumMaterials);
	for (u32 material_idx = 0; material_idx < scene->mNumMaterials; ++material_idx)
	{
		const aiMaterial *assimp_material = scene->mMaterials[material_idx];
		material &material = m_materials.emplace_back();

		aiColor4D base_color_factor = {};
		if (AI_SUCCESS == assimp_material->Get(AI_MATKEY_BASE_COLOR, base_color_factor))
		{
			material.m_base_color_factor = { base_color_factor.r, base_color_factor.g, base_color_factor.b,
				                             base_color_factor.a };
		}

		assimp_material->Get(AI_MATKEY_METALLIC_FACTOR, material.m_metallic_factor);
		assimp_material->Get(AI_MATKEY_ROUGHNESS_FACTOR, material.m_roughness_factor);

		aiString assimp_alpha_mode = {};
		if (AI_SUCCESS == assimp_material->Get(AI_MATKEY_GLTF_ALPHAMODE, assimp_alpha_mode))
		{
			const std::string_view mode = assimp_alpha_mode.C_Str();
			if (mode == "MASK")
			{
				material.m_alpha_mode = alpha_mode::mask;
			}
			else if (mode == "BLEND")
			{
				material.m_alpha_mode = alpha_mode::blend;
			}
		}
		float alpha_cutoff = 0.0f;
		if (AI_SUCCESS == assimp_material->Get(AI_MATKEY_GLTF_ALPHACUTOFF, alpha_cutoff))
		{
			material.m_alpha_cutoff = alpha_cutoff;
		}
		int double_sided = 0;
		if (AI_SUCCESS == assimp_material->Get(AI_MATKEY_TWOSIDED, double_sided))
		{
			material.m_double_sided = double_sided != 0;
		}

		/* glTF treats a missing base color or metallic-roughness texture as white, leaving only the factors. A missing
		 * normal map points straight out of the surface, (0, 0, 1) encoded as (0.5, 0.5, 1). */
		material.m_base_color_image = get_image(assimp_material, aiTextureType_DIFFUSE, true, 0xffffffff);
		material.m_normal_image = get_image(assimp_material, aiTextureType_NORMALS, false, 0x8080ffff);
		/* Assimp's glTF importer stores the metallic-roughness texture as aiTextureType_UNKNOWN, see
		 * AI_MATKEY_GLTF_PBRMETALLICROUGHNESS_METALLICROUGHNESS_TEXTURE. */
		material.m_metallic_roughness_image = get_image(assimp_material, aiTextureType_UNKNOWN, false, 0xffffffff);
	}
}

void model::load_node(const aiScene *scene, const aiNode *node, const glm::mat4 &parent_transform)
{
	/* Assimp matrices are row-major. */
	const glm::mat4 transform = parent_transform * glm::transpose(glm::make_mat4(&node->mTransformation.a1));

	for (u32 i = 0; i < node->mNumMeshes; ++i)
	{
		load_mesh(scene->mMeshes[node->mMeshes[i]], transform);
	}
	for (u32 i = 0; i < node->mNumChildren; ++i)
	{
		load_node(scene, node->mChildren[i], transform);
	}
}

void model::load_mesh(const aiMesh *assimp_mesh, const glm::mat4 &transform)
{
	mesh &mesh = m_meshes.emplace_back();
	mesh.m_material = assimp_mesh->mMaterialIndex;
	mesh.m_transform = transform;

	/* Add vertices. */
	mesh.m_vertices.reserve(assimp_mesh->mNumVertices);
	for (u32 v_idx = 0; v_idx < assimp_mesh->mNumVertices; ++v_idx)
	{
		vertex vertex = {};

		/* Get position. */
		const aiVector3D &pos = assimp_mesh->mVertices[v_idx];
		vertex.position = { pos.x, pos.y, pos.z };

		/* Get normal. */
		if (assimp_mesh->HasNormals())
		{
			const aiVector3D &normal = assimp_mesh->mNormals[v_idx];
			vertex.normal = { normal.x, normal.y, normal.z };
		}

		/* Get UV. */
		if (assimp_mesh->HasTextureCoords(0))
		{
			const aiVector3D &uv = assimp_mesh->mTextureCoords[0][v_idx];
			vertex.uv = { uv.x, uv.y };
		}

		/* Get tangent. Assimp gives the bitangent rather than glTF's sign, computing it from the sign for tangents
		 * from the file, so the sign is recovered from which way the bitangent points. */
		if (assimp_mesh->HasTangentsAndBitangents())
		{
			const aiVector3D &tangent = assimp_mesh->mTangents[v_idx];
			const aiVector3D &bitangent = assimp_mesh->mBitangents[v_idx];
			const glm::vec3 t = { tangent.x, tangent.y, tangent.z };
			const glm::vec3 b = { bitangent.x, bitangent.y, bitangent.z };
			const float sign = glm::dot(glm::cross(vertex.normal, t), b) < 0.0f ? -1.0f : 1.0f;
			vertex.tangent = glm::vec4(t, sign);
		}

		mesh.m_vertices.push_back(vertex);
	}

	/* Add indices. */
	for (u32 f_idx = 0; f_idx < assimp_mesh->mNumFaces; ++f_idx)
	{
		const aiFace &face = assimp_mesh->mFaces[f_idx];
		for (u32 i_idx = 0; i_idx < face.mNumIndices; ++i_idx)
		{
			mesh.m_indices.push_back(face.mIndices[i_idx]);
		}
	}
}

} /* namespace assets */
