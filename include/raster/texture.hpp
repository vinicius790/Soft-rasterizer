#pragma once

#include "raster/export.hpp"

#include "math.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace raster {

enum class AddressMode { Repeat, Clamp, Mirror };
enum class TextureFilter { Nearest, Linear };
enum class MipFilter { None, Nearest, Linear };
enum class TextureColorSpace { SRGB, Linear };

struct RASTER_API Texture {
    struct Level {
        int w = 0, h = 0;
        std::vector<Vec3> rgb; // linear-light RGB in [0,1]
        std::vector<float> alpha; // straight alpha in [0,1]; empty means fully opaque
    };

    std::vector<Level> mips;
    AddressMode address_u = AddressMode::Repeat;
    AddressMode address_v = AddressMode::Repeat;
    TextureFilter mag_filter = TextureFilter::Linear;
    TextureFilter min_filter = TextureFilter::Linear;
    MipFilter mip_filter = MipFilter::Linear;

    int width() const { return mips.empty() ? 0 : mips.front().w; }
    int height() const { return mips.empty() ? 0 : mips.front().h; }
    bool empty() const { return mips.empty(); }

    /** Convert 1/2/3/4-channel 8-bit sRGB data to linear RGB. */
    static Texture from_rgb8(int w, int h, const uint8_t* data, int channels);
    static Texture from_rgb8_linear(int w, int h, const uint8_t* data, int channels);
    static Texture from_rgb8_impl(int w, int h, const uint8_t* data, int channels, bool decode_srgb);
    void build_mipmaps();
    Vec3 sample_level(float u, float v, int level, TextureFilter filter = TextureFilter::Linear) const;
    Vec3 sample(float u, float v, float lod) const;
    Vec3 sample_grad(float u, float v, Vec2 ddx, Vec2 ddy) const;
    float sample_alpha_level(float u, float v, int level, TextureFilter filter = TextureFilter::Linear) const;
    float sample_alpha(float u, float v, float lod) const;
    float sample_alpha_grad(float u, float v, Vec2 ddx, Vec2 ddy) const;
};

/** Conventional cubemap face order: +X, -X, +Y, -Y, +Z, -Z. */
struct RASTER_API CubeMap {
    std::array<Texture, 6> faces;
    bool complete() const;
    void build_mipmaps_seamless();
    Vec3 sample(Vec3 direction, float lod = 0.0f) const;
};

/** CPU precomputation for split-sum image-based lighting. Diffuse output stores cosine-weighted average radiance. */
RASTER_API CubeMap make_diffuse_irradiance_cubemap(const CubeMap& environment, int face_size = 16,
                                                   unsigned sample_count = 256);
/** GGX importance-sampled specular prefilter; mip level corresponds to perceptual roughness. */
RASTER_API CubeMap make_ggx_prefiltered_cubemap(const CubeMap& environment, int face_size = 128,
                                               unsigned sample_count = 256);
/** Split-sum GGX BRDF integration LUT. R=scale, G=bias; sample with NdotV on U and roughness on V. */
RASTER_API Texture make_brdf_integration_lut(int size = 128, unsigned sample_count = 256);

RASTER_API bool load_image_texture_from_memory(const uint8_t* bytes,size_t size,Texture& out,TextureColorSpace color_space = TextureColorSpace::SRGB);
RASTER_API bool load_png_texture(const std::string& path, Texture& out, TextureColorSpace color_space = TextureColorSpace::SRGB);

} // namespace raster
