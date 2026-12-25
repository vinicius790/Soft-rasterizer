#include "raster/scene.hpp"
#include "raster/framebuffer.hpp"
#include <filesystem>
#include <system_error>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace fs=std::filesystem;

static fs::path find_asset_root(const char* executable_path) {
    std::vector<fs::path> candidates={"assets","../assets","../../assets"};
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
    for (const fs::path& candidate:candidates)
        if (fs::exists(candidate/"materials"/"rust_metal"/"base_color_srgb.png"))
            return candidate.lexically_normal();
    return "assets";
}

int main(int argc,char** argv) {
    const std::string output=argc>1?argv[1]:"output/pbr-material-grid.png";
    const int width=argc>2?std::atoi(argv[2]):960;
    const int height=argc>3?std::atoi(argv[3]):720;
    if (width<64||height<64||width>4096||height>4096) {
        std::fprintf(stderr,"Usage: soft_raster_pbr_demo [output.png [width(64..4096) height(64..4096)]]\n"); return 2;
    }
    try {
        const fs::path asset_root=find_asset_root(argv[0]);
        raster::CubeMap environment;
        constexpr int env_size=64;
        const auto env_direction=[](size_t face,float sc,float tc) {
            switch (face) {
                case 0: return raster::normalize(raster::Vec3{1.0f,-tc,-sc});
                case 1: return raster::normalize(raster::Vec3{-1.0f,-tc,sc});
                case 2: return raster::normalize(raster::Vec3{sc,1.0f,tc});
                case 3: return raster::normalize(raster::Vec3{sc,-1.0f,-tc});
                case 4: return raster::normalize(raster::Vec3{sc,-tc,1.0f});
                default:return raster::normalize(raster::Vec3{-sc,-tc,-1.0f});
            }
        };
        const raster::Vec3 sun_dir=raster::normalize(raster::Vec3{-0.45f,0.62f,0.64f});
        for (size_t face=0;face<6u;++face) {
            std::vector<uint8_t> pixels(static_cast<size_t>(env_size)*static_cast<size_t>(env_size)*3u);
            for (int y=0;y<env_size;++y) for (int x=0;x<env_size;++x) {
                const float sc=2.0f*(static_cast<float>(x)+0.5f)/static_cast<float>(env_size)-1.0f;
                const float tc=2.0f*(static_cast<float>(y)+0.5f)/static_cast<float>(env_size)-1.0f;
                const raster::Vec3 dir=env_direction(face,sc,tc);
                const float sky=raster::clamp01(dir.y*0.5f+0.5f);
                const raster::Vec3 horizon{0.13f,0.16f,0.22f};
                const raster::Vec3 zenith{0.025f,0.065f,0.15f};
                const raster::Vec3 ground{0.018f,0.014f,0.012f};
                raster::Vec3 color=dir.y>=0.0f?raster::lerp(horizon,zenith,sky):raster::lerp(ground,horizon,sky);
                const float sun=std::pow(std::max(0.0f,raster::dot(dir,sun_dir)),96.0f)*3.0f;
                color+=raster::Vec3{1.0f,0.62f,0.30f}*sun;
                const size_t index=(static_cast<size_t>(y)*static_cast<size_t>(env_size)+static_cast<size_t>(x))*3u;
                pixels[index+0u]=static_cast<uint8_t>(raster::clamp01(color.x)*255.0f+0.5f);
                pixels[index+1u]=static_cast<uint8_t>(raster::clamp01(color.y)*255.0f+0.5f);
                pixels[index+2u]=static_cast<uint8_t>(raster::clamp01(color.z)*255.0f+0.5f);
            }
            environment.faces[face]=raster::Texture::from_rgb8_linear(env_size,env_size,pixels.data(),3);
            environment.faces[face].address_u=raster::AddressMode::Clamp;
            environment.faces[face].address_v=raster::AddressMode::Clamp;
        }
        raster::Texture rust_base,rust_normal,rust_mr,rust_ao,rust_emissive;
        const bool rust_maps_loaded=
            raster::load_png_texture((asset_root/"materials/rust_metal/base_color_srgb.png").string(),rust_base,raster::TextureColorSpace::SRGB)&&
            raster::load_png_texture((asset_root/"materials/rust_metal/normal_linear.png").string(),rust_normal,raster::TextureColorSpace::Linear)&&
            raster::load_png_texture((asset_root/"materials/rust_metal/metallic_roughness_linear.png").string(),rust_mr,raster::TextureColorSpace::Linear)&&
            raster::load_png_texture((asset_root/"materials/rust_metal/occlusion_linear.png").string(),rust_ao,raster::TextureColorSpace::Linear)&&
            raster::load_png_texture((asset_root/"materials/rust_metal/emissive_srgb.png").string(),rust_emissive,raster::TextureColorSpace::SRGB);
        raster::Texture blue_base,blue_normal,blue_mr,wood_base;
        const bool blue_maps_loaded=
            raster::load_png_texture((asset_root/"materials/blue_enamel/base_color_srgb.png").string(),blue_base,raster::TextureColorSpace::SRGB)&&
            raster::load_png_texture((asset_root/"materials/blue_enamel/normal_linear.png").string(),blue_normal,raster::TextureColorSpace::Linear)&&
            raster::load_png_texture((asset_root/"materials/blue_enamel/metallic_roughness_linear.png").string(),blue_mr,raster::TextureColorSpace::Linear);
        const bool wood_map_loaded=raster::load_png_texture((asset_root/"materials/oak_wood/base_color_srgb.png").string(),wood_base,raster::TextureColorSpace::SRGB);
        auto sphere=std::make_shared<raster::Mesh>(raster::make_uv_sphere(0.72f,48,32));
        auto floor=std::make_shared<raster::Mesh>(raster::make_plane(12.0f,8.0f,1,1));
        raster::Scene scene;
        scene.ambient_irradiance={0.045f,0.048f,0.060f};
        scene.environment=&environment;
        scene.directional_lights.push_back({raster::normalize(raster::Vec3{-0.35f,0.75f,1.0f}),{1.0f,0.92f,0.80f},5.0f});
        scene.point_lights.push_back({{-3.2f,2.6f,5.5f},{0.30f,0.56f,1.0f},95.0f,14.0f});
        scene.point_lights.push_back({{3.2f,2.8f,4.8f},{1.0f,0.30f,0.12f},85.0f,14.0f});
        const float metals[5]={0.0f,0.18f,0.42f,0.70f,0.96f};
        const float roughs[5]={0.08f,0.20f,0.38f,0.58f,0.82f};
        const raster::Vec4 palette[5]={{0.88f,0.10f,0.055f,1.0f},{0.035f,0.24f,0.88f,1.0f},
                                       {0.035f,0.72f,0.28f,1.0f},{0.96f,0.48f,0.035f,1.0f},
                                       {0.48f,0.075f,0.76f,1.0f}};
        for (int row=0;row<5;++row) for (int col=0;col<5;++col) {
            raster::PbrMaterial material;
            material.base_color_factor=palette[col];
            material.metallic=metals[col]; material.roughness=roughs[row];
            if (rust_maps_loaded&&row==2&&col==2) {
                material.base_color_factor={1,1,1,1}; material.metallic=0.75f; material.roughness=0.55f;
                material.base_color_map=&rust_base; material.normal_map=&rust_normal;
                material.metallic_roughness_map=&rust_mr; material.occlusion_map=&rust_ao;
                material.emissive_factor={0.35f,0.06f,0.01f}; material.emissive_map=&rust_emissive;
            } else if (blue_maps_loaded&&row==1&&col==4) {
                material.base_color_factor={1,1,1,1};
                material.base_color_map=&blue_base; material.normal_map=&blue_normal;
                material.metallic_roughness_map=&blue_mr;
            } else if (wood_map_loaded&&row==3&&col==0) {
                material.base_color_factor={1,1,1,1}; material.base_color_map=&wood_base;
                material.metallic=0.0f;
            }
            raster::SceneObject object;
            object.mesh=sphere;
            object.model=raster::translate({(static_cast<float>(col)-2.0f)*1.62f,
                                             3.0f-static_cast<float>(row)*1.50f,0.0f});
            object.material=material;
            scene.add_object(std::move(object));
        }
        raster::SceneObject ground;
        ground.mesh=floor; ground.model=raster::translate({0.0f,-3.78f,-0.4f});
        ground.material.base_color_factor={0.22f,0.24f,0.28f,1}; ground.material.metallic=0.05f; ground.material.roughness=0.86f;
        scene.add_object(std::move(ground));

        raster::Camera camera;
        camera.position={0.0f,1.75f,8.4f}; camera.target={0.0f,-0.10f,0.0f};
        raster::Framebuffer framebuffer(width,height,1);
        framebuffer.enable_hdr(raster::ToneMapper::ACES,-0.35f);
        raster::SceneRenderOptions options;
        options.pipeline.worker_threads=0; options.pipeline.tile_size=16;
        const raster::SceneRenderStats stats=raster::render_scene(scene,camera,framebuffer,options);
        const fs::path path(output);
        if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
        if (!raster::write_png(framebuffer,output)) { std::fprintf(stderr,"Could not write %s\n",output.c_str()); return 1; }
        std::printf("Rendered %zu/%zu objects, %zu triangles -> %s\n",stats.rendered_objects,stats.submitted_objects,stats.submitted_triangles,output.c_str());
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"PBR demo failed: %s\n",e.what()); return 1;
    }
}
