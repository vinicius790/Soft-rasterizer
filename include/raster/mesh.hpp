#pragma once

#include "math.hpp"
#include "raster/export.hpp"
#include <cstdint>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace raster {

struct Vertex {
    Vec3 position;
    Vec3 normal;
    Vec2 uv;
    Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // linear vertex color; alpha defaults opaque
};

struct MeshSubmesh {
    uint32_t first_index = 0;
    uint32_t index_count = 0;
    std::string object_name;
    std::string group_name;
    std::string material_name;
};

struct RASTER_API Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices; // triangle list
    // OBJ-derived ranges. Empty for procedural meshes and legacy RSMH v1 files.
    std::vector<MeshSubmesh> submeshes;
    std::vector<std::string> material_libraries;
};

/** Shared limits keep OBJ import and the RSMH binary format within predictable budgets. */
inline constexpr size_t kMaxMeshVertices = 4'000'000u;
inline constexpr size_t kMaxMeshIndices = 24'000'000u;
inline constexpr uint64_t kMaxMeshPayloadBytes = 512ull * 1024ull * 1024ull;
inline constexpr size_t kMaxObjInputBytes = 128u * 1024u * 1024u;
inline constexpr size_t kMaxObjLineBytes = 1u * 1024u * 1024u;
inline constexpr size_t kMaxObjLines = 8u * 1024u * 1024u;
inline constexpr size_t kMaxObjPositions = 2'000'000u;
inline constexpr size_t kMaxObjTexcoords = 2'000'000u;
inline constexpr size_t kMaxObjNormals = 2'000'000u;
inline constexpr size_t kMaxObjFaces = 2'000'000u;
inline constexpr size_t kMaxObjFaceVertices = 256u;
inline constexpr size_t kMaxObjMaterialLibraries = 256u;

/** Configurable resource limits for untrusted or externally supplied Wavefront OBJ data. */
struct ObjLoadLimits {
    size_t max_input_bytes = kMaxObjInputBytes;
    size_t max_line_bytes = kMaxObjLineBytes;
    size_t max_lines = kMaxObjLines;
    size_t max_positions = kMaxObjPositions;
    size_t max_texcoords = kMaxObjTexcoords;
    size_t max_normals = kMaxObjNormals;
    size_t max_faces = kMaxObjFaces;
    size_t max_face_vertices = 128u; // ear clipping is O(n^3) in the worst case
    size_t max_unique_vertices = kMaxMeshVertices;
    size_t max_indices = kMaxMeshIndices;
};

/** Load Wavefront OBJ with positive/negative indices and concave polygon triangulation. */
RASTER_API bool load_obj(const std::string& path,Mesh& out,std::string* error=nullptr);
RASTER_API bool load_obj(const std::string& path,Mesh& out,const ObjLoadLimits& limits,std::string* error=nullptr);
/** Parse OBJ data directly from memory; safe for fuzzers and in-memory asset pipelines. */
RASTER_API bool load_obj_from_memory(std::string_view data,Mesh& out,std::string* error=nullptr);
RASTER_API bool load_obj_from_memory(std::string_view data,Mesh& out,const ObjLoadLimits& limits,std::string* error=nullptr);
RASTER_API Mesh make_cube();

struct Bounds3 {
    Vec3 minimum{};
    Vec3 maximum{};
    Vec3 center{};
    Vec3 extent{};
    float radius = 0.0f;
    bool valid = false;
};

struct MeshValidation {
    bool valid = false;
    size_t invalid_normals = 0;
    size_t invalid_tangents = 0;
    size_t non_orthogonal_tangents = 0;
    size_t invalid_indices = 0;
    size_t non_finite_vertices = 0;
    size_t degenerate_triangles = 0;
    std::string message;
};

RASTER_API MeshValidation validate_mesh(const Mesh& mesh, float area_epsilon = 1.0e-12f);
RASTER_API Bounds3 compute_bounds(const Mesh& mesh);
RASTER_API void compute_vertex_normals(Mesh& mesh, bool preserve_existing = false);
RASTER_API void compute_tangents(Mesh& mesh);
RASTER_API Mesh make_plane(float width = 2.0f, float depth = 2.0f, unsigned subdivisions_x = 1, unsigned subdivisions_z = 1);
RASTER_API Mesh make_uv_sphere(float radius = 1.0f, unsigned segments = 32, unsigned rings = 16);
RASTER_API Mesh make_torus(float major_radius = 1.0f, float minor_radius = 0.25f,
                unsigned major_segments = 48, unsigned minor_segments = 16);

/** Versioned, endian-stable binary mesh format used by offline asset baking. */
RASTER_API bool save_mesh_binary(const std::string& path, const Mesh& mesh, std::string* error = nullptr);
RASTER_API bool load_mesh_binary(const std::string& path, Mesh& out, std::string* error = nullptr);


} // namespace raster
