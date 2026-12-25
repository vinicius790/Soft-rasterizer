#include "raster/mesh_optimization.hpp"

#ifdef RASTER_HAS_MESHOPTIMIZER
#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace raster {

Mesh optimize_mesh(const Mesh& input,
                   const MeshOptimizationOptions& options,
                   MeshOptimizationStats* stats) {
    if (input.vertices.size() > static_cast<size_t>(UINT32_MAX) ||
        input.indices.size() > static_cast<size_t>(UINT32_MAX))
        throw std::invalid_argument("mesh exceeds meshoptimizer 32-bit limits");
    if (input.indices.size() % 3 != 0)
        throw std::invalid_argument("mesh optimization requires a triangle-list index buffer");
    if (!std::isfinite(options.overdraw_threshold) || options.overdraw_threshold < 1.0f)
        throw std::invalid_argument("overdraw threshold must be finite and at least 1.0");
    if (options.overdraw && !options.vertex_cache)
        throw std::invalid_argument("overdraw optimization requires vertex-cache optimization");
    for (const uint32_t index : input.indices) {
        if (index >= input.vertices.size())
            throw std::invalid_argument("mesh optimization received an out-of-range vertex index");
    }

    Mesh output = input;
    if (output.indices.empty() || output.vertices.empty()) {
        if (stats) *stats = {input.vertices.size(), output.vertices.size(), 0};
        return output;
    }

    static_assert(sizeof(Vec3) == sizeof(float) * 3,
                  "meshoptimizer position input requires tightly packed float3");
    static_assert(offsetof(Vertex, position) == 0,
                  "meshoptimizer requires positions at the start of each vertex");

    // Optimize each submesh independently. Reordering the complete index
    // buffer would move triangles across material/object ranges and silently
    // corrupt draw semantics even though topology remained valid.
    struct Segment { uint32_t first = 0u; uint32_t count = 0u; size_t submesh = static_cast<size_t>(-1); };
    std::vector<Segment> segments;
    if (input.submeshes.empty()) {
        segments.push_back({0u, static_cast<uint32_t>(input.indices.size()), static_cast<size_t>(-1)});
    } else {
        std::vector<size_t> order(input.submeshes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return input.submeshes[a].first_index < input.submeshes[b].first_index;
        });
        size_t cursor = 0u;
        for (const size_t submesh_index : order) {
            const MeshSubmesh& submesh = input.submeshes[submesh_index];
            const size_t first = submesh.first_index;
            const size_t count = submesh.index_count;
            if (count % 3u != 0u || first < cursor || first > input.indices.size() ||
                count > input.indices.size() - first) {
                throw std::invalid_argument("mesh optimization received overlapping or invalid submesh ranges");
            }
            if (first > cursor) {
                const size_t gap = first - cursor;
                if (gap % 3u != 0u) throw std::invalid_argument("unassigned index gap is not a triangle list");
                segments.push_back({static_cast<uint32_t>(cursor), static_cast<uint32_t>(gap), static_cast<size_t>(-1)});
            }
            // Keep empty ranges in sequence so their output offsets are
            // assigned after earlier segments have actually been optimized.
            segments.push_back({static_cast<uint32_t>(first), static_cast<uint32_t>(count), submesh_index});
            cursor = first + count;
        }
        if (cursor < input.indices.size()) {
            const size_t gap = input.indices.size() - cursor;
            if (gap % 3u != 0u) throw std::invalid_argument("trailing unassigned index range is not a triangle list");
            segments.push_back({static_cast<uint32_t>(cursor), static_cast<uint32_t>(gap), static_cast<size_t>(-1)});
        }
    }

    std::vector<uint32_t> optimized_indices;
    optimized_indices.reserve(input.indices.size());
    for (const Segment& segment : segments) {
        const uint32_t new_first = static_cast<uint32_t>(optimized_indices.size());
        if (segment.submesh != static_cast<size_t>(-1)) {
            output.submeshes[segment.submesh].first_index = new_first;
            output.submeshes[segment.submesh].index_count = 0u;
        }
        if (segment.count == 0u) continue;
        std::vector<uint32_t> local(input.indices.begin() + segment.first,
                                    input.indices.begin() + segment.first + segment.count);
        for (const uint32_t index : local) {
            if (index >= input.vertices.size())
                throw std::invalid_argument("mesh optimization received an out-of-range vertex index");
        }
        std::vector<uint32_t> reordered(local.size());
        if (options.vertex_cache) {
            meshopt_optimizeVertexCache(reordered.data(), local.data(), local.size(), input.vertices.size());
            local.swap(reordered);
        }
        if (options.overdraw) {
            meshopt_optimizeOverdraw(reordered.data(), local.data(), local.size(),
                                     reinterpret_cast<const float*>(&input.vertices.front().position),
                                     input.vertices.size(), sizeof(Vertex), options.overdraw_threshold);
            local.swap(reordered);
        }
        optimized_indices.insert(optimized_indices.end(), local.begin(), local.end());
        if (segment.submesh != static_cast<size_t>(-1)) {
            output.submeshes[segment.submesh].first_index = new_first;
            output.submeshes[segment.submesh].index_count = segment.count;
        }
    }
    output.indices.swap(optimized_indices);

    if (options.vertex_fetch) {
        std::vector<Vertex> fetched(output.vertices.size());
        const std::size_t vertex_count = meshopt_optimizeVertexFetch(
            fetched.data(), output.indices.data(), output.indices.size(),
            output.vertices.data(), output.vertices.size(), sizeof(Vertex));
        fetched.resize(vertex_count);
        output.vertices.swap(fetched);
    }

    if (stats) *stats = {input.vertices.size(), output.vertices.size(), output.indices.size() / 3};
    return output;
}

