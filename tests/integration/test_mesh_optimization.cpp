#include "raster/mesh.hpp"
#include "raster/mesh_optimization.hpp"

#include <cstdio>
#include <stdexcept>

int main() {
    raster::Mesh mesh = raster::make_cube();
    raster::MeshOptimizationStats stats;
    const raster::Mesh optimized = raster::optimize_mesh(mesh, {}, &stats);
    if (optimized.indices.size() != mesh.indices.size() ||
        optimized.indices.size() % 3 != 0 ||
        stats.triangles != mesh.indices.size() / 3 ||
        optimized.vertices.empty()) {
        std::fprintf(stderr, "meshoptimizer output shape is invalid\n");
        return 1;
    }
    for (uint32_t index : optimized.indices) {
        if (index >= optimized.vertices.size()) {
            std::fprintf(stderr, "meshoptimizer output index is out of range\n");
            return 1;
        }
    }

    // Submesh ranges represent independent materials/objects and must never
    // exchange triangles during cache/overdraw optimization.
    raster::Mesh grouped;
    const raster::Mesh source_cube = raster::make_cube();
    for (const float offset : {-3.0f, 3.0f}) {
        const uint32_t vertex_offset = static_cast<uint32_t>(grouped.vertices.size());
        const uint32_t first_index = static_cast<uint32_t>(grouped.indices.size());
        for (auto vertex : source_cube.vertices) {
            vertex.position.x += offset;
            grouped.vertices.push_back(vertex);
        }
        for (const uint32_t index : source_cube.indices) grouped.indices.push_back(vertex_offset + index);
        grouped.submeshes.push_back({first_index, static_cast<uint32_t>(source_cube.indices.size()),
                                     offset < 0.0f ? "left" : "right", "group", offset < 0.0f ? "mat_left" : "mat_right"});
    }
    const raster::Mesh grouped_optimized = raster::optimize_mesh(grouped);
    if (grouped_optimized.submeshes.size() != 2u) {
        std::fprintf(stderr, "meshoptimizer dropped submesh metadata\n");
        return 1;
    }
    for (size_t submesh_index = 0; submesh_index < grouped_optimized.submeshes.size(); ++submesh_index) {
        const auto& range = grouped_optimized.submeshes[submesh_index];
        for (size_t i = range.first_index; i < static_cast<size_t>(range.first_index) + range.index_count; ++i) {
            const auto& vertex = grouped_optimized.vertices[grouped_optimized.indices[i]];
            if ((submesh_index == 0u && vertex.position.x >= 0.0f) ||
                (submesh_index == 1u && vertex.position.x <= 0.0f)) {
                std::fprintf(stderr, "meshoptimizer moved triangles across submesh boundaries\n");
                return 1;
            }
        }
    }

    bool rejected = false;

    // Empty metadata anchors must keep their offset after preceding ranges are
    // reordered; they must not be pinned to the initial empty output buffer.
    raster::Mesh with_empty_anchor = grouped;
    with_empty_anchor.submeshes.push_back({static_cast<uint32_t>(with_empty_anchor.indices.size()), 0u, "anchor", "", ""});
    const raster::Mesh anchor_optimized = raster::optimize_mesh(with_empty_anchor);
    const auto& anchor = anchor_optimized.submeshes.back();
    if (anchor.index_count != 0u || anchor.first_index != anchor_optimized.indices.size()) {
        std::fprintf(stderr, "meshoptimizer misplaced empty submesh anchor\n");
        return 1;
    }


    raster::Mesh dense = raster::make_uv_sphere(1.0f, 48u, 24u);
    raster::MeshSimplificationOptions simplify_options;
    simplify_options.target_triangle_ratio = 0.55f;
    simplify_options.target_error = 0.12f;
    raster::MeshOptimizationStats simplify_stats;
    const raster::Mesh simplified = raster::simplify_mesh(dense, simplify_options, &simplify_stats);
    if (!raster::validate_mesh(simplified).valid ||
        simplified.indices.size() > dense.indices.size() ||
        simplify_stats.triangles != simplified.indices.size() / 3u) {
        std::fprintf(stderr, "meshoptimizer simplification output is invalid\n");
        return 1;
    }

    rejected = false;
    try {
        raster::MeshSimplificationOptions invalid_simplify;
        invalid_simplify.target_triangle_ratio = 0.0f;
        (void)raster::simplify_mesh(dense, invalid_simplify);
    } catch (const std::invalid_argument&) { rejected = true; }
    if (!rejected) {
        std::fprintf(stderr, "meshoptimizer accepted an invalid simplification ratio\n");
        return 1;
    }

    const raster::Mesh grouped_simplified = raster::simplify_mesh(grouped, simplify_options);
    if (grouped_simplified.submeshes.size() != grouped.submeshes.size()) {
        std::fprintf(stderr, "mesh simplification dropped submesh boundaries\n");
        return 1;
    }
    for (size_t submesh_index = 0; submesh_index < grouped_simplified.submeshes.size(); ++submesh_index) {
        const auto& range = grouped_simplified.submeshes[submesh_index];
        for (size_t i = range.first_index; i < static_cast<size_t>(range.first_index) + range.index_count; ++i) {
            const auto& vertex = grouped_simplified.vertices[grouped_simplified.indices[i]];
            if ((submesh_index == 0u && vertex.position.x >= 0.0f) ||
                (submesh_index == 1u && vertex.position.x <= 0.0f)) {
                std::fprintf(stderr, "mesh simplification crossed a submesh/material boundary\n");
                return 1;
            }
        }
    }

    rejected = false;
    try {
        raster::Mesh malformed = mesh;
        malformed.indices.push_back(0);
        (void)raster::optimize_mesh(malformed);
    } catch (const std::invalid_argument&) { rejected = true; }
    if (!rejected) {
        std::fprintf(stderr, "meshoptimizer accepted a non-triangle index list\n");
        return 1;
    }

    rejected = false;
    try {
        raster::MeshOptimizationOptions invalid_options;
        invalid_options.vertex_cache = false;
        invalid_options.overdraw = true;
        (void)raster::optimize_mesh(mesh, invalid_options);
    } catch (const std::invalid_argument&) { rejected = true; }
    if (!rejected) {
        std::fprintf(stderr, "overdraw optimization accepted a non-cache-optimized input mode\n");
        return 1;
    }
    std::puts("meshoptimizer integration tests passed");
    return 0;
}
