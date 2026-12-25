#include "raster/texture.hpp"
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace raster {
namespace {

float srgb_to_linear(float c) {
    c = clamp01(c);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float mirror_coord(float u) {
    const float cell = std::floor(u);
    float f = u - cell;
    const auto parity = static_cast<long long>(std::fmod(std::fabs(cell), 2.0f));
    return parity ? 1.0f - f : f;
}

int address_index(int i, int extent, AddressMode mode) {
    if (extent <= 1) return 0;
    if (mode == AddressMode::Clamp) return std::clamp(i, 0, extent - 1);
    if (mode == AddressMode::Repeat) return ((i % extent) + extent) % extent;
    const int period = extent * 2;
    int x = ((i % period) + period) % period;
    return x < extent ? x : period - 1 - x;
}

float address_coord(float u, AddressMode mode) {
    if (mode == AddressMode::Clamp) return clamp01(u);
    if (mode == AddressMode::Repeat) return u - std::floor(u);
    return mirror_coord(u);
}

} // namespace

Texture Texture::from_rgb8(int w, int h, const uint8_t* data, int channels) {
    return from_rgb8_impl(w,h,data,channels,true);
}

Texture Texture::from_rgb8_linear(int w, int h, const uint8_t* data, int channels) {
    return from_rgb8_impl(w,h,data,channels,false);
}

Texture Texture::from_rgb8_impl(int w, int h, const uint8_t* data, int channels, bool decode_srgb) {
    constexpr uint64_t max_texture_pixels=16777216ULL;
    if (w <= 0 || h <= 0 || !data || channels < 1 || channels > 4 ||
        static_cast<uint64_t>(w) > max_texture_pixels ||
        static_cast<uint64_t>(h) > max_texture_pixels/static_cast<uint64_t>(w))
        throw std::invalid_argument("invalid texture dimensions, data pointer or channel count");

    Texture t;
    Level base;
    base.w = w;
    base.h = h;
    base.rgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    if (channels==2||channels==4) base.alpha.resize(base.rgb.size(),1.0f);
    for (size_t i = 0; i < base.rgb.size(); ++i) {
        const uint8_t* p = data + i * static_cast<size_t>(channels);
        const float r = p[0] / 255.0f;
        const float g = (channels >= 3) ? p[1] / 255.0f : r;
        const float b = (channels >= 3) ? p[2] / 255.0f : r;
        base.rgb[i] = decode_srgb ? Vec3{srgb_to_linear(r), srgb_to_linear(g), srgb_to_linear(b)} : Vec3{r,g,b};
        if (!base.alpha.empty()) base.alpha[i]=static_cast<float>(p[channels==2?1:3])/255.0f;
    }
    t.mips.push_back(std::move(base));
    t.build_mipmaps();
    return t;
}

void Texture::build_mipmaps() {
    if (mips.empty()) return;
    const Level& base=mips.front();
    if (base.w <= 0 || base.h <= 0 || base.rgb.size() != static_cast<size_t>(base.w) * static_cast<size_t>(base.h) ||
        (!base.alpha.empty() && base.alpha.size() != base.rgb.size()))
        throw std::invalid_argument("cannot build mipmaps from an invalid base level");
    mips.resize(1); // Rebuilding is idempotent; never append duplicate/stale levels.
    while (mips.back().w > 1 || mips.back().h > 1) {
        const Level& prev = mips.back();
        Level next;
        next.w = std::max(1, (prev.w + 1) / 2);
        next.h = std::max(1, (prev.h + 1) / 2);
        next.rgb.resize(static_cast<size_t>(next.w) * static_cast<size_t>(next.h));
        if (!prev.alpha.empty()) next.alpha.resize(next.rgb.size(),1.0f);
        for (int y = 0; y < next.h; ++y) {
            for (int x = 0; x < next.w; ++x) {
                Vec3 sum{};
                Vec3 premultiplied_sum{};
                float alpha_sum=0.0f;
                int count = 0;
                for (int oy = 0; oy < 2; ++oy) {
                    for (int ox = 0; ox < 2; ++ox) {
                        const int sx = x * 2 + ox;
                        const int sy = y * 2 + oy;
                        if (sx < prev.w && sy < prev.h) {
                            const size_t source_index=static_cast<size_t>(sy) * static_cast<size_t>(prev.w) + static_cast<size_t>(sx);
                            const Vec3 color = prev.rgb[source_index];
                            sum += color;
                            if (!prev.alpha.empty()) {
                                const float alpha = clamp01(prev.alpha[source_index]);
                                alpha_sum += alpha;
                                premultiplied_sum += color * alpha;
                            }
                            ++count;
                        }
                    }
                }
                const size_t destination_index=static_cast<size_t>(y) * static_cast<size_t>(next.w) + static_cast<size_t>(x);
                if (next.alpha.empty()) next.rgb[destination_index] = sum * (1.0f / static_cast<float>(count));
                else {
                    next.alpha[destination_index] = alpha_sum / static_cast<float>(count);
                    next.rgb[destination_index] = alpha_sum > 1.0e-8f ? premultiplied_sum * (1.0f / alpha_sum) : Vec3{};
                }
            }
        }
        mips.push_back(std::move(next));
    }
}

Vec3 Texture::sample_level(float u, float v, int level, TextureFilter filter) const {
    if (mips.empty() || !std::isfinite(u) || !std::isfinite(v)) return {1, 0, 1};
    const Level& L = mips[static_cast<size_t>(std::clamp(level, 0, static_cast<int>(mips.size()) - 1))];
    u = address_coord(u, address_u);
    v = address_coord(v, address_v);

    const float fx = u * static_cast<float>(L.w) - 0.5f;
    const float fy = v * static_cast<float>(L.h) - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);
    auto at = [&](int x, int y) -> Vec3 {
        x = address_index(x, L.w, address_u);
        y = address_index(y, L.h, address_v);
        const size_t index = static_cast<size_t>(y) * static_cast<size_t>(L.w) + static_cast<size_t>(x);
        return L.alpha.empty() ? L.rgb[index] : L.rgb[index] * clamp01(L.alpha[index]);
    };
    if (filter == TextureFilter::Nearest) {
        const int nearest_x = static_cast<int>(std::floor(fx + 0.5f));
        const int nearest_y = static_cast<int>(std::floor(fy + 0.5f));
        const int ax = address_index(nearest_x, L.w, address_u);
        const int ay = address_index(nearest_y, L.h, address_v);
        return L.rgb[static_cast<size_t>(ay) * static_cast<size_t>(L.w) + static_cast<size_t>(ax)];
    }
    const Vec3 c00 = at(x0, y0);
    const Vec3 c10 = at(x0 + 1, y0);
    const Vec3 c01 = at(x0, y0 + 1);
    const Vec3 c11 = at(x0 + 1, y0 + 1);
    Vec3 filtered = lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), ty);
    if (!L.alpha.empty()) {
        const float alpha = sample_alpha_level(u, v, level, TextureFilter::Linear);
        filtered = alpha > 1.0e-8f ? filtered * (1.0f / alpha) : Vec3{};
    }
    return filtered;
}

