#pragma once

#include "raster/export.hpp"

#include "math.hpp"
#include <vector>

namespace raster {

/** CPU depth texture for directional/spot-light shadow mapping. */
struct RASTER_API ShadowMap {
    int width = 0;
    int height = 0;
    std::vector<float> depth;

    ShadowMap() = default;
    ShadowMap(int w, int h);
    void clear(float value = 1.0f);
    float sample_depth(int x, int y) const;
    /** 3x3 (or configurable square) percentage-closer filtering. */
    float visibility(Vec4 light_clip, float bias = 0.0015f, int pcf_radius = 1) const;
};

} // namespace raster
