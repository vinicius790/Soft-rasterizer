#include "raster/mesh.hpp"
#include "raster/obj.hpp"

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

namespace {

bool combine_obj_asset(const raster::ObjAsset& asset, raster::Mesh& output, std::string& error) {
    raster::Mesh combined;
    combined.material_libraries = asset.material_libraries;
    for (const auto& source : asset.meshes) {
        if (!source) {
            error = "OBJ asset contains a null mesh";
            return false;
        }
        if (source->vertices.size() > raster::kMaxMeshVertices - combined.vertices.size() ||
            source->indices.size() > raster::kMaxMeshIndices - combined.indices.size()) {
            error = "combined OBJ asset exceeds the RSMH vertex/index budget";
            return false;
        }
        if (combined.vertices.size() > static_cast<size_t>(std::numeric_limits<uint32_t>::max()) - source->vertices.size()) {
            error = "combined OBJ vertex offsets exceed uint32 range";
            return false;
        }
        const uint32_t vertex_offset = static_cast<uint32_t>(combined.vertices.size());
        const uint32_t first_index = static_cast<uint32_t>(combined.indices.size());
        combined.vertices.insert(combined.vertices.end(), source->vertices.begin(), source->vertices.end());
        for (const uint32_t index : source->indices) {
            if (index >= source->vertices.size() || index > std::numeric_limits<uint32_t>::max() - vertex_offset) {
                error = "OBJ submesh contains an invalid vertex index";
                return false;
            }
            combined.indices.push_back(vertex_offset + index);
        }
        if (source->submeshes.empty()) {
            combined.submeshes.push_back({first_index, static_cast<uint32_t>(source->indices.size()), {}, {}, {}});
        } else {
            for (const auto& submesh : source->submeshes) {
                if (submesh.first_index > source->indices.size() ||
                    submesh.index_count > source->indices.size() - submesh.first_index) {
                    error = "OBJ submesh metadata range is invalid";
                    return false;
                }
                combined.submeshes.push_back({
                    first_index + submesh.first_index,
                    submesh.index_count,
                    submesh.object_name,
                    submesh.group_name,
                    submesh.material_name
                });
            }
        }
    }
    const raster::MeshValidation validation = raster::validate_mesh(combined);
    if (!validation.valid) {
        error = validation.message;
        return false;
    }
    output = std::move(combined);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    bool strict = false;
    const char* input_path = nullptr;
    const char* output_path = nullptr;
    if (argc == 4 && std::string(argv[3]) == "--strict") strict = true;
    else if (argc != 3) {
        std::fprintf(stderr, "Usage: raster_assetc input.obj output.rmesh [--strict]\n");
        return 2;
    }
    input_path = argv[1];
    output_path = argv[2];

    raster::ObjAssetOptions options;
    options.strict_missing_resources = strict;
    options.strict_unsupported_directives = strict;
    raster::ObjAsset asset;
    std::string error;
    if (!raster::load_obj_asset(input_path, asset, options, &error)) {
        std::fprintf(stderr, "OBJ/MTL import failed: %s\n", error.c_str());
        return 1;
    }

    raster::Mesh mesh;
    if (!combine_obj_asset(asset, mesh, error)) {
        std::fprintf(stderr, "Asset validation failed: %s\n", error.c_str());
        return 1;
    }
    if (!raster::save_mesh_binary(output_path, mesh, &error)) {
        std::fprintf(stderr, "Asset write failed: %s\n", error.c_str());
        return 1;
    }

    const raster::Bounds3 bounds = raster::compute_bounds(mesh);
    std::printf("Wrote %s: %zu vertices, %zu triangles, %zu submeshes, %zu material libraries, bounds radius %.6f\n",
                output_path, mesh.vertices.size(), mesh.indices.size() / 3u,
                mesh.submeshes.size(), mesh.material_libraries.size(), bounds.radius);
    for (const auto& warning : asset.warnings)
        std::fprintf(stderr, "warning: %s\n", warning.c_str());
    if (!asset.materials.empty()) {
        std::fprintf(stderr,
            "note: parsed %zu MTL materials; RSMH stores geometry and material-name/library metadata, "
            "not embedded material values or texture payloads. Keep referenced MTL and image files beside the asset.\n",
            asset.materials.size());
    }
    return 0;
}
