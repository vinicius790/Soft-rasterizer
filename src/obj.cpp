#include "raster/obj.hpp"
#include "raster/mesh.hpp"
#include "raster/texture.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <iomanip>
#include <string_view>
#include <unordered_map>

namespace raster {
namespace {
namespace fs = std::filesystem;

constexpr size_t kAbsoluteMtlLibraries = 256u;
constexpr size_t kAbsoluteMtlFileBytes = 8u * 1024u * 1024u;
constexpr size_t kAbsoluteTotalMtlBytes = 32u * 1024u * 1024u;
constexpr size_t kAbsoluteTextureFileBytes = 64u * 1024u * 1024u;
constexpr size_t kAbsoluteTexturePixels = 64u * 1000u * 1000u;
constexpr size_t kMaximumMtlLineBytes = 1024u * 1024u;
constexpr size_t kMaximumMtlLines = 500000u;

bool path_is_within(const fs::path& root, const fs::path& candidate) {
    auto r = root.begin();
    auto c = candidate.begin();
    for (; r != root.end(); ++r, ++c) {
        if (c == candidate.end() || *r != *c) return false;
    }
    return true;
}

bool resolve_local_path(const fs::path& root, const fs::path& base, const std::string& relative,
                       fs::path& result, std::string& error) {
    if (relative.empty()) { error = "empty external resource path"; return false; }
    const fs::path raw = fs::u8path(relative);
    if (raw.is_absolute() || raw.has_root_name() || raw.has_root_directory()) {
        error = "absolute resource paths are not allowed: " + relative; return false;
    }
    for (const auto& component : raw) {
        if (component == "..") { error = "parent traversal is not allowed: " + relative; return false; }
    }
    std::error_code ec;
    const fs::path candidate = fs::weakly_canonical(base / raw, ec);
    if (ec || !path_is_within(root, candidate)) {
        error = "resource resolves outside the OBJ asset directory: " + relative; return false;
    }
    if (!fs::is_regular_file(candidate, ec) || ec) {
        error = "resource file does not exist or is not a regular file: " + candidate.string(); return false;
    }
    result = candidate;
    return true;
}

bool read_bounded_file(const fs::path& path, size_t limit, std::vector<uint8_t>& bytes, std::string& error) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec) { error = "cannot determine resource size: " + path.string(); return false; }
    if (size > limit || size > static_cast<uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
        error = "resource exceeds configured or absolute byte limit: " + path.string(); return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) { error = "cannot open resource: " + path.string(); return false; }
    bytes.resize(static_cast<size_t>(size));
    if (!bytes.empty()) in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!in || in.peek() != std::char_traits<char>::eof()) {
        error = "failed to read resource exactly: " + path.string(); return false;
    }
    return true;
}

std::string trim(std::string value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1u);
}

bool parse_float_token(const std::string& token, float& value) {
    std::istringstream stream(token);
    stream >> value;
    return stream && stream.peek() == std::char_traits<char>::eof() && std::isfinite(value);
}

std::string parse_map_filename(const std::string& text) {
    std::istringstream stream(trim(text));
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> std::quoted(token)) tokens.push_back(token);
    if (tokens.empty()) return {};
    size_t index = 0u;
    while (index < tokens.size() && !tokens[index].empty() && tokens[index][0] == '-') {
        const std::string option = tokens[index++];
        size_t fixed_arguments = 0u;
        bool numeric_arguments = false;
        bool variable_numeric = false;
        if (option == "-s" || option == "-o" || option == "-t") {
            fixed_arguments = 1u; numeric_arguments = true; variable_numeric = true;
        } else if (option == "-mm") { fixed_arguments = 2u; numeric_arguments = true; }
        else if (option == "-clamp" || option == "-blendu" || option == "-blendv" || option == "-cc" ||
                 option == "-imfchan" || option == "-type" || option == "-colorspace") fixed_arguments = 1u;
        else if (option == "-boost" || option == "-texres" || option == "-bm") { fixed_arguments = 1u; numeric_arguments = true; }
        else break; // Unknown option: retain it as part of the filename rather than guessing.
        size_t consumed = 0u;
        while (consumed < fixed_arguments && index < tokens.size()) {
            float value = 0.0f;
            if (numeric_arguments && !parse_float_token(tokens[index], value)) break;
            ++index; ++consumed;
        }
        if (consumed != fixed_arguments) return {};
        if (variable_numeric) {
            while (consumed < 3u && index < tokens.size()) {
                float value = 0.0f;
                if (!parse_float_token(tokens[index], value)) break;
                ++index; ++consumed;
            }
        }
    }
    if (index >= tokens.size()) return {};
    std::string filename = tokens[index++];
    while (index < tokens.size()) filename += " " + tokens[index++];
    return filename;
}