Vec3 Texture::sample(float u, float v, float lod) const {
    if (mips.empty()) return {1, 0, 1};
    if (!std::isfinite(lod)) lod = 0.0f;
    const float max_lod = static_cast<float>(mips.size() - 1u);
    lod = std::clamp(lod, 0.0f, max_lod);
    if (lod <= 0.0f) return sample_level(u, v, 0, mag_filter);
    if (mip_filter == MipFilter::None) return sample_level(u, v, 0, min_filter);
    if (mip_filter == MipFilter::Nearest) {
        const int selected = static_cast<int>(std::floor(lod + 0.5f));
        return sample_level(u, v, selected, min_filter);
    }
    const int l0 = static_cast<int>(std::floor(lod));
    const int l1 = std::min(l0 + 1, static_cast<int>(mips.size()) - 1);
    const float t = lod - static_cast<float>(l0);
    const Vec3 a = sample_level(u, v, l0, min_filter);
    return l0 == l1 ? a : lerp(a, sample_level(u, v, l1, min_filter), t);
}

Vec3 Texture::sample_grad(float u, float v, Vec2 ddx, Vec2 ddy) const {
    if (mips.empty()) return {1, 0, 1};
    const float w=static_cast<float>(width()),h=static_cast<float>(height());
    const float dx = std::hypot(ddx.x*w,ddx.y*h);
    const float dy = std::hypot(ddy.x*w,ddy.y*h);
    const float rho = std::max({dx, dy, 1.0f});
    return sample(u, v, std::log2(rho));
}

