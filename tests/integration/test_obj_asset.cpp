#include "raster/obj.hpp"
#include "raster/mesh.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void write_text(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
}

}

int main() {
    using namespace raster;
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "soft-raster-obj-asset-regression";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    if (ec) { std::cerr << "cannot create temporary fixture directory\n"; return 2; }

    fs::copy_file(fs::path(RASTER_SOURCE_DIR) / "assets" / "checker.png", root / "base color.png", fs::copy_options::overwrite_existing, ec);
    fs::copy_file(fs::path(RASTER_SOURCE_DIR) / "assets" / "checker.png", root / "opacity.png", fs::copy_options::overwrite_existing, ec);
    write_text(root / "model.mtl",
        "newmtl polished_red\n"
        "Kd 0.8 0.2 0.1\n"
        "Ke 0.01 0.02 0.03\n"
        "Ns 98\n"
        "Pm 0.7\n"
        "Pr 0.25\n"
        "d 0.75\n"
        "map_Kd -s 1 1 1 \"base color.png\"\n"
        "map_d opacity.png\n"
        "newmtl blue\nKd 0.1 0.2 0.9\nPr 0.6\nPm 0.1\n");
    write_text(root / "model.obj",
        "mtllib model.mtl\n"
        "o first_object\n"
        "g front_group\n"
        "v 0 0 0\nv 1 0 0\nv 0 1 0\n"
        "vt 0 0\nvt 1 0\nvt 0 1\n"
        "usemtl polished_red\nf 1/1 2/2 3/3\n"
        "o second_object\nusemtl blue\n"
        "v 0 0 1\nv 1 0 1\nv 0 1 1\n"
        "f 4 5 6\n");

    ObjAsset asset;
    std::string error;
    const bool loaded = load_obj_asset((root / "model.obj").string(), asset, {}, &error);
    if (!loaded) std::cerr << "OBJ asset error: " << error << '\n';
    check(loaded, "OBJ with MTL and local textures loads");
    check(asset.scene.objects.size() == 2u, "OBJ material/object groups become separate scene objects");
    check(asset.meshes.size() == 2u && asset.materials.size() == 2u, "OBJ owns split meshes and parsed MTL materials");
    check(asset.textures.size() == 2u, "MTL image maps are decoded and retained");
    if (asset.scene.objects.size() == 2u) {
        const PbrMaterial& red = asset.scene.objects[0].material;
        check(std::fabs(red.base_color_factor.x - 0.8f) < 1.0e-5f, "Kd maps to base color factor");
        check(std::fabs(red.metallic - 0.7f) < 1.0e-5f, "Pm maps to metallic factor");
        check(std::fabs(red.roughness - 0.25f) < 1.0e-5f, "Pr overrides Ns roughness approximation");
        check(std::fabs(red.base_color_factor.w - 0.75f) < 1.0e-5f && red.alpha_mode == AlphaMode::Blend,
              "MTL dissolve value enables alpha blending");
        check(red.base_color_map && red.opacity_map && red.emissive_factor.x > 0.0f,
              "MTL color, opacity and emissive properties are retained");
        check(asset.meshes[0]->submeshes.size() == 1u && asset.meshes[0]->submeshes[0].object_name == "first_object",
              "object and group metadata survives material splitting");
    }

    ObjAsset preserved = asset;
    write_text(root / "unsafe.mtl", "newmtl unsafe\nmap_Kd ../outside.ppm\n");
    write_text(root / "unsafe.obj",
        "mtllib unsafe.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl unsafe\nf 1 2 3\n");
    ObjAssetOptions strict; strict.strict_missing_resources = true;
    check(!load_obj_asset((root / "unsafe.obj").string(), preserved, strict, &error),
          "path traversal from MTL texture map is rejected in strict mode");
    check(preserved.scene.objects.size() == asset.scene.objects.size(), "failed OBJ asset load preserves caller output");

    ObjAssetOptions limited;
    limited.strict_missing_resources = true;
    limited.max_texture_file_bytes = 4u;
    check(!load_obj_asset((root / "model.obj").string(), preserved, limited, &error),
          "MTL image byte limit is enforced");

    fs::remove_all(root, ec);
    if (failures != 0) { std::cerr << failures << " OBJ asset checks failed\n"; return 1; }
    std::cout << "OBJ/MTL asset pipeline: all checks passed\n";
    return 0;
}
