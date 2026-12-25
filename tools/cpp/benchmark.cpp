#include "raster/framebuffer.hpp"
#include "raster/mesh.hpp"
#include "raster/pipeline.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

raster::Mesh make_grid(unsigned cells) {
    raster::Mesh mesh;
    const unsigned side = cells + 1u;
    mesh.vertices.reserve(static_cast<std::size_t>(side) * side);
    mesh.indices.reserve(static_cast<std::size_t>(cells) * cells * 6u);
    for (unsigned y = 0; y <= cells; ++y) {
        for (unsigned x = 0; x <= cells; ++x) {
            const float fx = static_cast<float>(x) / static_cast<float>(cells);
            const float fy = static_cast<float>(y) / static_cast<float>(cells);
            mesh.vertices.push_back({{-1.0f + 2.0f * fx, -1.0f + 2.0f * fy, 0.0f},
                                     {0.0f, 0.0f, 1.0f}, {fx, fy}});
        }
    }
    for (unsigned y = 0; y < cells; ++y) {
        for (unsigned x = 0; x < cells; ++x) {
            const uint32_t a = y * side + x;
            const uint32_t b = a + 1u;
            const uint32_t c = a + side + 1u;
            const uint32_t d = a + side;
            mesh.indices.insert(mesh.indices.end(), {a, b, c, a, c, d});
        }
    }
    return mesh;
}

raster::Pipeline make_pipeline(unsigned workers, raster::RenderContext& context) {
    raster::Pipeline pipeline;
    pipeline.context = &context;
    pipeline.config.backface_cull = false;
    pipeline.config.worker_threads = workers;
    pipeline.config.cache_vertex_outputs = true;
    pipeline.vs = [](const raster::Vertex& vertex) {
        raster::VSOut output;
        output.clip = raster::Vec4(vertex.position, 1.0f);
        output.world_pos = vertex.position;
        output.normal = vertex.normal;
        output.uv = vertex.uv;
        output.color = {0.2f + 0.8f * vertex.uv.x, 0.2f + 0.8f * vertex.uv.y, 0.7f};
        return output;
    };
    pipeline.fs = [](const raster::FSIn& input) { return input.color; };
    return pipeline;
}

struct Measurement {
    double minimum = 0.0;
    double median = 0.0;
    double p95 = 0.0;
    double maximum = 0.0;
    uint64_t hash = 0u;
};

Measurement run_case(const raster::Mesh& mesh, unsigned workers, int iterations, int width, int height,
                     raster::RenderContext& context) {
    raster::Pipeline pipeline = make_pipeline(workers, context);
    raster::Framebuffer framebuffer(width, height);
    constexpr int warmup_iterations = 2;
    for (int i = 0; i < warmup_iterations; ++i) {
        framebuffer.clear();
        pipeline.draw_mesh(mesh, framebuffer);
    }

    std::vector<double> elapsed;
    elapsed.reserve(static_cast<std::size_t>(iterations));
    for (int i = 0; i < iterations; ++i) {
        framebuffer.clear();
        const auto start = std::chrono::steady_clock::now();
        pipeline.draw_mesh(mesh, framebuffer);
        const auto stop = std::chrono::steady_clock::now();
        elapsed.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::sort(elapsed.begin(), elapsed.end());
    const auto percentile = [&](double q) {
        const double position = q * static_cast<double>(elapsed.size() - 1u);
        const size_t index = static_cast<size_t>(std::ceil(position));
        return elapsed[std::min(index, elapsed.size() - 1u)];
    };
    Measurement result;
    result.minimum = elapsed.front();
    result.median = elapsed[elapsed.size() / 2u];
    result.p95 = percentile(0.95);
    result.maximum = elapsed.back();
    result.hash = raster::framebuffer_hash(framebuffer);
    std::printf("workers=%-2u min=%8.3f ms median=%8.3f ms p95=%8.3f ms max=%8.3f ms FPS=%7.2f hash=0x%016llx\n",
                workers, result.minimum, result.median, result.p95, result.maximum,
                1000.0 / result.median, static_cast<unsigned long long>(result.hash));
    return result;
}

} // namespace

int main(int argc, char** argv) {
    int iterations = 15;
    int dimension = 192;
    if (argc > 1) iterations = std::atoi(argv[1]);
    if (argc > 2) dimension = std::atoi(argv[2]);
    if (iterations < 3 || iterations > 1000 || dimension < 32 || dimension > 256) {
        std::fprintf(stderr, "Usage: raster_bench [iterations:3..1000] [grid_cells:32..256]\n");
        return 2;
    }

    const raster::Mesh mesh = make_grid(static_cast<unsigned>(dimension));
    const unsigned max_workers = 4u;
    raster::RenderContext context(max_workers);
    std::printf("CPU rasterizer benchmark 10.0.0: %zu vertices, %zu triangles, %dx%d framebuffer; %d measured + 2 warm-up iterations\n",
                mesh.vertices.size(), mesh.indices.size() / 3u, dimension * 4, dimension * 4, iterations);

    const unsigned worker_options[] = {1u, 2u, 4u, 0u};
    uint64_t reference_hash = 0u;
    bool first = true;
    for (const unsigned workers : worker_options) {
        const Measurement measurement = run_case(mesh, workers, iterations, dimension * 4, dimension * 4, context);
        if (first) {
            reference_hash = measurement.hash;
            first = false;
        } else if (measurement.hash != reference_hash) {
            std::fprintf(stderr, "serial/parallel framebuffer hashes differ for workers=%u\n", workers);
            return 1;
        }
    }
    std::puts("All worker configurations produced identical framebuffer hashes.");
    return 0;
}
