#include "raster/framebuffer.hpp"
#include "stb_image_write.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace raster {
namespace {

float srgb_to_linear_u8(uint8_t c) {
    const float v=static_cast<float>(c)/255.0f;
    return v<=0.04045f?v/12.92f:std::pow((v+0.055f)/1.055f,2.4f);
}

uint8_t linear_to_srgb_u8(float v) {
    v=clamp01(std::isfinite(v)?v:0.0f);
    const float s=v<=0.0031308f?12.92f*v:1.055f*std::pow(v,1.0f/2.4f)-0.055f;
    return static_cast<uint8_t>(clamp01(s)*255.0f+0.5f);
}

float tone_map_channel(float value,ToneMapper mapper,float exposure_ev) {
    value=std::max(0.0f,std::isfinite(value)?value:0.0f);
    const float exposure=std::exp2(std::clamp(std::isfinite(exposure_ev)?exposure_ev:0.0f,-20.0f,20.0f));
    value*=exposure;
    switch (mapper) {
        case ToneMapper::LinearClamp: return clamp01(value);
        case ToneMapper::Reinhard: return value/(1.0f+value);
        case ToneMapper::ACES: {
            const float numerator=value*(2.51f*value+0.03f);
            const float denominator=value*(2.43f*value+0.59f)+0.14f;
            return clamp01(numerator/std::max(denominator,1.0e-6f));
        }
    }
    return clamp01(value);
}

uint8_t encode_hdr_channel(float value,ToneMapper mapper,float exposure_ev) {
    const float mapped=tone_map_channel(value,mapper,exposure_ev);
    const float srgb=mapped<=0.0031308f?12.92f*mapped:1.055f*std::pow(mapped,1.0f/2.4f)-0.055f;
    return static_cast<uint8_t>(clamp01(srgb)*255.0f+0.5f);
}

bool has_valid_storage(const Framebuffer& fb) {
    if (fb.width<=0||fb.height<=0||
        (fb.samples!=1&&fb.samples!=2&&fb.samples!=4&&fb.samples!=8)) return false;
    const uint64_t pixels=static_cast<uint64_t>(fb.width)*static_cast<uint64_t>(fb.height);
    const uint64_t max_size=static_cast<uint64_t>(std::numeric_limits<size_t>::max());
    if (pixels>max_size/static_cast<uint64_t>(fb.samples)) return false;
    const size_t expected=static_cast<size_t>(pixels*static_cast<uint64_t>(fb.samples));
    return fb.color.size()==expected&&fb.depth.size()==expected&&(!fb.hdr_enabled||fb.hdr_color.size()==expected);
}

Framebuffer resolve_impl(const Framebuffer& source, int width, int height, int grid_x, int grid_y) {
    Framebuffer out(width, height);
    if (source.hdr_enabled) out.enable_hdr(source.tone_mapper,source.exposure_ev);
    const int total = grid_x * grid_y * source.samples;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double r=0.0, g=0.0, b=0.0;
            uint64_t a=0;
            float z=1.0f;
            Vec3 hdr_sum{};
            for (int gy=0; gy<grid_y; ++gy) {
                for (int gx=0; gx<grid_x; ++gx) {
                    const int sx=x*grid_x+gx, sy=y*grid_y+gy;
                    for (int sample=0; sample<source.samples; ++sample) {
                        const size_t i=source.idx(sx,sy,sample);
                        const Color c=source.color[i];
                        if (source.hdr_enabled) hdr_sum+=source.hdr_color[i];
                        // Colors are stored as sRGB bytes. Average in linear
                        // light, then encode once, otherwise MSAA/SSAA edges
                        // become systematically too dark.
                        r+=srgb_to_linear_u8(c.r);
                        g+=srgb_to_linear_u8(c.g);
                        b+=srgb_to_linear_u8(c.b);
                        a+=c.a;
                        z=std::min(z,source.depth[i]);
                    }
                }
            }
            const double n=static_cast<double>(total);
            out.color[out.idx(x,y)]={linear_to_srgb_u8(static_cast<float>(r/n)),
                                     linear_to_srgb_u8(static_cast<float>(g/n)),
                                     linear_to_srgb_u8(static_cast<float>(b/n)),
                                     static_cast<uint8_t>((a+static_cast<uint64_t>(total/2))/static_cast<uint64_t>(total))};
            out.depth[out.idx(x,y)]=z;
            if (source.hdr_enabled) out.hdr_color[out.idx(x,y)]=hdr_sum/static_cast<float>(total);
        }
    }
    return out;
}

} // namespace