struct MaterialLibrary {
    std::vector<ObjMaterial> materials;
    std::vector<std::shared_ptr<Texture>> textures;
    std::vector<std::string> warnings;
};

bool load_mtl_file(const fs::path& mtl_path, const fs::path& root, const ObjAssetOptions& options,
                   size_t& total_mtl_bytes, size_t& total_texture_pixels,
                   MaterialLibrary& output, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!read_bounded_file(mtl_path, std::min(options.max_material_file_bytes, kAbsoluteMtlFileBytes), bytes, error)) return false;
    if (bytes.size() > std::min(options.max_total_material_bytes, kAbsoluteTotalMtlBytes) -
                        std::min(total_mtl_bytes, std::min(options.max_total_material_bytes, kAbsoluteTotalMtlBytes))) {
        error = "aggregate MTL byte budget exceeded"; return false;
    }
    total_mtl_bytes += bytes.size();
    std::string source(bytes.begin(), bytes.end());
    std::istringstream input(source);
    ObjMaterial* current = nullptr;
    std::string line;
    size_t line_number = 0;
    while (std::getline(input, line)) {
        if (++line_number > kMaximumMtlLines || line.size() > kMaximumMtlLineBytes) {
            error = "MTL exceeds line-count or line-length limit: " + mtl_path.string(); return false;
        }
        const size_t comment = line.find('#');
        if (comment != std::string::npos) line.resize(comment);
        std::istringstream fields(line);
        std::string tag;
        if (!(fields >> tag)) continue;
        if (tag == "newmtl") {
            std::string name; std::getline(fields, name); name = trim(name);
            if (name.empty()) { error = "empty newmtl name in " + mtl_path.string(); return false; }
            output.materials.push_back({});
            current = &output.materials.back();
            current->name = std::move(name);
            current->material.base_color_factor = {1,1,1,1};
            current->material.metallic = 0.0f;
            current->material.roughness = 0.8f;
        } else if (current) {
            auto read_rgb = [&](Vec3& target) -> bool {
                Vec3 value;
                if (!(fields >> value.x >> value.y >> value.z) || !finite(value)) return false;
                target = value; return true;
            };
            if (tag == "Kd") {
                Vec3 value; if (!read_rgb(value)) { error = "invalid Kd in " + mtl_path.string(); return false; }
                current->material.base_color_factor.x = std::max(0.0f, value.x);
                current->material.base_color_factor.y = std::max(0.0f, value.y);
                current->material.base_color_factor.z = std::max(0.0f, value.z);
            } else if (tag == "Ke") {
                Vec3 value; if (!read_rgb(value)) { error = "invalid Ke in " + mtl_path.string(); return false; }
                current->material.emissive_factor = {std::max(0.0f,value.x),std::max(0.0f,value.y),std::max(0.0f,value.z)};
            } else if (tag == "Ns") {
                float ns = 0.0f; if (!(fields >> ns) || !std::isfinite(ns) || ns < 0.0f) { error = "invalid Ns in " + mtl_path.string(); return false; }
                current->material.roughness = std::clamp(std::sqrt(2.0f / (ns + 2.0f)), 0.045f, 1.0f);
            } else if (tag == "Pr" || tag == "Pm" || tag == "d" || tag == "Tr") {
                float value = 0.0f;
                if (!(fields >> value) || !std::isfinite(value)) { error = "invalid " + tag + " in " + mtl_path.string(); return false; }
                if (tag == "Pr") current->material.roughness = std::clamp(value, 0.045f, 1.0f);
                else if (tag == "Pm") current->material.metallic = std::clamp(value, 0.0f, 1.0f);
                else if (tag == "d" || tag == "Tr") {
                    const float alpha = std::clamp(tag == "Tr" ? 1.0f - value : value, 0.0f, 1.0f);
                    current->material.base_color_factor.w = alpha;
                    if (alpha < 0.99999f) current->material.alpha_mode = AlphaMode::Blend;
                }
            } else if (tag == "map_Kd" || tag == "map_Ke" || tag == "map_d" ||
                       tag == "map_Pr" || tag == "map_Pm" || tag == "map_Bump" || tag == "bump" ||
                       tag == "norm" || tag == "map_Ns") {
                std::string rest; std::getline(fields, rest);
                const std::string relative = parse_map_filename(rest);
                fs::path texture_path;
                std::string path_error;
                if (!resolve_local_path(root, mtl_path.parent_path(), relative, texture_path, path_error)) {
                    if (options.strict_missing_resources) { error = path_error; return false; }
                    output.warnings.push_back(path_error); continue;
                }
                std::vector<uint8_t> image_bytes;
                if (!read_bounded_file(texture_path, std::min(options.max_texture_file_bytes, kAbsoluteTextureFileBytes), image_bytes, path_error)) {
                    if (options.strict_missing_resources) { error = path_error; return false; }
                    output.warnings.push_back(path_error); continue;
                }
                Texture decoded;
                const TextureColorSpace color_space = (tag == "map_Kd" || tag == "map_Ke")
                    ? TextureColorSpace::SRGB : TextureColorSpace::Linear;
                if (!load_image_texture_from_memory(image_bytes.data(), image_bytes.size(), decoded, color_space)) {
                    path_error = "unsupported or invalid MTL image: " + texture_path.string();
                    if (options.strict_missing_resources) { error = path_error; return false; }
                    output.warnings.push_back(path_error); continue;
                }
                const size_t pixels = static_cast<size_t>(decoded.width()) * static_cast<size_t>(decoded.height());
                const size_t pixel_limit = std::min(options.max_total_texture_pixels, kAbsoluteTexturePixels);
                if (pixels > pixel_limit - std::min(total_texture_pixels, pixel_limit)) {
                    error = "aggregate OBJ texture pixel budget exceeded"; return false;
                }
                total_texture_pixels += pixels;
                output.textures.push_back(std::make_shared<Texture>(std::move(decoded)));
                const Texture* texture = output.textures.back().get();
                if (tag == "map_Kd") current->material.base_color_map = texture;
                else if (tag == "map_Ke") current->material.emissive_map = texture;
                else if (tag == "map_d") current->material.opacity_map = texture;
                else if (tag == "map_Pr" || tag == "map_Ns") current->material.roughness_map = texture;
                else if (tag == "map_Pm") current->material.metallic_map = texture;
                else if (tag == "map_Bump" || tag == "bump" || tag == "norm") current->material.normal_map = texture;
            } else if (tag == "Ka" || tag == "Ks" || tag == "Tf" || tag == "illum" ||
                       tag == "Ni" || tag == "map_Ka" || tag == "map_Ks" || tag == "map_Tf") {
                output.warnings.push_back("legacy MTL property is not mapped to the metallic-roughness model (" +
                                          tag + ") in " + mtl_path.string());
            } else {
                output.warnings.push_back("unrecognized MTL directive is ignored (" + tag + ") in " + mtl_path.string());
            }
        }
    }
    if (!input.eof()) { error = "I/O error reading MTL: " + mtl_path.string(); return false; }
    return true;
}

