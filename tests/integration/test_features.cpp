#include "raster/framebuffer.hpp"
#include "raster/line_clip.hpp"
#include "raster/mesh.hpp"
#include "raster/pipeline.hpp"
#include "raster/shaders.hpp"
#include "raster/shadow.hpp"
#include "raster/texture.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); ++failures; } } while (false)
void check_near(float a, float b, float e = 1.0e-4f) { CHECK(std::fabs(a-b) <= e); }

raster::Pipeline solid_pipeline(unsigned workers = 1) {
    raster::Pipeline p;
    p.config.backface_cull = false;
    p.config.worker_threads = workers;
    p.vs = [](const raster::Vertex& v) {
        raster::VSOut o;
        o.clip = raster::Vec4(v.position, 1.0f);
        o.world_pos = v.position;
        o.normal = v.normal;
        o.uv = v.uv;
        o.color = {1, 1, 1};
        return o;
    };
    p.fs = [](const raster::FSIn&) { return raster::Vec3{1, 0, 0}; };
    return p;
}

void test_normal_matrix_and_shader_lifetime() {
    using namespace raster;
    Mat4 normal_matrix;
    const Mat4 model = scale({2, 1, 3});
    CHECK(make_normal_matrix(model, normal_matrix));
    const Vec3 n = transform_normal(normal_matrix, {1, 1, 0});
    const Vec3 tangent = (model * Vec4({1, -1, 0}, 0)).xyz();
    check_near(dot(n, normalize(tangent)), 0.0f);
    CHECK(!make_normal_matrix(scale({1, 0, 1}), normal_matrix));
    CHECK(make_normal_matrix(scale({0.0001f,0.0001f,0.0001f}),normal_matrix));

    VertexShader vs;
    {
        ShaderUniforms uniforms;
        uniforms.model = translate({2, 3, 4});
        uniforms.mvp = Mat4::identity();
        vs = make_default_vs(uniforms);
    }
    Vertex vertex;
    vertex.position = {1, 1, 1};
    const VSOut out = vs(vertex);
    check_near(out.world_pos.x, 3);
    check_near(out.world_pos.y, 4);
    check_near(out.world_pos.z, 5);
}

void test_odd_mip_chain_and_cube_validation() {
    using namespace raster;
    const uint8_t pixels[] = {0,0,0, 128,128,128, 255,255,255};
    Texture texture = Texture::from_rgb8(3, 1, pixels, 3);
    CHECK(texture.mips.size() == 3);
    CHECK(texture.mips[0].w == 3 && texture.mips[0].h == 1);
    CHECK(texture.mips[1].w == 2 && texture.mips[1].h == 1);
    CHECK(texture.mips[2].w == 1 && texture.mips[2].h == 1);
    check_near(texture.mips[1].rgb[1].x, texture.mips[0].rgb[2].x);
    const Vec3 base_sample=texture.sample(0.5f,0.5f,0.0f);
    const Vec3 minified_sample=texture.sample_grad(0.5f,0.5f,{1,0},{0,1});
    CHECK(std::fabs(base_sample.x-minified_sample.x)>1.0e-3f);

    CubeMap cube;
    for (Texture& face : cube.faces) face = Texture::from_rgb8(1, 1, pixels, 3);
    CHECK(cube.complete());
    cube.faces[5] = Texture::from_rgb8(2, 1, pixels, 3);
    CHECK(!cube.complete());
}

