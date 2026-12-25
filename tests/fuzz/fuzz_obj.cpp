#include "raster/mesh.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, std::size_t size) {
    raster::Mesh mesh;
    std::string error;
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    if (raster::load_obj_from_memory(input, mesh, &error)) {
        if (mesh.indices.size() % 3 != 0) __builtin_trap();
        for (const uint32_t index : mesh.indices) {
            if (index >= mesh.vertices.size()) __builtin_trap();
        }
        for (const raster::Vertex& vertex : mesh.vertices) {
            if (!raster::finite(vertex.position) || !raster::finite(vertex.normal) || !raster::finite(vertex.uv))
                __builtin_trap();
        }
    }
    return 0;
}
