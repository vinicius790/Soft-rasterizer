#include "raster/shadow.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace raster {

ShadowMap::ShadowMap(int w, int h) {
    constexpr uint64_t max_pixels=67108864ULL;
    if (w <= 0 || h <= 0 || static_cast<uint64_t>(w) > max_pixels ||
        static_cast<uint64_t>(h) > max_pixels/static_cast<uint64_t>(w))
        throw std::invalid_argument("invalid shadow-map dimensions");
    width=w; height=h;
    depth.resize(static_cast<size_t>(w)*static_cast<size_t>(h),1.0f);
}

void ShadowMap::clear(float value) {
    value=std::isfinite(value)?std::clamp(value,0.0f,1.0f):1.0f;
    std::fill(depth.begin(),depth.end(),value);
}

float ShadowMap::sample_depth(int x,int y) const {
    if (x<0 || y<0 || x>=width || y>=height || depth.empty()) return 1.0f;
    const size_t index=static_cast<size_t>(y)*static_cast<size_t>(width)+static_cast<size_t>(x);
    return index<depth.size()?depth[index]:1.0f;
}

float ShadowMap::visibility(Vec4 light_clip,float bias,int pcf_radius) const {
    if (width<=0 || height<=0 || depth.size()!=static_cast<size_t>(width)*static_cast<size_t>(height) ||
        !finite(light_clip) || light_clip.w<=kEpsilon) return 1.0f;
    const float inv_w=1.0f/light_clip.w;
    const float nx=light_clip.x*inv_w, ny=light_clip.y*inv_w, nz=light_clip.z*inv_w;
    if (nx < -1.0f || nx > 1.0f || ny < -1.0f || ny > 1.0f || nz < -1.0f || nz > 1.0f) return 1.0f;
    const float u=nx*0.5f+0.5f;
    const float v=1.0f-(ny*0.5f+0.5f);
    const int px=std::clamp(static_cast<int>(u*static_cast<float>(width)),0,width-1);
    const int py=std::clamp(static_cast<int>(v*static_cast<float>(height)),0,height-1);
    const float current=nz*0.5f+0.5f;
    bias=std::isfinite(bias)?std::max(0.0f,bias):0.0015f;
    pcf_radius=std::clamp(pcf_radius,0,4);
    float visible=0.0f;
    int taps=0;
    for (int oy=-pcf_radius;oy<=pcf_radius;++oy) {
        for (int ox=-pcf_radius;ox<=pcf_radius;++ox) {
            const float stored=sample_depth(px+ox,py+oy);
            visible += (current-bias <= stored) ? 1.0f : 0.0f;
            ++taps;
        }
    }
    return visible/static_cast<float>(taps);
}

} // namespace raster