std::shared_ptr<Mesh> extract_submesh(const Mesh& source, const MeshSubmesh& range, std::string& error) {
    if (range.index_count == 0u || range.first_index > source.indices.size() ||
        range.index_count > source.indices.size() - range.first_index || range.index_count % 3u != 0u) {
        error = "OBJ contains an invalid submesh index range"; return {};
    }
    auto result = std::make_shared<Mesh>();
    result->indices.reserve(range.index_count);
    std::unordered_map<uint32_t, uint32_t> remap;
    remap.reserve(range.index_count);
    for (size_t i = range.first_index; i < static_cast<size_t>(range.first_index) + range.index_count; ++i) {
        const uint32_t old_index = source.indices[i];
        if (old_index >= source.vertices.size()) { error = "OBJ submesh references an invalid vertex"; return {}; }
        auto found = remap.find(old_index);
        if (found == remap.end()) {
            if (result->vertices.size() >= kMaxMeshVertices) { error = "OBJ material submesh exceeds vertex limit"; return {}; }
            const uint32_t new_index = static_cast<uint32_t>(result->vertices.size());
            result->vertices.push_back(source.vertices[old_index]);
            found = remap.emplace(old_index, new_index).first;
        }
        result->indices.push_back(found->second);
    }
    result->submeshes.push_back({0u, static_cast<uint32_t>(result->indices.size()),
                                 range.object_name, range.group_name, range.material_name});
    return result;
}

} // namespace

