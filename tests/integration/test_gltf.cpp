#include "raster/gltf.hpp"
#include "raster/mesh.hpp"
#include "raster/texture.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void append_u32(std::vector<uint8_t>& bytes, uint32_t value) {
    bytes.push_back(static_cast<uint8_t>(value));
    bytes.push_back(static_cast<uint8_t>(value >> 8u));
    bytes.push_back(static_cast<uint8_t>(value >> 16u));
    bytes.push_back(static_cast<uint8_t>(value >> 24u));
}
std::vector<uint8_t> triangle_buffer() {
    const std::array<float, 21> values{{
        -1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f,
        1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f
    }};
    std::vector<uint8_t> bytes;
    for (float value : values) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        append_u32(bytes, bits);
    }
    return bytes;
}
std::string base64(const std::vector<uint8_t>& data) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < data.size(); i += 3u) {
        const uint32_t a = data[i];
        const uint32_t b = i + 1u < data.size() ? data[i + 1u] : 0u;
        const uint32_t c = i + 2u < data.size() ? data[i + 2u] : 0u;
        const uint32_t n = (a << 16u) | (b << 8u) | c;
        out.push_back(alphabet[(n >> 18u) & 63u]);
        out.push_back(alphabet[(n >> 12u) & 63u]);
        out.push_back(i + 1u < data.size() ? alphabet[(n >> 6u) & 63u] : '=');
        out.push_back(i + 2u < data.size() ? alphabet[n & 63u] : '=');
    }
    return out;
}
std::string gltf_json(const std::string& buffer_uri) {
    return std::string(R"JSON({
      "asset":{"version":"2.0","generator":"soft-raster-glTF-regression"},
      "buffers":[{"byteLength":84,"uri":")JSON") + buffer_uri + R"JSON("}],
      "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":48}],
      "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC4"}],
      "images":[{"uri":"checker.png"}],
      "samplers":[{"magFilter":9728,"minFilter":9987,"wrapS":33071,"wrapT":33648}],
      "textures":[{"source":0,"sampler":0}],
      "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}],
      "meshes":[{"primitives":[{"attributes":{"POSITION":0,"COLOR_0":1},"material":0}]}],
      "nodes":[{"mesh":0,"translation":[2,3,4]}],
      "scenes":[{"nodes":[0]}],"scene":0
    })JSON";
}
void write_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
}
void write_glb(const std::filesystem::path& path, std::string json, const std::vector<uint8_t>& bin) {
    while ((json.size() & 3u) != 0u) json.push_back(' ');
    std::vector<uint8_t> bytes;
    const uint32_t total = static_cast<uint32_t>(12u + 8u + json.size() + 8u + bin.size());
    append_u32(bytes, 0x46546c67u); append_u32(bytes, 2u); append_u32(bytes, total);
    append_u32(bytes, static_cast<uint32_t>(json.size())); append_u32(bytes, 0x4e4f534au);
    bytes.insert(bytes.end(), json.begin(), json.end());
    append_u32(bytes, static_cast<uint32_t>(bin.size())); append_u32(bytes, 0x004e4942u);
    bytes.insert(bytes.end(), bin.begin(), bin.end());
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
}