float Texture::sample_alpha_level(float u,float v,int level,TextureFilter filter) const {
    if (mips.empty()||!std::isfinite(u)||!std::isfinite(v)) return 1.0f;
    const Level& L=mips[static_cast<size_t>(std::clamp(level,0,static_cast<int>(mips.size())-1))];
    if (L.alpha.empty()) return 1.0f;
    u=address_coord(u,address_u); v=address_coord(v,address_v);
    const float fx=u*static_cast<float>(L.w)-0.5f,fy=v*static_cast<float>(L.h)-0.5f;
    if (filter == TextureFilter::Nearest) {
        const int x=address_index(static_cast<int>(std::floor(fx+0.5f)),L.w,address_u);
        const int y=address_index(static_cast<int>(std::floor(fy+0.5f)),L.h,address_v);
        return std::clamp(L.alpha[static_cast<size_t>(y)*static_cast<size_t>(L.w)+static_cast<size_t>(x)],0.0f,1.0f);
    }
    const int x0=static_cast<int>(std::floor(fx)),y0=static_cast<int>(std::floor(fy));
    const float tx=fx-static_cast<float>(x0),ty=fy-static_cast<float>(y0);
    auto at=[&](int x,int y) {
        x=address_index(x,L.w,address_u); y=address_index(y,L.h,address_v);
        return L.alpha[static_cast<size_t>(y)*static_cast<size_t>(L.w)+static_cast<size_t>(x)];
    };
    const float a=at(x0,y0),b=at(x0+1,y0),c=at(x0,y0+1),d=at(x0+1,y0+1);
    return std::clamp((a+(b-a)*tx)*(1.0f-ty)+(c+(d-c)*tx)*ty,0.0f,1.0f);
}
float Texture::sample_alpha(float u,float v,float lod) const {
    if (mips.empty()) return 1.0f;
    if (!std::isfinite(lod)) lod=0.0f;
    lod=std::clamp(lod,0.0f,static_cast<float>(mips.size()-1u));
    if (lod<=0.0f) return sample_alpha_level(u,v,0,mag_filter);
    if (mip_filter==MipFilter::None) return sample_alpha_level(u,v,0,min_filter);
    if (mip_filter==MipFilter::Nearest) {
        return sample_alpha_level(u,v,static_cast<int>(std::floor(lod+0.5f)),min_filter);
    }
    const int l0=static_cast<int>(std::floor(lod));
    const int l1=std::min(l0+1,static_cast<int>(mips.size()-1u));
    const float t=lod-static_cast<float>(l0);
    return sample_alpha_level(u,v,l0,min_filter)*(1.0f-t)+sample_alpha_level(u,v,l1,min_filter)*t;
}
float Texture::sample_alpha_grad(float u,float v,Vec2 ddx,Vec2 ddy) const {
    if (mips.empty()) return 1.0f;
    const float w=static_cast<float>(width()),h=static_cast<float>(height());
    const float dx=std::hypot(ddx.x*w,ddx.y*h),dy=std::hypot(ddy.x*w,ddy.y*h);
    return sample_alpha(u,v,std::log2(std::max({dx,dy,1.0f})));
}

bool CubeMap::complete() const {
    const int expected_width=faces[0].width();
    const int expected_height=faces[0].height();
    if (expected_width<=0||expected_height<=0) return false;
    if (expected_width != expected_height) return false;
    const size_t levels=faces[0].mips.size();
    if (levels == 0u) return false;
    int expected_level_size = expected_width;
    for (size_t level = 0; level < levels; ++level) {
        const auto& reference = faces[0].mips[level];
        if (reference.w != expected_level_size || reference.h != expected_level_size ||
            reference.rgb.size() != static_cast<size_t>(reference.w) * static_cast<size_t>(reference.h) ||
            (!reference.alpha.empty() && reference.alpha.size() != reference.rgb.size())) return false;
        expected_level_size = std::max(1, (expected_level_size + 1) / 2);
    }
    for (const Texture& face : faces) {
        if (face.empty() || face.width() != expected_width || face.height() != expected_height || face.mips.size() != levels) return false;
        for (size_t level = 0; level < levels; ++level) {
            const auto& candidate = face.mips[level];
            const auto& reference = faces[0].mips[level];
            if (candidate.w != reference.w || candidate.h != reference.h ||
                candidate.rgb.size() != static_cast<size_t>(candidate.w) * static_cast<size_t>(candidate.h) ||
                (!candidate.alpha.empty() && candidate.alpha.size() != candidate.rgb.size())) return false;
        }
    }
    return true;
}

