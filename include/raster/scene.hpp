#pragma once

#include "raster/export.hpp"

#include "camera.hpp"
#include "material.hpp"
#include "pipeline.hpp"
#include <memory>
#include <vector>

namespace raster {

struct SceneMeshLod {
    // Select this mesh when camera distance to the object's base-mesh center
    // is >= min_distance. Entries must be strictly ascending by distance.
    float min_distance = 0.0f;
    std::shared_ptr<const Mesh> mesh;
};

struct SceneObject {
    std::shared_ptr<const Mesh> mesh;
    std::vector<SceneMeshLod> lods;
    Mat4 model = Mat4::identity();
    PbrMaterial material;
    bool visible = true;
    uint32_t layer_mask = 0xffffffffu;
};

struct RASTER_API Scene {
    Vec3 ambient_irradiance{0.03f,0.03f,0.03f};
    const CubeMap* environment = nullptr;
    const CubeMap* diffuse_environment = nullptr;
    std::vector<DirectionalLight> directional_lights;
    std::vector<PointLight> point_lights;
    std::vector<SceneObject> objects;

    size_t add_object(SceneObject object);
    void clear();
};

struct SceneRenderOptions {
    PipelineConfig pipeline;
    RenderContext* context = nullptr; // non-owning; must outlive render_scene()
    uint32_t layer_mask = 0xffffffffu;
    bool frustum_culling = true; // conservative clip-space AABB test
    Color clear_color{20,24,40,255};
    bool clear_framebuffer = true;
    Mat4 light_view_projection = Mat4::identity();
    float shadow_bias = 0.0015f;
    int shadow_pcf_radius = 1;
};

struct SceneRenderStats {
    size_t submitted_objects = 0;
    size_t rendered_objects = 0;
    size_t skipped_objects = 0;
    size_t frustum_culled_objects = 0;
    size_t lod_selected_objects = 0;
    size_t submitted_triangles = 0;
};

/** Draw a scene through the CPU rasterizer using per-object materials, distance-based LOD and conservative frustum culling. */
RASTER_API SceneRenderStats render_scene(const Scene& scene,const Camera& camera,Framebuffer& target,
                              const SceneRenderOptions& options = {},const ShadowMap* shadow_map = nullptr);
/** Render depth for objects visible on layer_mask; default includes every layer. */
RASTER_API ShadowMap render_scene_shadow_map(const Scene& scene,const Mat4& light_view_projection,int width,int height,
                                  const PipelineConfig& pipeline_config = {},
                                  uint32_t layer_mask = 0xffffffffu);

} // namespace raster
