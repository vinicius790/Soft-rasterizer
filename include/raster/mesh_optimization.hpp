#pragma once

#include "mesh.hpp"

#ifdef RASTER_HAS_MESHOPTIMIZER
#include <cstddef>

namespace raster {

/**
 * Options for the optional meshoptimizer integration.
 * Reordering preserves geometry and vertex attributes; it does not simplify
 * the mesh or change its triangle count.
 */
struct MeshOptimizationOptions {
    bool vertex_cache = true;
    bool overdraw = true;
    bool vertex_fetch = true;
    float overdraw_threshold = 1.05f;
};

struct MeshOptimizationStats {
    std::size_t input_vertices = 0;
    std::size_t output_vertices = 0;
    std::size_t triangles = 0;
};

/**
 * Return a reordered copy of a triangle-list mesh. Throws std::invalid_argument
 * for malformed indices, non-triangle index counts, or invalid options.
 * Requires configuring with -DRASTER_ENABLE_MESHOPTIMIZER=ON.
 */
RASTER_API Mesh optimize_mesh(const Mesh& input,
                   const MeshOptimizationOptions& options = {},
                   MeshOptimizationStats* stats = nullptr);

struct MeshSimplificationOptions {
    float target_triangle_ratio = 0.5f; // (0, 1], relative to each submesh independently
    float target_error = 0.01f;        // meshoptimizer relative geometric error budget
    bool lock_border = false;
};

/**
 * Create a simplified LOD mesh while preserving vertex attributes and submesh
 * boundaries. Vertex storage is retained; only triangle indices are reduced.
 * Requires RASTER_ENABLE_MESHOPTIMIZER=ON.
 */
RASTER_API Mesh simplify_mesh(const Mesh& input,
                    const MeshSimplificationOptions& options = {},
                    MeshOptimizationStats* stats = nullptr);

} // namespace raster
#endif