void test_obj_concave_negative_indices_and_failure_atomicity() {
    using namespace raster;
    const auto file = std::filesystem::temp_directory_path() / "soft_raster_concave_test.obj";
    {
        std::ofstream out(file);
        out << "v 0 0 0\n" << "v 2 0 0\n" << "v 2 1 0\n"
            << "v 1 1 0\n" << "v 1 2 0\n" << "v 0 2 0\n"
            << "f -6 -5 -4 -3 -2 -1\n";
    }
    Mesh mesh;
    std::string error;
    CHECK(load_obj(file.string(), mesh, &error));
    CHECK(mesh.indices.size() == 12);
    float twice_area = 0.0f;
    for (size_t i=0; i<mesh.indices.size(); i+=3) {
        const Vec3 a=mesh.vertices[mesh.indices[i]].position;
        const Vec3 b=mesh.vertices[mesh.indices[i+1]].position;
        const Vec3 c=mesh.vertices[mesh.indices[i+2]].position;
        twice_area += std::fabs(cross(b-a,c-a).z);
    }
    check_near(twice_area * 0.5f, 3.0f);
    CHECK(finite(mesh.vertices[0].normal));

    const size_t old_vertices=mesh.vertices.size(), old_indices=mesh.indices.size();
    {
        std::ofstream out(file);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 999\n";
    }
    CHECK(!load_obj(file.string(), mesh, &error));
    CHECK(!error.empty());
    CHECK(mesh.vertices.size() == old_vertices && mesh.indices.size() == old_indices);

    // OBJ smoothing-group state must affect generated normals and vertex sharing.
    auto write_smoothing=[&](const char* group) {
        std::ofstream out(file);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\ns " << group
            << "\nf 1 2 3\nf 1 4 2\n";
    };
    Mesh flat_mesh, smooth_mesh;
    write_smoothing("off");
    CHECK(load_obj(file.string(),flat_mesh,&error));
    write_smoothing("1");
    CHECK(load_obj(file.string(),smooth_mesh,&error));
    CHECK(flat_mesh.vertices.size()==6);
    CHECK(smooth_mesh.vertices.size()==4);
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

void test_top_left_coverage_and_parallel_determinism() {
    using namespace raster;
    Mesh quad;
    quad.vertices = {
        {{-1,-1,0},{0,0,1},{0,0}}, {{1,-1,0},{0,0,1},{1,0}},
        {{1,1,0},{0,0,1},{1,1}}, {{-1,1,0},{0,0,1},{0,1}}
    };
    quad.indices = {0,1,2, 0,2,3};
    std::atomic<int> fragments{0};
    Pipeline p = solid_pipeline(1);
    p.fs = [&fragments](const FSIn&) { fragments.fetch_add(1, std::memory_order_relaxed); return Vec3{1,1,1}; };
    Framebuffer fb(8,8);
    fb.clear({0,0,0,255});
    p.draw_mesh(quad,fb);
    CHECK(fragments.load() == 64); // no cracks and no duplicate hits on the shared diagonal

    Mesh cube = make_cube();
    ShaderUniforms u;
    u.model = rotate_y(0.3f) * scale({1.1f,0.8f,1.3f});
    u.view = look_at({1.8f,1.4f,2.4f},{0,0,0},{0,1,0});
    u.proj = perspective(0.9f, 1.25f, 0.1f, 50.0f);
    u.mvp = u.proj*u.view*u.model;
    Pipeline serial;
    serial.config.worker_threads=1;
    serial.vs=make_default_vs(u);
    serial.fs=make_textured_fs(u);
    Pipeline parallel=serial;
    parallel.config.worker_threads=4;
    Framebuffer a(160,128),b(160,128);
    a.clear(); b.clear();
    serial.draw_mesh(cube,a); parallel.draw_mesh(cube,b);
    CHECK(framebuffer_hash(a)==framebuffer_hash(b));
}

void test_shadow_and_msaa() {
    using namespace raster;
    Mesh cube=make_cube();
    ShadowMap shadow=render_shadow_map(cube,Mat4::identity(),64,64,2,false);
    CHECK(shadow.depth.size()==64u*64u);
    bool wrote=false;
    for (float d:shadow.depth) if (d<1.0f) { wrote=true; break; }
    CHECK(wrote);
    CHECK(shadow.visibility({0,0,-0.5f,1}) >= 0.0f && shadow.visibility({0,0,-0.5f,1}) <= 1.0f);

    Framebuffer msaa(1,1,4);
    msaa.color[0]={0,0,0,255}; msaa.color[1]={100,0,0,255};
    msaa.color[2]={200,0,0,255}; msaa.color[3]={100,0,0,255};
    msaa.depth[0]=0.8f; msaa.depth[1]=0.3f; msaa.depth[2]=0.5f; msaa.depth[3]=0.7f;
    Framebuffer resolved=resolve_multisampled(msaa);
    CHECK(resolved.color[0].r==126);
    check_near(resolved.depth[0],0.3f);
}

void test_validation_and_worker_exception() {
    using namespace raster;
    bool threw=false;
    try { Framebuffer invalid(std::numeric_limits<int>::max(),std::numeric_limits<int>::max(),8); }
    catch (const std::invalid_argument&) { threw=true; }
    CHECK(threw);

    Mesh full;
    full.vertices={{{-1,-1,0},{0,0,1},{}},{{1,-1,0},{0,0,1},{}},{{0,1,0},{0,0,1},{}}};
    full.indices={0,1,2};
    Pipeline p=solid_pipeline(4);
    p.fs=[](const FSIn&) -> Vec3 { throw std::runtime_error("shader failure"); };
    Framebuffer fb(128,128);
    fb.clear();
    threw=false;
    try { p.draw_mesh(full,fb); } catch (const std::runtime_error&) { threw=true; }
    CHECK(threw);
}


void test_obj_memory_loader() {
    using namespace raster;
    const std::string obj = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    Mesh mesh;
    std::string error;
    CHECK(load_obj_from_memory(obj, mesh, &error));
    CHECK(mesh.vertices.size() == 3);
    CHECK(mesh.indices.size() == 3);
    CHECK(error.empty());
    const Mesh previous = mesh;
    CHECK(!load_obj_from_memory("v nan 0 0\nf 1 1 1\n", mesh, &error));
    CHECK(!error.empty());
    CHECK(mesh.vertices.size() == previous.vertices.size());
    CHECK(mesh.indices == previous.indices);
}


void test_mirrored_transform_winding_and_tangent_handedness() {
    using namespace raster;
    ShaderUniforms uniforms;
    uniforms.model=scale({-1.0f,1.0f,1.0f});
    uniforms.mvp=uniforms.model;
    const VertexShader mirrored_vs=make_default_vs(uniforms);
    Vertex vertex;
    vertex.normal={0,0,1};
    vertex.tangent={1,0,0,1};
    const VSOut transformed=mirrored_vs(vertex);
    check_near(transformed.front_face_sign,-1.0f);
    check_near(transformed.tangent.w,-1.0f);
    check_near(dot(transformed.normal,transformed.tangent.xyz()),0.0f);
    const Vec3 transformed_bitangent=normalize(cross(transformed.normal,transformed.tangent.xyz()))
        *(transformed.tangent.w<0.0f?-1.0f:1.0f);
    check_near(transformed_bitangent.y,1.0f);

    Mesh triangle;
    triangle.vertices={
        {{-0.5f,-0.5f,0},{0,0,1},{0,0},{1,0,0,1}},
        {{0.0f,0.5f,0},{0,0,1},{0.5f,1},{1,0,0,1}},
        {{0.5f,-0.5f,0},{0,0,1},{1,0},{1,0,0,1}}
    };
    triangle.indices={0,1,2};
    auto render_count=[&](const VertexShader& shader) {
        Pipeline pipeline;
        pipeline.config.backface_cull=true;
        pipeline.config.worker_threads=1;
        pipeline.vs=shader;
        pipeline.fs=[](const FSIn&){return Vec3{1,1,1};};
        Framebuffer target(64,64);
        target.clear({0,0,0,255});
        pipeline.draw_mesh(triangle,target);
        size_t written=0;
        for (const Color& color:target.color) if (color.r>0) ++written;
        return written;
    };
    ShaderUniforms identity;
    identity.mvp=Mat4::identity();
    const size_t original_pixels=render_count(make_default_vs(identity));
    const size_t mirrored_pixels=render_count(mirrored_vs);
    CHECK(original_pixels>0u);
    CHECK(mirrored_pixels==original_pixels);
}

void test_obj_zero_normals_and_resource_limits() {
    using namespace raster;
    const std::string with_zero_normal=
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 0\nf 1//1 2//1 3//1\n";
    Mesh mesh;
    std::string error;
    CHECK(load_obj_from_memory(with_zero_normal,mesh,&error));
    CHECK(mesh.vertices.size()==3u);
    for (const Vertex& v:mesh.vertices) {
        check_near(v.normal.x,0.0f);
        check_near(v.normal.y,0.0f);
        check_near(v.normal.z,1.0f);
    }

    ObjLoadLimits limits;
    limits.max_input_bytes=32u;
    const Mesh previous=mesh;
    CHECK(!load_obj_from_memory(with_zero_normal,mesh,limits,&error));
    CHECK(!error.empty());
    CHECK(mesh.indices==previous.indices);

    limits=ObjLoadLimits{};
    limits.max_indices=2u;
    CHECK(!load_obj_from_memory("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n",mesh,limits,&error));
    CHECK(mesh.indices==previous.indices);

    limits=ObjLoadLimits{};
    limits.max_face_vertices=3u;
    const std::string quad=
        "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n";
    CHECK(!load_obj_from_memory(quad,mesh,limits,&error));
    CHECK(!error.empty());
}

void test_binary_mesh_shared_resource_limits() {
    using namespace raster;
    const auto path=std::filesystem::temp_directory_path()/"soft-raster-invalid-limit.rmesh";
    unsigned char header[20]={ 'R','S','M','H',1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
    const uint32_t too_many_vertices=static_cast<uint32_t>(kMaxMeshVertices+1u);
    for (unsigned i=0;i<4u;++i) header[8u+i]=static_cast<unsigned char>((too_many_vertices>>(i*8u))&0xffu);
    { std::ofstream output(path,std::ios::binary); output.write(reinterpret_cast<const char*>(header),sizeof(header)); }
    Mesh decoded;
    std::string error;
    CHECK(!load_mesh_binary(path.string(),decoded,&error));
    CHECK(error.find("shared supported limits")!=std::string::npos);
    std::error_code ec; std::filesystem::remove(path,ec);
}

void test_render_context_isolation_and_determinism() {
    using namespace raster;
    const Mesh mesh=make_uv_sphere(0.9f,48,24);
    RenderContext serial_context(1u);
    RenderContext parallel_context(4u);
    CHECK(serial_context.worker_count() == 1u);
    CHECK(parallel_context.worker_count() == 4u);
    auto render=[&](unsigned workers, RenderContext& context) {
        Pipeline pipeline=solid_pipeline(workers);
        pipeline.context=&context;
        pipeline.config.tile_size=8;
        pipeline.vs=[](const Vertex& v) {
            VSOut out; out.clip=Vec4(v.position,1.0f); out.world_pos=v.position;
            out.normal=v.normal; out.uv=v.uv; return out;
        };
        Framebuffer target(160,128);
        target.clear({3,5,7,255});
        pipeline.draw_mesh(mesh,target);
        return framebuffer_hash(target);
    };
    const uint64_t serial_hash=render(1u,serial_context);
    const uint64_t parallel_hash=render(4u,parallel_context);
    CHECK(serial_hash!=0u);
    CHECK(serial_hash==parallel_hash);
    CHECK(parallel_hash==render(4u,parallel_context));
}

void test_independent_render_contexts_can_run_concurrently() {
    using namespace raster;
    const Mesh mesh=make_uv_sphere(1.0f,40,20);
    RenderContext first_context(2u), second_context(3u);
    auto render=[&](RenderContext& context, Color clear) {
        Pipeline pipeline=solid_pipeline(0u);
        pipeline.context=&context;
        pipeline.config.tile_size=8;
        pipeline.vs=[](const Vertex& v) {
            VSOut out; out.clip=Vec4(v.position,1.0f); out.world_pos=v.position;
            out.normal=v.normal; out.uv=v.uv; return out;
        };
        Framebuffer target(192,160);
        target.clear(clear);
        pipeline.draw_mesh(mesh,target);
        return framebuffer_hash(target);
    };
    auto a=std::async(std::launch::async,[&]{return render(first_context,{1,2,3,255});});
    auto b=std::async(std::launch::async,[&]{return render(second_context,{3,2,1,255});});
    CHECK(a.get()!=0u);
    CHECK(b.get()!=0u);
}

void test_2d_line_clipping_utility() {
    using namespace raster;
    Vec2 a{-5,5},b{15,5};
    CHECK(clip_line_segment(a,b,0,0,10,10));
    check_near(a.x,0); check_near(a.y,5); check_near(b.x,10); check_near(b.y,5);
    Vec2 c{-2,-2},d{-1,12};
    CHECK(!clip_line_segment(c,d,0,0,10,10));
    Vec2 e{2,2},f{8,8};
    CHECK(clip_line_segment(e,f,0,0,10,10));
    check_near(e.x,2); check_near(f.y,8);
}
} // namespace

int main() {
    test_normal_matrix_and_shader_lifetime();
    test_mirrored_transform_winding_and_tangent_handedness();
    test_odd_mip_chain_and_cube_validation();
    test_obj_concave_negative_indices_and_failure_atomicity();
    test_top_left_coverage_and_parallel_determinism();
    test_shadow_and_msaa();
    test_validation_and_worker_exception();
    test_obj_memory_loader();
    test_obj_zero_normals_and_resource_limits();
    test_binary_mesh_shared_resource_limits();
    test_render_context_isolation_and_determinism();
    test_independent_render_contexts_can_run_concurrently();
    test_2d_line_clipping_utility();
    if (failures) {
        std::fprintf(stderr, "%d feature-test assertion(s) failed\n", failures);
        return 1;
    }
    std::puts("All feature tests passed");
    return 0;
}
