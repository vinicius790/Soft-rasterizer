#include "raster/scene.hpp"

#include <stdexcept>
#include <algorithm>
#include <numeric>
#include <unordered_map>

namespace raster {
namespace {

Bounds3 cached_bounds(const Mesh& mesh, std::unordered_map<const Mesh*, Bounds3>& cache) {
    const auto found = cache.find(&mesh);
    if (found != cache.end()) return found->second;
    const Bounds3 bounds = compute_bounds(mesh);
    cache.emplace(&mesh, bounds);
    return bounds;
}

// Conservative homogeneous clip-space test. A transformed local AABB is
// rejected only when all eight corners lie outside the same clip plane.
bool outside_camera_frustum(const Bounds3& bounds, const Mat4& model, const Mat4& view_projection) {
    if (!bounds.valid) return false;
    bool outside_left=true, outside_right=true, outside_bottom=true, outside_top=true;
    bool outside_near=true, outside_far=true;
    for (unsigned mask=0; mask<8u; ++mask) {
        const Vec3 point{(mask&1u)?bounds.maximum.x:bounds.minimum.x,
                         (mask&2u)?bounds.maximum.y:bounds.minimum.y,
                         (mask&4u)?bounds.maximum.z:bounds.minimum.z};
        const Vec4 clip = view_projection * (model * Vec4(point, 1.0f));
        if (!std::isfinite(clip.x) || !std::isfinite(clip.y) ||
            !std::isfinite(clip.z) || !std::isfinite(clip.w)) return false;
        outside_left   = outside_left   && (clip.x < -clip.w);
        outside_right  = outside_right  && (clip.x >  clip.w);
        outside_bottom = outside_bottom && (clip.y < -clip.w);
        outside_top    = outside_top    && (clip.y >  clip.w);
        outside_near   = outside_near   && (clip.z < -clip.w);
        outside_far    = outside_far    && (clip.z >  clip.w);
    }
    return outside_left || outside_right || outside_bottom || outside_top || outside_near || outside_far;
}

} // namespace

size_t Scene::add_object(SceneObject object) {
    if (!object.mesh) throw std::invalid_argument("scene object requires a mesh");
    const MeshValidation validation=validate_mesh(*object.mesh);
    if (!validation.valid) throw std::invalid_argument("scene object mesh is invalid: "+validation.message);
    float previous_distance = 0.0f;
    for (const SceneMeshLod& lod : object.lods) {
        if (!lod.mesh || !std::isfinite(lod.min_distance) || lod.min_distance <= previous_distance)
            throw std::invalid_argument("scene LODs require non-null meshes and strictly ascending positive distance thresholds");
        const MeshValidation lod_validation = validate_mesh(*lod.mesh);
        if (!lod_validation.valid) throw std::invalid_argument("scene LOD mesh is invalid: " + lod_validation.message);
        previous_distance = lod.min_distance;
    }
    for (float value:object.model.m) if (!std::isfinite(value)) throw std::invalid_argument("scene object transform must be finite");
    objects.push_back(std::move(object));
    return objects.size()-1u;
}

void Scene::clear() { objects.clear(); directional_lights.clear(); point_lights.clear(); ambient_irradiance={0.03f,0.03f,0.03f}; environment=nullptr; diffuse_environment=nullptr; }

SceneRenderStats render_scene(const Scene& scene,const Camera& camera,Framebuffer& target,
                              const SceneRenderOptions& options,const ShadowMap* shadow_map) {
    if (target.width<=0||target.height<=0) throw std::invalid_argument("scene rendering requires a valid framebuffer");
    const Mat4 view=camera.view_matrix();
    const Mat4 projection=camera.projection_matrix(static_cast<float>(target.width)/static_cast<float>(target.height));
    const Mat4 view_projection = projection * view;
    SceneRenderStats stats;
    if (options.clear_framebuffer) target.clear(options.clear_color,1.0f);
    std::unordered_map<const Mesh*, Bounds3> bounds_cache;
    bounds_cache.reserve(scene.objects.size());
    std::vector<size_t> opaque,transparent;
    std::unordered_map<size_t, const Mesh*> selected_meshes;
    selected_meshes.reserve(scene.objects.size());
    opaque.reserve(scene.objects.size()); transparent.reserve(scene.objects.size());
    for (size_t i=0;i<scene.objects.size();++i) {
        const SceneObject& object=scene.objects[i]; ++stats.submitted_objects;
        if (!object.visible||(object.layer_mask&options.layer_mask)==0u||!object.mesh) { ++stats.skipped_objects; continue; }
        const Bounds3 base_bounds = cached_bounds(*object.mesh, bounds_cache);
        const Vec3 base_center = base_bounds.valid ? base_bounds.center : Vec3{};
        const Vec3 world_center = (object.model * Vec4(base_center, 1.0f)).xyz();
        const float camera_distance = length(world_center - camera.position);
        const Mesh* selected_mesh = object.mesh.get();
        for (const SceneMeshLod& lod : object.lods) {
            if (camera_distance >= lod.min_distance) selected_mesh = lod.mesh.get();
            else break;
        }
        if (selected_mesh != object.mesh.get()) ++stats.lod_selected_objects;
        if (options.frustum_culling && outside_camera_frustum(cached_bounds(*selected_mesh, bounds_cache), object.model, view_projection)) {
            ++stats.skipped_objects;
            ++stats.frustum_culled_objects;
            continue;
        }
        selected_meshes.emplace(i, selected_mesh);
        if (object.material.alpha_mode==AlphaMode::Blend) transparent.push_back(i); else opaque.push_back(i);
    }
    // Transparent geometry is order-dependent; render it back-to-front using world-space bounds centers.
    auto distance_squared=[&](size_t index) {
        const SceneObject& object=scene.objects[index];
        const auto selected = selected_meshes.find(index);
        const Mesh& mesh = *(selected != selected_meshes.end() ? selected->second : object.mesh.get());
        const Bounds3 bounds=cached_bounds(mesh, bounds_cache);
        const Vec3 local_center=bounds.valid?bounds.center:Vec3{};
        const Vec3 world=(object.model*Vec4(local_center,1.0f)).xyz();
        return dot(world-camera.position,world-camera.position);
    };
    std::stable_sort(transparent.begin(),transparent.end(),[&](size_t a,size_t b){return distance_squared(a)>distance_squared(b);});
    opaque.insert(opaque.end(),transparent.begin(),transparent.end());
    for (size_t index:opaque) {
        const SceneObject& object=scene.objects[index];
        ShaderUniforms uniforms;
        uniforms.model=object.model; uniforms.view=view; uniforms.proj=projection;
        uniforms.mvp=projection*view*object.model;
        uniforms.light_mvp=options.light_view_projection*object.model;
        uniforms.camera_position=camera.position;
        Pipeline pipeline;
        pipeline.context = options.context;
        pipeline.config=options.pipeline;
        pipeline.config.backface_cull=object.material.double_sided?false:options.pipeline.backface_cull;
        if (object.material.alpha_mode==AlphaMode::Blend) {
            pipeline.config.blend_mode=BlendMode::Alpha;
            pipeline.config.depth_write=false;
        } else {
            pipeline.config.blend_mode=BlendMode::Opaque;
        }
        pipeline.vs=make_default_vs(uniforms);
        PbrLighting lighting;
        lighting.camera_position=camera.position;
        lighting.ambient_irradiance=scene.ambient_irradiance;
        lighting.directional=scene.directional_lights;
        lighting.point=scene.point_lights;
        lighting.environment=scene.environment;
        lighting.diffuse_environment=scene.diffuse_environment;
        lighting.shadow_map=shadow_map;
        lighting.shadow_bias=options.shadow_bias;
        lighting.shadow_pcf_radius=options.shadow_pcf_radius;
        pipeline.fs=make_pbr_fs(object.material,lighting);
        const auto selected = selected_meshes.find(index);
        const Mesh& mesh = *(selected != selected_meshes.end() ? selected->second : object.mesh.get());
        pipeline.draw_mesh(mesh,target);
        ++stats.rendered_objects;
        stats.submitted_triangles+=mesh.indices.size()/3u;
    }
    return stats;
}

ShadowMap render_scene_shadow_map(const Scene& scene,const Mat4& light_view_projection,int width,int height,
                                  const PipelineConfig& pipeline_config,uint32_t layer_mask) {
    Framebuffer depth(width,height,1);
    depth.clear({0,0,0,255},1.0f);
    for (const SceneObject& object:scene.objects) {
        if (!object.visible||(object.layer_mask&layer_mask)==0u||!object.mesh) continue;
        ShaderUniforms uniforms;
        uniforms.model=object.model;
        uniforms.mvp=light_view_projection*object.model;
        uniforms.light_mvp=uniforms.mvp;
        Pipeline pipeline;
        pipeline.config=pipeline_config;
        pipeline.config.color_write=false;
        pipeline.config.depth_test=true;
        pipeline.vs=make_default_vs(uniforms);
        pipeline.draw_mesh(*object.mesh,depth);
    }
    ShadowMap result(width,height);
    result.depth=std::move(depth.depth);
    return result;
}

} // namespace raster
