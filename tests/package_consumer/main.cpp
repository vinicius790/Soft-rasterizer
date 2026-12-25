#include <raster/raster.hpp>

#include <cmath>
#include <iostream>

int main() {
    if (raster::version.major != 10u || raster::version.minor != 0u || raster::version.patch != 0u) {
        std::cerr << "installed version header does not report 10.0.0\n";
        return 1;
    }
    const raster::Mesh mesh = raster::make_cube();
    const raster::MeshValidation validation = raster::validate_mesh(mesh);
    if (!validation.valid || mesh.indices.size() != 36u) {
        std::cerr << "installed raster::core returned an invalid cube\n";
        return 2;
    }
    raster::RenderContext context(2u);
    if (context.worker_count() != 2u) return 3;
    raster::Framebuffer framebuffer(8, 8);
    framebuffer.clear();
    std::cout << "installed soft_raster 10.0.0 package consumer passed\n";
    return 0;
}
