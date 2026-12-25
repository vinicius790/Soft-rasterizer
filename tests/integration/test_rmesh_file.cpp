#include "raster/mesh.hpp"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    raster::Mesh mesh;
    std::string error;
    if (!raster::load_mesh_binary(argv[1], mesh, &error)) {
        std::fprintf(stderr, "converted RSMH could not be loaded: %s\n", error.c_str());
        return 1;
    }
    const raster::MeshValidation validation = raster::validate_mesh(mesh);
    if (!validation.valid || mesh.indices.empty() || mesh.indices.size() % 3u != 0u) {
        std::fprintf(stderr, "converted RSMH failed mesh validation\n");
        return 1;
    }
    std::puts("asset converter output round-trip passed");
    return 0;
}
