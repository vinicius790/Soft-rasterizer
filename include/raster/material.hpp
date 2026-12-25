#pragma once

#include "raster/export.hpp"

#include "shaders.hpp"
#include <vector>

namespace raster {

enum class AlphaMode { Opaque, Mask, Blend };

/** Metallic-roughness material. Factors and emissive values are linear-light. */
struct RASTER_API PbrMaterial {
    Vec4 base_color_factor{1.0f,1.0f,1.0f,1.0f};
    float metallic = 0.0f;
    float roughness = 0.7f;
    float occlusion_strength = 1.0f;
    Vec3 emissive_factor{};
    float normal_scale = 1.0f;
    AlphaMode alpha_mode = AlphaMode::Opaque;
    float alpha_cutoff = 0.5f;
    bool double_sided = false;
    const Texture* base_color_map = nullptr;
    const Texture* metallic_roughness_map = nullptr; // G = roughness, B = metallic (glTF convention)
    const Texture* roughness_map = nullptr; // R channel; useful for standalone material formats
    const Texture* metallic_map = nullptr; // R channel; useful for standalone material formats
    const Texture* opacity_map = nullptr; // R channel multiplies material/vertex/base-map alpha
    const Texture* normal_map = nullptr;
    const Texture* occlusion_map = nullptr;          // R = occlusion
    const Texture* emissive_map = nullptr;
};

struct DirectionalLight {
    Vec3 direction{0.4f,1.0f,0.3f}; // direction from shaded point toward the light
    Vec3 color{1.0f,1.0f,1.0f};
    float intensity = 1.0f;         // radiometric multiplier
    // Optional shadow data belongs to this light; pointers are non-owning.
    const ShadowMap* shadow_map = nullptr;
    Mat4 shadow_view_projection = Mat4::identity();
    float shadow_bias = 0.0015f;
    int shadow_pcf_radius = 1;
};

struct PointLight {
    Vec3 position{};
    Vec3 color{1.0f,1.0f,1.0f};
    float intensity = 25.0f;
    float range = 0.0f;              // <= 0 disables range cutoff
};

struct PbrLighting {
    Vec3 ambient_irradiance{0.03f,0.03f,0.03f};
    Vec3 camera_position{};
    std::vector<DirectionalLight> directional;
    std::vector<PointLight> point;
    const ShadowMap* shadow_map = nullptr;
    const CubeMap* environment = nullptr; // GGX-prefiltered specular environment when available
    const CubeMap* diffuse_environment = nullptr; // cosine-weighted diffuse irradiance environment
    const Texture* brdf_lut = nullptr; // split-sum GGX integration LUT (R=scale, G=bias)
    float shadow_bias = 0.0015f;
    int shadow_pcf_radius = 1;
};

RASTER_API bool validate_pbr_material(const PbrMaterial& material,std::string* error = nullptr);

/** Cook-Torrance BRDF with GGX normal distribution and Schlick geometry/Fresnel. */
RASTER_API FragmentShader make_pbr_fs(const PbrMaterial& material, const PbrLighting& lighting);

} // namespace raster
