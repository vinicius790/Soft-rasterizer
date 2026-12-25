#pragma once

#include "raster/export.hpp"
#include "raster/scene.hpp"
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace raster {

struct GltfLoadOptions {
    size_t max_file_bytes = 256u * 1024u * 1024u;
    size_t max_buffer_bytes = 512u * 1024u * 1024u;
    size_t max_image_bytes = 64u * 1024u * 1024u;
    size_t max_nodes = 100000u;
    size_t max_primitives = 100000u;
    size_t max_textures = 4096u;
    size_t max_total_vertices = 8u * 1000u * 1000u;
    size_t max_total_indices = 48u * 1000u * 1000u;
    size_t max_total_texture_pixels = 64u * 1000u * 1000u;
    bool allow_external_resources = true;
    bool strict_optional_extensions = false;
};

struct GltfLoadReport {
    size_t nodes = 0;
    size_t meshes = 0;
    size_t primitives = 0;
    size_t materials = 0;
    size_t textures = 0;
    std::vector<std::string> warnings;
};

/**
 * Owns all resources referenced by Scene objects and their material texture pointers.
 * Keep the GltfAsset alive while rendering the contained Scene.
 */
struct RASTER_API GltfAsset {
    Scene scene;
    std::vector<std::shared_ptr<Mesh>> meshes;
    std::vector<std::shared_ptr<Texture>> textures;
    GltfLoadReport report;
};

/** Load glTF 2.0 JSON or GLB (core triangle primitives, materials and static node transforms). */
RASTER_API bool load_gltf(const std::string& path,GltfAsset& out,
                          const GltfLoadOptions& options = {},std::string* error = nullptr);

} // namespace raster