bool load_obj_asset(const std::string& path, ObjAsset& out, const ObjAssetOptions& options, std::string* error) {
    auto fail = [&](const std::string& message) { if (error) *error = message; return false; };
    if (options.max_material_libraries == 0u || options.max_material_file_bytes == 0u ||
        options.max_total_material_bytes == 0u || options.max_texture_file_bytes == 0u ||
        options.max_total_texture_pixels == 0u) return fail("OBJ asset limits must be positive");
    std::error_code ec;
    const fs::path obj_path = fs::canonical(fs::u8path(path), ec);
    if (ec || !fs::is_regular_file(obj_path, ec) || ec) return fail("cannot resolve OBJ input file: " + path);
    const fs::path root = obj_path.parent_path();
    Mesh geometry;
    std::string local_error;
    if (!load_obj(obj_path.string(), geometry, options.geometry, &local_error)) return fail(local_error);
    if (geometry.material_libraries.size() > std::min(options.max_material_libraries, kAbsoluteMtlLibraries))
        return fail("OBJ exceeds configured or absolute material-library limit");

    MaterialLibrary parsed;
    size_t total_mtl_bytes = 0u;
    size_t total_texture_pixels = 0u;
    std::unordered_map<std::string, size_t> material_by_name;
    for (const std::string& library : geometry.material_libraries) {
        fs::path mtl_path;
        if (!resolve_local_path(root, root, library, mtl_path, local_error)) {
            if (options.strict_missing_resources) return fail(local_error);
            parsed.warnings.push_back(local_error);
            continue;
        }
        if (!load_mtl_file(mtl_path, root, options, total_mtl_bytes, total_texture_pixels, parsed, local_error))
            return fail(local_error);
    }
    for (size_t i = 0; i < parsed.materials.size(); ++i) {
        const auto inserted = material_by_name.emplace(parsed.materials[i].name, i);
        if (!inserted.second) parsed.warnings.push_back("duplicate MTL material name; last declaration wins: " + parsed.materials[i].name);
        if (!inserted.second) inserted.first->second = i;
    }

    // The low-level geometry parser intentionally skips non-triangle OBJ
    // primitives and free-form surfaces. Report those (and unknown extensions)
    // instead of silently implying complete Wavefront support.
    {
        std::ifstream source(obj_path);
        if (!source) return fail("unable to reopen OBJ for directive diagnostics: " + obj_path.string());
        std::string source_line;
        size_t scanned_bytes = 0u;
        size_t scanned_lines = 0u;
        while (std::getline(source, source_line)) {
            scanned_bytes += source_line.size() + 1u;
            if (scanned_bytes > std::min(options.geometry.max_input_bytes, kMaxObjInputBytes) ||
                ++scanned_lines > std::min(options.geometry.max_lines, kMaxObjLines) ||
                source_line.size() > std::min(options.geometry.max_line_bytes, kMaxObjLineBytes))
                return fail("OBJ changed or exceeded limits during directive diagnostics");
            const size_t comment = source_line.find('#');
            if (comment != std::string::npos) source_line.resize(comment);
            std::istringstream directive_stream(source_line);
            std::string directive;
            if (!(directive_stream >> directive)) continue;
            const bool supported = directive == "v" || directive == "vt" || directive == "vn" ||
                                   directive == "f" || directive == "s" || directive == "o" ||
                                   directive == "g" || directive == "usemtl" || directive == "mtllib";
            if (!supported) {
                const std::string warning = "OBJ directive is not implemented and was skipped (" + directive + ")";
                if (options.strict_unsupported_directives) return fail(warning);
                parsed.warnings.push_back(warning);
            }
        }
        if (!source.eof()) return fail("I/O error during OBJ directive diagnostics");
    }

    ObjAsset candidate;
    candidate.textures = std::move(parsed.textures);
    candidate.materials = std::move(parsed.materials);
    candidate.material_libraries = geometry.material_libraries;
    candidate.warnings = std::move(parsed.warnings);
    auto add_range = [&](const MeshSubmesh* submesh) -> bool {
        MeshSubmesh range;
        if (submesh) range = *submesh;
        else { range.first_index = 0u; range.index_count = static_cast<uint32_t>(geometry.indices.size()); }
        auto mesh = extract_submesh(geometry, range, local_error);
        if (!mesh) return false;
        SceneObject object;
        object.mesh = mesh;
        if (submesh && !submesh->material_name.empty()) {
            const auto found = material_by_name.find(submesh->material_name);
            if (found == material_by_name.end()) {
                const std::string warning = "OBJ references an undefined MTL material: " + submesh->material_name;
                if (options.strict_missing_resources) { local_error = warning; return false; }
                candidate.warnings.push_back(warning);
            } else object.material = candidate.materials[found->second].material;
        }
        candidate.meshes.push_back(mesh);
        candidate.scene.add_object(std::move(object));
        return true;
    };
    if (geometry.submeshes.empty()) {
        if (!add_range(nullptr)) return fail(local_error);
    } else {
        for (const MeshSubmesh& submesh : geometry.submeshes) if (!add_range(&submesh)) return fail(local_error);
    }
    out = std::move(candidate);
    if (error) error->clear();
    return true;
}

} // namespace raster
