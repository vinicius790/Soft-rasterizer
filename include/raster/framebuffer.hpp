#pragma once

#include "raster/export.hpp"

#include "math.hpp"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace raster {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;

    /** Encode linear-light RGB to 8-bit sRGB for display/output. */
    static Color from_float(Vec3 linear_rgb, float alpha = 1.0f) {
        auto encode = [](float v) -> uint8_t {
            v = clamp01(std::isfinite(v) ? v : 0.0f);
            const float s = v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
            return static_cast<uint8_t>(clamp01(s) * 255.0f + 0.5f);
        };
        const float a = clamp01(std::isfinite(alpha) ? alpha : 1.0f);
        return {encode(linear_rgb.x), encode(linear_rgb.y), encode(linear_rgb.z),
                static_cast<uint8_t>(a * 255.0f + 0.5f)};
    }
};

enum class ToneMapper { LinearClamp, Reinhard, ACES };

struct RASTER_API Framebuffer {
    int width = 0;
    int height = 0;
    int samples = 1;
    std::vector<Color> color;
    std::vector<float> depth;
    /** Optional linear-light HDR values, one Vec3 per sample. */
    std::vector<Vec3> hdr_color;
    bool hdr_enabled = false;
    ToneMapper tone_mapper = ToneMapper::ACES;
    float exposure_ev = 0.0f;

    Framebuffer() = default;
    Framebuffer(int w, int h, int sample_count = 1) { resize(w, h, sample_count); }

    void resize(int w, int h, int sample_count = 1) {
        constexpr uint64_t max_samples = 67108864ULL;
        if (w <= 0 || h <= 0 || (sample_count != 1 && sample_count != 2 && sample_count != 4 && sample_count != 8) ||
            static_cast<uint64_t>(w) > max_samples / static_cast<uint64_t>(sample_count) ||
            static_cast<uint64_t>(h) > max_samples / (static_cast<uint64_t>(w) * static_cast<uint64_t>(sample_count)))
            throw std::invalid_argument("framebuffer dimensions/samples exceed supported limits");
        const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(sample_count);
        std::vector<Color> next_color(count, Color{});
        std::vector<float> next_depth(count, 1.0f);
        std::vector<Vec3> next_hdr;
        if (hdr_enabled) next_hdr.resize(count);
        color.swap(next_color);
        depth.swap(next_depth);
        if (hdr_enabled) hdr_color.swap(next_hdr); else hdr_color.clear();
        width = w;
        height = h;
        samples = sample_count;
    }

    RASTER_API void enable_hdr(ToneMapper mapper = ToneMapper::ACES, float exposure = 0.0f);
    void disable_hdr();

    void clear(Color c = {20, 24, 40, 255}, float z = 1.0f) {
        if (!std::isfinite(z)) z = 1.0f;
        std::fill(color.begin(), color.end(), c);
        std::fill(depth.begin(), depth.end(), std::clamp(z, 0.0f, 1.0f));
        if (hdr_enabled) {
            const auto to_linear=[](uint8_t channel) {
                const float v=static_cast<float>(channel)/255.0f;
                return v<=0.04045f?v/12.92f:std::pow((v+0.055f)/1.055f,2.4f);
            };
            const Vec3 linear{to_linear(c.r),to_linear(c.g),to_linear(c.b)};
            std::fill(hdr_color.begin(),hdr_color.end(),linear);
        }
    }

    size_t idx(int x, int y, int sample = 0) const {
        assert(in_bounds(x,y) && sample>=0 && sample<samples);
        return (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) *
               static_cast<size_t>(samples) + static_cast<size_t>(sample);
    }

    bool in_bounds(int x, int y) const {
        return x >= 0 && y >= 0 && x < width && y < height;
    }

    bool try_write(int x, int y, float z, Color c, int sample = 0) {
        if (!in_bounds(x, y) || sample < 0 || sample >= samples || !std::isfinite(z) || z < 0.0f || z > 1.0f) return false;
        const size_t i = idx(x, y, sample);
        if (z < depth[i]) {
            depth[i] = z;
            color[i] = c;
            if (hdr_enabled) {
                auto decode=[](uint8_t channel) {
                    const float v=static_cast<float>(channel)/255.0f;
                    return v<=0.04045f?v/12.92f:std::pow((v+0.055f)/1.055f,2.4f);
                };
                hdr_color[i]={decode(c.r),decode(c.g),decode(c.b)};
            }
            return true;
        }
        return false;
    }
};

/** Resolve true multi-sample color by averaging and depth by nearest sample. */
RASTER_API Framebuffer resolve_multisampled(const Framebuffer& source);
/** Box resolve of an integer supersampling grid (source must be single-sampled). */
RASTER_API Framebuffer resolve_supersampled(const Framebuffer& source, int factor);
RASTER_API bool write_png(const Framebuffer& fb, const std::string& path);
RASTER_API uint64_t framebuffer_hash(const Framebuffer& fb);

} // namespace raster
