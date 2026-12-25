#include "raster/pipeline.hpp"
#include "raster/mesh.hpp"
#include "raster/texture.hpp"
#include "raster/framebuffer.hpp"
#include <cmath>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>
#include <vector>
#include <system_error>

namespace fs = std::filesystem;

static bool parse_int_arg(const char* text, int& value) {
    if (!text || !*text) return false;
    const char* end=text;
    while (*end) ++end;
    const auto result=std::from_chars(text,end,value);
    return result.ec==std::errc{}&&result.ptr==end;
}

static std::string find_asset(const std::string& name,const char* executable_path) {
    std::vector<fs::path> candidates={"assets","../assets","../../assets","05-02-soft-raster/assets"};
    if (executable_path&&*executable_path) {
        std::error_code ec;
        const fs::path executable=fs::absolute(fs::path(executable_path),ec);
        if (!ec) {
            const fs::path bin_dir=executable.parent_path();
            candidates.push_back(bin_dir/"../assets");
            candidates.push_back(bin_dir/"../../assets");
            candidates.push_back(bin_dir/"../share/soft_raster/assets");
            candidates.push_back(bin_dir/"../../share/soft_raster/assets");
        }
    }
    for (const fs::path& candidate:candidates) {
        const fs::path asset=candidate/name;
        if (fs::exists(asset)) return asset.lexically_normal().string();
    }
    return (fs::path("assets")/name).string();
}

int main(int argc, char** argv) {
    if (argc == 2 && (std::strcmp(argv[1], "--help") == 0 || std::strcmp(argv[1], "-h") == 0)) {
        std::puts("Usage: soft_raster [output.png [width height [ssaa(1..4)]]]");
        std::puts("Defaults: output/cube.png, 640x480, SSAA 1x.");
        return 0;
    }
    int W = 640, H = 480;
    std::string out_path = "output/cube.png";
    if (argc!=1&&argc!=2&&argc!=4&&argc!=5) {
        std::fprintf(stderr, "Usage: soft_raster [output.png [width height [ssaa(1..4)]]]\n");
        return 2;
    }
    if (argc >= 2) out_path = argv[1];
    if (argc >= 4) {
        if (!parse_int_arg(argv[2],W)||!parse_int_arg(argv[3],H)) {
            std::fprintf(stderr, "Width and height must be integers.\n");
            return 2;
        }
    }

    int samples=1;
    if (argc>=5&&!parse_int_arg(argv[4],samples)) {
        std::fprintf(stderr, "SSAA factor must be an integer from 1 to 4.\n");
        return 2;
    }
    if (W <= 0 || H <= 0 || W > 4096 || H > 4096 || samples < 1 || samples > 4 || static_cast<uint64_t>(W) * H * samples * samples > 67108864ULL) {
        std::fprintf(stderr, "Usage: soft_raster output.png width(1..4096) height(1..4096) ssaa(1..4), max 64M samples\n"); return 2;
    }
    try {
        if (!fs::path(out_path).parent_path().empty()) fs::create_directories(fs::path(out_path).parent_path());
    } catch (const fs::filesystem_error& e) {
        std::fprintf(stderr, "Cannot create output directory: %s\n", e.what());
        return 1;
    }

    raster::Mesh mesh;
    std::string obj = find_asset("cube.obj",argv[0]);
    if (!raster::load_obj(obj, mesh)) {
        std::fprintf(stderr, "OBJ load failed (%s), using procedural cube\n", obj.c_str());
        mesh = raster::make_cube();
    }

    raster::Texture tex;
    std::string png = find_asset("checker.png",argv[0]);
    if (!raster::load_png_texture(png, tex)) {
        std::fprintf(stderr, "Texture load failed (%s), generating checker\n", png.c_str());
        const int tw = 64, th = 64;
        std::vector<uint8_t> rgba(tw * th * 3);
        for (int y = 0; y < th; ++y)
            for (int x = 0; x < tw; ++x) {
                bool c = ((x / 8) ^ (y / 8)) & 1;
                uint8_t r = c ? 220 : 40, g = c ? 80 : 140, b = c ? 40 : 200;
                size_t i = (y * tw + x) * 3;
                rgba[i] = r; rgba[i + 1] = g; rgba[i + 2] = b;
            }
        tex = raster::Texture::from_rgb8(tw, th, rgba.data(), 3);
    }

    raster::ShaderUniforms u;
    u.model = raster::rotate_y(0.55f) * raster::rotate_x(0.35f);
    u.view = raster::look_at({1.8f, 1.4f, 2.4f}, {0, 0, 0}, {0, 1, 0});
    u.proj = raster::perspective(50.f * 3.14159265f / 180.f, float(W) / float(H), 0.1f, 100.f);
    u.mvp = u.proj * u.view * u.model;
    u.texture = &tex;
    u.light_dir = raster::normalize({0.5f, 1.0f, 0.35f});

    raster::Pipeline pipe;
    pipe.config.backface_cull = true;
    pipe.config.depth_test = true;
    pipe.vs = raster::make_default_vs(u);
    pipe.fs = raster::make_textured_fs(u);

    raster::Framebuffer fb(W * samples, H * samples);
    fb.clear({18, 22, 38, 255});
    pipe.draw_mesh(mesh, fb);

    if (samples > 1) fb = raster::resolve_supersampled(fb, samples);
    if (!raster::write_png(fb, out_path)) {
        std::fprintf(stderr, "Failed to write %s\n", out_path.c_str());
        return 1;
    }
    uint64_t h = raster::framebuffer_hash(fb);
    std::printf("Wrote %s (%dx%d) hash=0x%016llx\n", out_path.c_str(), W, H,
                static_cast<unsigned long long>(h));
    return 0;
}