namespace {
struct CubeCoord { int face; float u; float v; };
CubeCoord cube_direction_to_coord(Vec3 d) {
    const float ax=std::fabs(d.x),ay=std::fabs(d.y),az=std::fabs(d.z);
    int face=0; float sc=0.0f,tc=0.0f,ma=1.0f;
    if (ax>=ay&&ax>=az) { ma=ax; if (d.x>=0.0f) {face=0;sc=-d.z;tc=-d.y;} else {face=1;sc=d.z;tc=-d.y;} }
    else if (ay>=ax&&ay>=az) { ma=ay; if (d.y>=0.0f) {face=2;sc=d.x;tc=d.z;} else {face=3;sc=d.x;tc=-d.z;} }
    else { ma=az; if (d.z>=0.0f) {face=4;sc=d.x;tc=-d.y;} else {face=5;sc=-d.x;tc=-d.y;} }
    return {face,0.5f*(sc/ma+1.0f),0.5f*(tc/ma+1.0f)};
}
Vec3 cube_face_to_direction(int face,float u,float v) {
    const float sc=2.0f*u-1.0f,tc=2.0f*v-1.0f;
    switch(face) {
      case 0:return {1.0f,-tc,-sc}; case 1:return {-1.0f,-tc,sc};
      case 2:return {sc,1.0f,tc}; case 3:return {sc,-1.0f,-tc};
      case 4:return {sc,-tc,1.0f}; default:return {-sc,-tc,-1.0f};
    }
}
Vec3 cube_fetch(const CubeMap& cube,int face,int x,int y,int level) {
    const auto& source=cube.faces[static_cast<size_t>(face)].mips[static_cast<size_t>(level)];
    if (x>=0&&y>=0&&x<source.w&&y<source.h)
        return source.rgb[static_cast<size_t>(y)*static_cast<size_t>(source.w)+static_cast<size_t>(x)];
    const Vec3 direction=cube_face_to_direction(face,(static_cast<float>(x)+0.5f)/static_cast<float>(source.w),
                                                   (static_cast<float>(y)+0.5f)/static_cast<float>(source.h));
    const CubeCoord mapped=cube_direction_to_coord(direction);
    const auto& target=cube.faces[static_cast<size_t>(mapped.face)].mips[static_cast<size_t>(level)];
    const int tx=std::clamp(static_cast<int>(std::floor(mapped.u*static_cast<float>(target.w))),0,target.w-1);
    const int ty=std::clamp(static_cast<int>(std::floor(mapped.v*static_cast<float>(target.h))),0,target.h-1);
    return target.rgb[static_cast<size_t>(ty)*static_cast<size_t>(target.w)+static_cast<size_t>(tx)];
}
Vec3 cube_sample_level(const CubeMap& cube,Vec3 direction,int level) {
    const CubeCoord c=cube_direction_to_coord(direction);
    const auto& face=cube.faces[static_cast<size_t>(c.face)].mips[static_cast<size_t>(level)];
    const float fx=c.u*static_cast<float>(face.w)-0.5f,fy=c.v*static_cast<float>(face.h)-0.5f;
    const int x0=static_cast<int>(std::floor(fx)),y0=static_cast<int>(std::floor(fy));
    const float tx=fx-static_cast<float>(x0),ty=fy-static_cast<float>(y0);
    const Vec3 a=cube_fetch(cube,c.face,x0,y0,level),b=cube_fetch(cube,c.face,x0+1,y0,level);
    const Vec3 d=cube_fetch(cube,c.face,x0,y0+1,level),e=cube_fetch(cube,c.face,x0+1,y0+1,level);
    return lerp(lerp(a,b,tx),lerp(d,e,tx),ty);
}
}