void Framebuffer::enable_hdr(ToneMapper mapper,float exposure) {
    if (width<=0||height<=0||color.size()!=static_cast<size_t>(width)*static_cast<size_t>(height)*static_cast<size_t>(samples))
        throw std::invalid_argument("HDR requires an allocated framebuffer");
    if (!std::isfinite(exposure)||exposure < -20.0f||exposure > 20.0f)
        throw std::invalid_argument("HDR exposure must be finite and in [-20,20] EV");
    std::vector<Vec3> next(color.size());
    for (size_t i=0;i<color.size();++i)
        next[i]={srgb_to_linear_u8(color[i].r),srgb_to_linear_u8(color[i].g),srgb_to_linear_u8(color[i].b)};
    hdr_color.swap(next);
    hdr_enabled=true;
    tone_mapper=mapper;
    exposure_ev=exposure;
}

void Framebuffer::disable_hdr() {
    hdr_color.clear();
    hdr_color.shrink_to_fit();
    hdr_enabled=false;
}

Framebuffer resolve_multisampled(const Framebuffer& source) {
    if (!has_valid_storage(source))
        throw std::invalid_argument("cannot resolve an empty framebuffer");
    if (source.samples == 1) return source;
    return resolve_impl(source, source.width, source.height, 1, 1);
}

Framebuffer resolve_supersampled(const Framebuffer& source, int factor) {
    if (factor < 1 || factor > 8 || source.width <= 0 || source.height <= 0 || source.samples != 1 ||
        source.width % factor != 0 || source.height % factor != 0 || !has_valid_storage(source))
        throw std::invalid_argument("SSAA factor must be 1..8, divide dimensions and use a single-sample source");
    if (factor == 1) return source;
    return resolve_impl(source, source.width / factor, source.height / factor, factor, factor);
}

bool write_png(const Framebuffer& fb, const std::string& path) {
    if (!has_valid_storage(fb)||path.empty()) return false;
    Framebuffer resolved;
    const Framebuffer* src=&fb;
    try {
        if (fb.samples > 1) { resolved=resolve_multisampled(fb); src=&resolved; }
    } catch (...) { return false; }
    const size_t pixels=static_cast<size_t>(src->width)*static_cast<size_t>(src->height);
    if (pixels > std::numeric_limits<size_t>::max()/4) return false;
    std::vector<uint8_t> rgba(pixels*4);
    for (size_t i=0; i<pixels; ++i) {
        if (src->hdr_enabled) {
            const Vec3 hdr=src->hdr_color[i];
            rgba[i*4+0]=encode_hdr_channel(hdr.x,src->tone_mapper,src->exposure_ev);
            rgba[i*4+1]=encode_hdr_channel(hdr.y,src->tone_mapper,src->exposure_ev);
            rgba[i*4+2]=encode_hdr_channel(hdr.z,src->tone_mapper,src->exposure_ev);
        } else {
            rgba[i*4+0]=src->color[i].r; rgba[i*4+1]=src->color[i].g;
            rgba[i*4+2]=src->color[i].b;
        }
        rgba[i*4+3]=src->color[i].a;
    }
    return stbi_write_png(path.c_str(), src->width, src->height, 4, rgba.data(), src->width*4) != 0;
}

uint64_t framebuffer_hash(const Framebuffer& fb) {
    uint64_t h=14695981039346656037ull;
    auto mix=[&](uint8_t b){ h^=b; h*=1099511628211ull; };
    for (const Color& c : fb.color) { mix(c.r); mix(c.g); mix(c.b); mix(c.a); }
    if (fb.hdr_enabled) {
        for (const Vec3 value:fb.hdr_color) {
            for (float channel:{value.x,value.y,value.z}) {
                uint32_t bits=0;
                const float safe=std::isfinite(channel)?channel:0.0f;
                std::memcpy(&bits,&safe,sizeof(bits));
                mix(static_cast<uint8_t>(bits&0xffu)); mix(static_cast<uint8_t>((bits>>8u)&0xffu));
                mix(static_cast<uint8_t>((bits>>16u)&0xffu)); mix(static_cast<uint8_t>((bits>>24u)&0xffu));
            }
        }
        mix(static_cast<uint8_t>(fb.tone_mapper));
        uint32_t exposure_bits=0; std::memcpy(&exposure_bits,&fb.exposure_ev,sizeof(exposure_bits));
        for (int shift=0;shift<32;shift+=8) mix(static_cast<uint8_t>((exposure_bits>>shift)&0xffu));
    }
    for (float z : fb.depth) {
        const float safe=std::isfinite(z)?std::clamp(z,0.0f,1.0f):1.0f;
        const uint32_t q=static_cast<uint32_t>(safe*16777215.0f+0.5f);
        mix(static_cast<uint8_t>(q&0xff)); mix(static_cast<uint8_t>((q>>8)&0xff));
        mix(static_cast<uint8_t>((q>>16)&0xff));
    }
    for (int v : {fb.width,fb.height,fb.samples}) {
        const uint32_t u=static_cast<uint32_t>(v);
        for (int shift=0; shift<32; shift+=8) mix(static_cast<uint8_t>((u>>shift)&0xff));
    }
    return h;
}

} // namespace raster
