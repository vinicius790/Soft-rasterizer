#pragma once

#include "raster/export.hpp"
#include "raster/scene.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace raster {

struct ObjAssetOptions {
    ObjLoadLimits geometry;
    size_t max_material_libraries = 64u;
    size_t max_material_file_bytes = 8u * 1024u * 1024u;
    size_t max_total_material_bytes = 32u * 1024u * 1024u;
    size_t max_texture_file_bytes = 64u * 1024u * 1024u;
    size_t max_total_texture_pixels = 64u * 1000u * 1000u;
    bool strict_missing_resources = false;
    bool strict_unsupported_directives = false;
};

struct ObjMaterial {
    std::string name;
    PbrMaterial material;
};

/** Keeps meshes and decoded textures alive while Scene materials reference them. */
struct RASTER_API ObjAsset {
    Scene scene;
    std::vector<std::shared_ptr<Mesh>> meshes;
    std::vector<std::shared_ptr<Texture>> textures;
    std::vector<ObjMaterial> materials;
    std::vector<std::string> material_libraries;
    std::vector<std::string> warnings;
};

/** Load OBJ geometry, MTL metallic/roughness approximations and local image maps. */
RASTER_API bool load_obj_asset(const std::string& path, ObjAsset& out,
                               const ObjAssetOptions& options = {}, std::string* error = nullptr);

} // namespace raster