namespace {
float radical_inverse_vdc(uint32_t bits) {
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xaaaaaaaau) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xccccccccu) >> 2u);
    bits = ((bits & 0x0f0f0f0fu) << 4u) | ((bits & 0xf0f0f0f0u) >> 4u);
    bits = ((bits & 0x00ff00ffu) << 8u) | ((bits & 0xff00ff00u) >> 8u);
    return static_cast<float>(bits) * 2.3283064365386963e-10f;
}
Vec3 local_to_world(Vec3 local, Vec3 normal) {
    const Vec3 helper = std::fabs(normal.z) < 0.999f ? Vec3{0.0f,0.0f,1.0f} : Vec3{0.0f,1.0f,0.0f};
    const Vec3 tangent = normalize(cross(helper, normal));
    const Vec3 bitangent = cross(normal, tangent);
    return normalize(tangent * local.x + bitangent * local.y + normal * local.z);
}
void validate_ibl_options(const CubeMap& environment, int face_size, unsigned sample_count) {
    if (!environment.complete()) throw std::invalid_argument("IBL precomputation requires a complete cubemap");
    if (face_size < 1 || face_size > 512) throw std::invalid_argument("IBL output face size must be in [1,512]");
    if (sample_count < 16u || sample_count > 4096u)
        throw std::invalid_argument("IBL sample count must be in [16,4096]");
}
}

CubeMap make_diffuse_irradiance_cubemap(const CubeMap& environment, int face_size, unsigned sample_count) {
    validate_ibl_options(environment, face_size, sample_count);
    CubeMap output;
    for (int face = 0; face < 6; ++face) {
        Texture::Level level;
        level.w = face_size; level.h = face_size;
        level.rgb.resize(static_cast<size_t>(face_size) * static_cast<size_t>(face_size));
        for (int y = 0; y < face_size; ++y) for (int x = 0; x < face_size; ++x) {
            const Vec3 normal = cube_face_to_direction(face,
                (static_cast<float>(x) + 0.5f) / static_cast<float>(face_size),
                (static_cast<float>(y) + 0.5f) / static_cast<float>(face_size));
            Vec3 sum{};
            for (unsigned i = 0; i < sample_count; ++i) {
                const float xi1 = (static_cast<float>(i) + 0.5f) / static_cast<float>(sample_count);
                const float xi2 = radical_inverse_vdc(i);
                const float phi = 2.0f * kPi * xi1;
                const float radius = std::sqrt(xi2);
                const Vec3 local{radius * std::cos(phi), radius * std::sin(phi), std::sqrt(std::max(0.0f, 1.0f - xi2))};
                sum += environment.sample(local_to_world(local, normal), 0.0f);
            }
            level.rgb[static_cast<size_t>(y) * static_cast<size_t>(face_size) + static_cast<size_t>(x)] =
                sum * (1.0f / static_cast<float>(sample_count));
        }
        output.faces[static_cast<size_t>(face)].mips.push_back(std::move(level));
    }
    return output;
}

CubeMap make_ggx_prefiltered_cubemap(const CubeMap& environment, int face_size, unsigned sample_count) {
    validate_ibl_options(environment, face_size, sample_count);
    CubeMap output;
    for (int face = 0; face < 6; ++face) {
        int mip_size = face_size;
        unsigned mip_index = 0u;
        for (;;) {
            Texture::Level level;
            level.w = mip_size; level.h = mip_size;
            level.rgb.resize(static_cast<size_t>(mip_size) * static_cast<size_t>(mip_size));
            const unsigned max_mips = 1u + static_cast<unsigned>(std::ceil(std::log2(static_cast<float>(face_size))));
            const float roughness = max_mips <= 1u ? 0.0f :
                std::max(0.045f, static_cast<float>(mip_index) / static_cast<float>(max_mips - 1u));
            const float alpha = roughness * roughness;
            const float alpha2 = alpha * alpha;
            for (int y = 0; y < mip_size; ++y) for (int x = 0; x < mip_size; ++x) {
                const Vec3 normal = cube_face_to_direction(face,
                    (static_cast<float>(x) + 0.5f) / static_cast<float>(mip_size),
                    (static_cast<float>(y) + 0.5f) / static_cast<float>(mip_size));
                const Vec3 view = normal;
                Vec3 sum{}; float weight_sum = 0.0f;
                for (unsigned i = 0; i < sample_count; ++i) {
                    const float xi1 = (static_cast<float>(i) + 0.5f) / static_cast<float>(sample_count);
                    const float xi2 = radical_inverse_vdc(i);
                    const float phi = 2.0f * kPi * xi1;
                    const float cos_theta = std::sqrt((1.0f - xi2) / std::max(1.0e-7f, 1.0f + (alpha2 - 1.0f) * xi2));
                    const float sin_theta = std::sqrt(std::max(0.0f, 1.0f - cos_theta * cos_theta));
                    const Vec3 half_vector = local_to_world({std::cos(phi) * sin_theta, std::sin(phi) * sin_theta, cos_theta}, normal);
                    const Vec3 light = normalize(half_vector * (2.0f * dot(view, half_vector)) - view);
                    const float ndotl = std::max(dot(normal, light), 0.0f);
                    if (ndotl > 0.0f) { sum += environment.sample(light, 0.0f) * ndotl; weight_sum += ndotl; }
                }
                level.rgb[static_cast<size_t>(y) * static_cast<size_t>(mip_size) + static_cast<size_t>(x)] =
                    weight_sum > 1.0e-7f ? sum * (1.0f / weight_sum) : environment.sample(normal, 0.0f);
            }
            output.faces[static_cast<size_t>(face)].mips.push_back(std::move(level));
            if (mip_size == 1) break;
            mip_size = std::max(1, (mip_size + 1) / 2);
            ++mip_index;
        }
    }
    return output;
}

