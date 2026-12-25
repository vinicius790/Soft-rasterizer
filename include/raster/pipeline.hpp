#pragma once

#include "raster/export.hpp"

#include "framebuffer.hpp"
#include "mesh.hpp"
#include "shaders.hpp"
#include <vector>
#include <memory>

namespace raster {

class RenderContext;

enum class BlendMode { Opaque, Alpha, Additive };

struct PipelineConfig {
    bool backface_cull = true;
    bool depth_test = true;
    bool color_write = true;
    bool depth_write = true;
    BlendMode blend_mode = BlendMode::Opaque;
    int viewport_x = 0;
    int viewport_y = 0;
    int viewport_w = 0; // 0 => framebuffer size
    int viewport_h = 0;
    int tile_size = 16;
    /** 0 chooses hardware concurrency; explicit values cap participating workers per draw. */
    unsigned worker_threads = 0;
    /** Enable only for deterministic, side-effect-free vertex shaders. */
    bool cache_vertex_outputs = false;
};

/** Explicit, independently owned task scheduler. Keep it alive while pipelines use it. */
class RASTER_API RenderContext {
public:
    /** worker_threads=0 selects hardware concurrency, clamped to [1,32]. */
    explicit RenderContext(unsigned worker_threads = 0u);
    ~RenderContext();
    RenderContext(RenderContext&&) noexcept;
    RenderContext& operator=(RenderContext&&) noexcept;
    RenderContext(const RenderContext&) = delete;
    RenderContext& operator=(const RenderContext&) = delete;
    unsigned worker_count() const noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend struct Pipeline;
};

struct RASTER_API Pipeline {
    PipelineConfig config;
    RenderContext* context = nullptr; // non-owning; null uses the process default context
    VertexShader vs;
    FragmentShader fs;
    void draw_mesh(const Mesh& mesh, Framebuffer& fb) const;
};

/** Clip a triangle in homogeneous space against all six canonical frustum planes. */
RASTER_API void clip_triangle(const VSOut v[3], std::vector<VSOut>& out_tris);

/** Render a depth-only pass using light clip-space coordinates. */
RASTER_API ShadowMap render_shadow_map(const Mesh& mesh, const Mat4& light_mvp, int width, int height,
                            unsigned worker_threads = 0, bool backface_cull = true);

inline void viewport_transform(float ndc_x, float ndc_y, float ndc_z,
                               int vp_x, int vp_y, int vp_w, int vp_h,
                               float& sx, float& sy, float& sz) {
    sx = static_cast<float>(vp_x) + (ndc_x * 0.5f + 0.5f) * static_cast<float>(vp_w);
    sy = static_cast<float>(vp_y) + (1.0f - (ndc_y * 0.5f + 0.5f)) * static_cast<float>(vp_h);
    sz = ndc_z * 0.5f + 0.5f;
}

} // namespace raster