Mesh simplify_mesh(const Mesh& input,
                   const MeshSimplificationOptions& options,
                   MeshOptimizationStats* stats) {
    if (input.vertices.size() > static_cast<size_t>(UINT32_MAX) ||
        input.indices.size() > static_cast<size_t>(UINT32_MAX))
        throw std::invalid_argument("mesh exceeds meshoptimizer 32-bit limits");
    if (input.indices.size() % 3u != 0u)
        throw std::invalid_argument("mesh simplification requires a triangle-list index buffer");
    if (!std::isfinite(options.target_triangle_ratio) || options.target_triangle_ratio <= 0.0f || options.target_triangle_ratio > 1.0f ||
        !std::isfinite(options.target_error) || options.target_error < 0.0f || options.target_error > 1.0f)
        throw std::invalid_argument("simplification ratio must be in (0,1] and target error in [0,1]");
    for (const uint32_t index : input.indices) {
        if (index >= input.vertices.size())
            throw std::invalid_argument("mesh simplification received an out-of-range vertex index");
    }
    static_assert(sizeof(Vec3) == sizeof(float) * 3, "meshoptimizer requires tightly packed float3 positions");
    static_assert(offsetof(Vertex, position) == 0, "meshoptimizer requires positions at the start of each vertex");

    Mesh output = input;
    if (input.indices.empty() || input.vertices.empty() || options.target_triangle_ratio >= 0.999999f) {
        if (stats) *stats = {input.vertices.size(), output.vertices.size(), input.indices.size() / 3u};
        return output;
    }

    struct Segment { uint32_t first = 0u; uint32_t count = 0u; size_t submesh = static_cast<size_t>(-1); };
    std::vector<Segment> segments;
    if (input.submeshes.empty()) {
        segments.push_back({0u, static_cast<uint32_t>(input.indices.size()), static_cast<size_t>(-1)});
    } else {
        std::vector<size_t> order(input.submeshes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return input.submeshes[a].first_index < input.submeshes[b].first_index;
        });
        size_t cursor = 0u;
        for (const size_t submesh_index : order) {
            const MeshSubmesh& submesh = input.submeshes[submesh_index];
            const size_t first = submesh.first_index;
            const size_t count = submesh.index_count;
            if (count % 3u != 0u || first < cursor || first > input.indices.size() || count > input.indices.size() - first)
                throw std::invalid_argument("mesh simplification received overlapping or invalid submesh ranges");
            if (first > cursor) {
                const size_t gap = first - cursor;
                if (gap % 3u != 0u) throw std::invalid_argument("unassigned index gap is not a triangle list");
                segments.push_back({static_cast<uint32_t>(cursor), static_cast<uint32_t>(gap), static_cast<size_t>(-1)});
            }
            segments.push_back({static_cast<uint32_t>(first), static_cast<uint32_t>(count), submesh_index});
            cursor = first + count;
        }
        if (cursor < input.indices.size()) {
            const size_t gap = input.indices.size() - cursor;
            if (gap % 3u != 0u) throw std::invalid_argument("trailing unassigned index range is not a triangle list");
            segments.push_back({static_cast<uint32_t>(cursor), static_cast<uint32_t>(gap), static_cast<size_t>(-1)});
        }
    }

    std::vector<uint32_t> simplified_indices;
    simplified_indices.reserve(input.indices.size());
    for (const Segment& segment : segments) {
        const size_t count = segment.count;
        const uint32_t new_first = static_cast<uint32_t>(simplified_indices.size());
        if (segment.submesh != static_cast<size_t>(-1)) {
            output.submeshes[segment.submesh].first_index = new_first;
            output.submeshes[segment.submesh].index_count = 0u;
        }
        if (count == 0u) continue;
        std::vector<uint32_t> local(input.indices.begin() + segment.first, input.indices.begin() + segment.first + segment.count);
        size_t target_count = static_cast<size_t>(std::floor(static_cast<double>(count) * options.target_triangle_ratio / 3.0)) * 3u;
        target_count = std::max<size_t>(3u, std::min(target_count, count));
        if (count < 3u || count % 3u != 0u)
            throw std::invalid_argument("mesh simplification segment is not a triangle list");
        std::vector<uint32_t> destination(count);
        float resulting_error = 0.0f;
        const unsigned int flags = options.lock_border ? static_cast<unsigned int>(meshopt_SimplifyLockBorder) : 0u;
        const size_t result_count = meshopt_simplify(destination.data(), local.data(), local.size(),
            reinterpret_cast<const float*>(&input.vertices.front().position), input.vertices.size(), sizeof(Vertex),
            target_count, options.target_error, flags, &resulting_error);
        if (result_count > count || result_count % 3u != 0u || !std::isfinite(resulting_error))
            throw std::runtime_error("meshoptimizer returned an invalid simplified index buffer");
        destination.resize(result_count);
        simplified_indices.insert(simplified_indices.end(), destination.begin(), destination.end());
        if (segment.submesh != static_cast<size_t>(-1))
            output.submeshes[segment.submesh].index_count = static_cast<uint32_t>(result_count);
    }
    output.indices.swap(simplified_indices);
    const MeshValidation validation = validate_mesh(output);
    if (!validation.valid) throw std::runtime_error("simplified mesh failed validation: " + validation.message);
    if (stats) *stats = {input.vertices.size(), output.vertices.size(), output.indices.size() / 3u};
    return output;
}

} // namespace raster
#endif