Texture make_brdf_integration_lut(int size, unsigned sample_count) {
    if (size < 4 || size > 512 || sample_count < 16u || sample_count > 4096u)
        throw std::invalid_argument("BRDF LUT size/sample count is outside supported bounds");
    auto geometry_schlick = [](float ndot, float roughness) {
        const float k = (roughness * roughness) * 0.5f;
        return ndot / std::max(1.0e-6f, ndot * (1.0f - k) + k);
    };
    Texture output;
    Texture::Level level;
    level.w = size; level.h = size;
    level.rgb.resize(static_cast<size_t>(size) * static_cast<size_t>(size));
    for (int y = 0; y < size; ++y) {
        const float roughness = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
        const float alpha = roughness * roughness;
        const float alpha2 = alpha * alpha;
        for (int x = 0; x < size; ++x) {
            const float ndotv = std::max(1.0e-4f, (static_cast<float>(x) + 0.5f) / static_cast<float>(size));
            const Vec3 view{std::sqrt(std::max(0.0f, 1.0f - ndotv * ndotv)), 0, ndotv};
            float scale = 0.0f, bias = 0.0f;
            for (unsigned i = 0; i < sample_count; ++i) {
                const float xi1 = (static_cast<float>(i) + 0.5f) / static_cast<float>(sample_count);
                const float xi2 = radical_inverse_vdc(i);
                const float phi = 2.0f * kPi * xi1;
                const float cos_theta = std::sqrt((1.0f - xi2) / std::max(1.0e-7f, 1.0f + (alpha2 - 1.0f) * xi2));
                const float sin_theta = std::sqrt(std::max(0.0f, 1.0f - cos_theta * cos_theta));
                const Vec3 half_vector{std::cos(phi) * sin_theta, std::sin(phi) * sin_theta, cos_theta};
                const Vec3 light = normalize(half_vector * (2.0f * dot(view, half_vector)) - view);
                const float ndotl = std::max(light.z, 0.0f);
                const float ndoth = std::max(half_vector.z, 0.0f);
                const float vdoth = std::max(dot(view, half_vector), 0.0f);
                if (ndotl <= 0.0f || ndoth <= 0.0f || vdoth <= 0.0f) continue;
                const float geometry = geometry_schlick(ndotv, roughness) * geometry_schlick(ndotl, roughness);
                const float visibility = geometry * vdoth / std::max(1.0e-6f, ndoth * ndotv);
                const float fresnel = std::pow(1.0f - vdoth, 5.0f);
                scale += (1.0f - fresnel) * visibility;
                bias += fresnel * visibility;
            }
            const float inverse_samples = 1.0f / static_cast<float>(sample_count);
            level.rgb[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)] =
                {std::clamp(scale * inverse_samples, 0.0f, 1.0f),
                 std::clamp(bias * inverse_samples, 0.0f, 1.0f), 0.0f};
        }
    }
    output.mips.push_back(std::move(level));
    return output;
}