int main() {
    using namespace raster;
    const auto temp = std::filesystem::temp_directory_path() / "soft-raster-gltf-regression";
    std::error_code ec;
    std::filesystem::create_directories(temp, ec);
    const std::filesystem::path source_root = RASTER_SOURCE_DIR;
    std::filesystem::copy_file(source_root / "assets" / "checker.png", temp / "checker.png",
                                std::filesystem::copy_options::overwrite_existing, ec);
    const auto bin = triangle_buffer();
    const auto gltf_path = temp / "triangle.gltf";
    const auto glb_path = temp / "triangle.glb";
    const auto json_path = temp / "traversal.gltf";
    const auto invalid_sampler_path = temp / "invalid-sampler.gltf";
    const std::string uri = "data:application/octet-stream;base64," + base64(bin);
    write_text(gltf_path, gltf_json(uri));

    GltfAsset asset;
    std::string error;
    const bool loaded_json = load_gltf(gltf_path.string(), asset, {}, &error);
    if (!loaded_json) std::cerr << "glTF JSON error: " << error << '\n';
    check(loaded_json, "glTF JSON with data URI loads");
    check(asset.scene.objects.size() == 1u, "glTF JSON creates scene object");
    check(asset.meshes.size() == 1u && validate_mesh(*asset.meshes.front()).valid, "glTF primitive creates valid mesh");
    if (!asset.meshes.empty() && asset.meshes.front()->vertices.size() == 3u) {
        const Vec4 color = asset.meshes.front()->vertices.front().color;
        check(std::fabs(color.x - 1.0f) < 1.0e-6f && std::fabs(color.y) < 1.0e-6f &&
              std::fabs(color.z) < 1.0e-6f && std::fabs(color.w - 0.5f) < 1.0e-6f,
              "glTF COLOR_0 RGBA is applied to vertices");
    }
    check(asset.report.primitives == 1u && asset.report.nodes == 1u, "glTF load report counts nodes and primitives");
    check(asset.textures.size() == 1u, "glTF image texture is owned by the imported asset");
    if (!asset.textures.empty()) {
        const Texture& sampler_texture = *asset.textures.front();
        check(sampler_texture.mag_filter == TextureFilter::Nearest &&
              sampler_texture.min_filter == TextureFilter::Linear &&
              sampler_texture.mip_filter == MipFilter::Linear,
              "glTF sampler magnification/minification/mipmap filters are preserved");
        check(sampler_texture.address_u == AddressMode::Clamp &&
              sampler_texture.address_v == AddressMode::Mirror,
              "glTF sampler wrap modes are preserved");
    }
    if (!asset.scene.objects.empty()) {
        const Vec4 transformed = asset.scene.objects.front().model * Vec4({0, 0, 0}, 1.0f);
        check(std::fabs(transformed.x - 2.0f) < 1.0e-5f && std::fabs(transformed.y - 3.0f) < 1.0e-5f &&
              std::fabs(transformed.z - 4.0f) < 1.0e-5f, "glTF node translation is applied");
        check(std::fabs(asset.scene.objects.front().material.metallic - 1.0f) < 1.0e-6f &&
              std::fabs(asset.scene.objects.front().material.roughness - 1.0f) < 1.0e-6f,
              "glTF default material factors follow glTF 2.0 defaults");
    }

    std::string glb_json = gltf_json("");
    const std::string uri_field = ",\"uri\":\"\"";
    const size_t uri_pos = glb_json.find(uri_field);
    if (uri_pos != std::string::npos) glb_json.erase(uri_pos, uri_field.size());
    write_glb(glb_path, glb_json, bin);
    GltfAsset glb_asset;
    const bool loaded_glb = load_gltf(glb_path.string(), glb_asset, {}, &error);
    if (!loaded_glb) std::cerr << "GLB error: " << error << '\n';
    check(loaded_glb, "GLB 2.0 loads");
    check(glb_asset.scene.objects.size() == 1u, "GLB creates scene object");

    std::string invalid_sampler_json = gltf_json(uri);
    const std::string valid_filter = "\"minFilter\":9987";
    const size_t filter_position = invalid_sampler_json.find(valid_filter);
    if (filter_position != std::string::npos)
        invalid_sampler_json.replace(filter_position, valid_filter.size(), "\"minFilter\":1234");
    write_text(invalid_sampler_path, invalid_sampler_json);
    GltfAsset invalid_sampler_asset;
    check(!load_gltf(invalid_sampler_path.string(), invalid_sampler_asset, {}, &error),
          "invalid glTF sampler filter enum is rejected");

    write_text(json_path, gltf_json("../outside.bin"));
    GltfAsset preserved = asset;
    check(!load_gltf(json_path.string(), preserved, {}, &error), "resource path traversal is rejected");
    check(preserved.scene.objects.size() == asset.scene.objects.size(), "failed glTF import preserves caller output");

    GltfLoadOptions excessive;
    excessive.max_file_bytes = static_cast<size_t>(300u) * 1024u * 1024u;
    check(!load_gltf(gltf_path.string(), preserved, excessive, &error), "load options cannot exceed absolute hard limits");

    std::filesystem::remove_all(temp, ec);
    if (failures) { std::cerr << failures << " glTF checks failed\n"; return 1; }
    std::cout << "glTF/GLB asset pipeline: all checks passed\n";
    return 0;
}