void CubeMap::build_mipmaps_seamless() {
    if (faces[0].empty()) throw std::invalid_argument("cubemap requires six non-empty base faces");
    const int width=faces[0].width(),height=faces[0].height();
    if (width!=height) throw std::invalid_argument("cubemap faces must be square");
    for (const Texture& face:faces) {
        if (face.empty()||face.width()!=width||face.height()!=height||face.mips.front().rgb.size()!=static_cast<size_t>(width)*static_cast<size_t>(height))
            throw std::invalid_argument("cubemap faces must have matching valid base levels");
    }
    for (Texture& face:faces) face.mips.resize(1u);
    while (faces[0].mips.back().w>1||faces[0].mips.back().h>1) {
        const int previous_size=faces[0].mips.back().w;
        const int next_size=std::max(1,(previous_size+1)/2);
        std::array<Texture::Level,6> next;
        for (auto& level:next) { level.w=next_size;level.h=next_size;level.rgb.resize(static_cast<size_t>(next_size)*static_cast<size_t>(next_size)); }
        // Temporarily append levels after all six faces are fully prepared; sampling reads previous level.
        for (int face=0;face<6;++face) {
            for (int y=0;y<next_size;++y) for (int x=0;x<next_size;++x) {
                Vec3 sum{}; float count=0.0f;
                for (int oy=0;oy<2;++oy) for (int ox=0;ox<2;++ox) {
                    sum+=cube_fetch(*this,face,x*2+ox,y*2+oy,static_cast<int>(faces[0].mips.size()-1u));
                    count+=1.0f;
                }
                next[static_cast<size_t>(face)].rgb[static_cast<size_t>(y)*static_cast<size_t>(next_size)+static_cast<size_t>(x)]=sum*(1.0f/count);
            }
        }
        for (int face=0;face<6;++face) faces[static_cast<size_t>(face)].mips.push_back(std::move(next[static_cast<size_t>(face)]));
    }
}

Vec3 CubeMap::sample(Vec3 d,float lod) const {
    if (!complete()||!finite(d)||dot(d,d)<=kEpsilon*kEpsilon) return {0,0,0};
    if (!std::isfinite(lod)) lod=0.0f;
    lod=std::clamp(lod,0.0f,static_cast<float>(faces[0].mips.size()-1u));
    const int l0=static_cast<int>(std::floor(lod));
    const int l1=std::min(l0+1,static_cast<int>(faces[0].mips.size()-1u));
    const float t=lod-static_cast<float>(l0);
    const Vec3 a=cube_sample_level(*this,d,l0);
    return l0==l1?a:lerp(a,cube_sample_level(*this,d,l1),t);
}

bool load_image_texture_from_memory(const uint8_t* bytes,size_t size,Texture& out,TextureColorSpace color_space) {
    constexpr size_t max_image_bytes=64u*1024u*1024u;
    if (!bytes||size==0u||size>max_image_bytes||size>static_cast<size_t>(std::numeric_limits<int>::max())) return false;
    int width=0,height=0,channels=0;
    stbi_uc* decoded=stbi_load_from_memory(bytes,static_cast<int>(size),&width,&height,&channels,0);
    if (!decoded) return false;
    try {
        Texture loaded=color_space==TextureColorSpace::SRGB
            ?Texture::from_rgb8(width,height,decoded,channels)
            :Texture::from_rgb8_linear(width,height,decoded,channels);
        stbi_image_free(decoded); out=std::move(loaded); return true;
    } catch (...) { stbi_image_free(decoded); return false; }
}

bool load_png_texture(const std::string& path, Texture& out, TextureColorSpace color_space) {
    if (path.empty()) return false;
    int info_w=0,info_h=0,info_channels=0;
    constexpr uint64_t max_texture_pixels=16777216ULL;
    if (!stbi_info(path.c_str(),&info_w,&info_h,&info_channels)||info_w<=0||info_h<=0||
        static_cast<uint64_t>(info_w)>max_texture_pixels||
        static_cast<uint64_t>(info_h)>max_texture_pixels/static_cast<uint64_t>(info_w)) return false;
    int w = 0, h = 0, n = 0;
    stbi_uc* data = stbi_load(path.c_str(), &w, &h, &n, 0);
    if (!data) return false;
    try {
        Texture loaded = color_space==TextureColorSpace::SRGB ? Texture::from_rgb8(w,h,data,n) : Texture::from_rgb8_linear(w,h,data,n);
        stbi_image_free(data);
        out = std::move(loaded);
        return true;
    } catch (...) {
        stbi_image_free(data);
        return false;
    }
}

} // namespace raster
