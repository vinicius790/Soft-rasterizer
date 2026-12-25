#include "raster/camera.hpp"
#include "raster/material.hpp"
#include "raster/mesh.hpp"
#include "raster/scene.hpp"
#include "raster/texture.hpp"
#include <cmath>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
#include <cstdint>
#include <cstring>

namespace {
int failures=0;
void check(bool ok,const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
bool near(float a,float b,float epsilon=1.0e-4f) { return std::fabs(a-b)<=epsilon; }
void append_u32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned shift=0; shift<32u; shift+=8u) out.push_back(static_cast<uint8_t>((value>>shift)&0xffu));
}
void append_f32(std::vector<uint8_t>& out, float value) {
    uint32_t bits=0u;
    std::memcpy(&bits,&value,sizeof(bits));
    append_u32(out,bits);
}
uint32_t test_crc32(const uint8_t* data, size_t size) {
    uint32_t crc=0xffffffffu;
    for (size_t i=0;i<size;++i) {
        crc^=data[i];
        for (int bit=0;bit<8;++bit) crc=(crc>>1u)^(0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}
}

int main() {
    using namespace raster;

    Mesh cube=make_cube();
    check(validate_mesh(cube).valid, "procedural cube has a valid tangent basis");
    for (const Vertex& vertex:cube.vertices) {
        check(near(length(vertex.tangent.xyz()),1.0f,1.0e-3f), "cube unit tangent");
        check(std::fabs(dot(vertex.normal,vertex.tangent.xyz()))<1.0e-3f, "cube tangent is orthogonal to its face normal");
    }

    Mesh plane=make_plane(4.0f,2.0f,8,4);
    check(plane.vertices.size()==45u,"plane vertex count");
    check(plane.indices.size()==192u,"plane index count");
    check(validate_mesh(plane).valid,"generated plane validates");
    const Bounds3 bounds=compute_bounds(plane);
    check(bounds.valid&&near(bounds.minimum.x,-2.0f)&&near(bounds.maximum.z,1.0f),"plane bounds");
    for (const Vertex& v:plane.vertices) {
        check(near(length(v.normal),1.0f,1.0e-3f),"plane unit normal");
        check(near(length(v.tangent.xyz()),1.0f,1.0e-3f),"plane unit tangent");
        check(std::fabs(dot(v.normal,v.tangent.xyz()))<1.0e-3f,"plane tangent orthogonal to normal");
    }

    Mesh sphere=make_uv_sphere(1.5f,32,16);
    sphere.vertices[17].color={0.2f,0.4f,0.6f,0.8f};
    sphere.submeshes.push_back({0u, static_cast<uint32_t>(sphere.indices.size()), "sphere", "body", "polished"});
    sphere.material_libraries.push_back("materials/sphere.mtl");
    check(validate_mesh(sphere).valid,"sphere validates");
    check(sphere.indices.size()==32u*16u*6u,"sphere index count");
    Mesh torus=make_torus(1.0f,0.25f,24,12);
    check(validate_mesh(torus).valid,"torus validates");
    bool rejected=false;
    try { (void)make_uv_sphere(-1.0f,32,16); } catch (const std::invalid_argument&) { rejected=true; }
    check(rejected,"invalid primitive parameters rejected");

    const auto temp=std::filesystem::temp_directory_path()/"soft-raster-roundtrip.rmesh";
    std::string error;
    check(save_mesh_binary(temp.string(),sphere,&error),"binary mesh save");
    Mesh loaded;
    check(load_mesh_binary(temp.string(),loaded,&error),"binary mesh load");
    check(loaded.vertices.size()==sphere.vertices.size()&&loaded.indices==sphere.indices,"binary mesh round trip topology");
    check(loaded.submeshes.size()==1u && loaded.submeshes[0].object_name=="sphere" &&
          loaded.submeshes[0].group_name=="body" && loaded.submeshes[0].material_name=="polished",
          "RSMH v3 preserves submesh metadata");
    check(loaded.material_libraries==sphere.material_libraries, "RSMH v3 preserves material-library references");
    if (!loaded.vertices.empty()) {
        check(near(loaded.vertices[17].position.y,sphere.vertices[17].position.y),"binary mesh round trip float data");
        check(near(loaded.vertices[17].color.x,0.2f)&&near(loaded.vertices[17].color.w,0.8f),
              "RSMH v3 preserves linear RGBA vertex colors");
    }
    {
        std::fstream f(temp,std::ios::binary|std::ios::in|std::ios::out);
        f.seekp(25); char byte=0; f.read(&byte,1); f.seekp(25); byte=static_cast<char>(byte^0x7f); f.write(&byte,1);
    }
    Mesh keep=make_cube();
    const size_t keep_count=keep.vertices.size();
    check(!load_mesh_binary(temp.string(),keep,&error),"corrupt binary mesh rejected");
    check(keep.vertices.size()==keep_count,"failed asset load leaves output unchanged");
    std::error_code ec; std::filesystem::remove(temp,ec);

    // A small RSMH v2 fixture verifies backwards compatibility and the legacy
    // rule that vertices without a stored COLOR_0 load as opaque white.
    const auto v2_path=std::filesystem::temp_directory_path()/"soft-raster-v2-compat.rmesh";
    std::vector<uint8_t> v2_payload;
    const float v2_vertices[3][12] = {
        {-1.0f,-1.0f,0.0f, 0.0f,0.0f,1.0f, 0.0f,0.0f, 1.0f,0.0f,0.0f,1.0f},
        { 1.0f,-1.0f,0.0f, 0.0f,0.0f,1.0f, 1.0f,0.0f, 1.0f,0.0f,0.0f,1.0f},
        { 0.0f, 1.0f,0.0f, 0.0f,0.0f,1.0f, 0.5f,1.0f, 1.0f,0.0f,0.0f,1.0f}
    };
    for (const auto& vertex:v2_vertices) for (float value:vertex) append_f32(v2_payload,value);
    append_u32(v2_payload,0u); append_u32(v2_payload,1u); append_u32(v2_payload,2u);
    append_u32(v2_payload,0u); // zero submeshes
    append_u32(v2_payload,0u); // zero material libraries
    std::vector<uint8_t> v2_file{'R','S','M','H'};
    v2_file.push_back(2u); v2_file.push_back(0u); v2_file.push_back(0u); v2_file.push_back(0u);
    append_u32(v2_file,3u); append_u32(v2_file,3u);
    append_u32(v2_file,test_crc32(v2_payload.data(),v2_payload.size()));
    append_u32(v2_file,8u);
    v2_file.insert(v2_file.end(),v2_payload.begin(),v2_payload.end());
    { std::ofstream output(v2_path,std::ios::binary); output.write(reinterpret_cast<const char*>(v2_file.data()),static_cast<std::streamsize>(v2_file.size())); }
    Mesh v2_mesh;
    check(load_mesh_binary(v2_path.string(),v2_mesh,&error),"RSMH v2 legacy fixture loads");
    check(v2_mesh.vertices.size()==3u && near(v2_mesh.vertices[0].color.x,1.0f) && near(v2_mesh.vertices[0].color.w,1.0f),
          "RSMH v2 defaults missing vertex colors to opaque white");
    std::filesystem::remove(v2_path,ec);

    Camera camera;
    camera.position={0.0f,0.7f,5.0f}; camera.target={0,0,0};
    check(camera.validate(&error),"default perspective camera validates");
    check(camera.projection_matrix(16.0f/9.0f)(0,0)>0.0f,"perspective projection matrix");
    camera.projection_type=ProjectionType::Orthographic;
    check(camera.projection_matrix(1.0f)(0,0)>0.0f,"orthographic projection matrix");
    camera.position=camera.target;
    check(!camera.validate(&error),"degenerate camera rejected");
    camera.position={0.0f,0.7f,5.0f}; camera.target={0,0,0};

    // Validate every checked-in, high-density binary sample asset through the public loader.
    const std::filesystem::path source_root=RASTER_SOURCE_DIR;
    const struct AssetExpectation { const char* name; size_t vertices; size_t triangles; } assets[]={
        {"plane_256x256.rmesh",66049u,131072u},
        {"sphere_256x128.rmesh",33153u,65536u},
        {"terrain_384x384.rmesh",148225u,294912u},
        {"torus_256x64.rmesh",16705u,32768u}
    };
    for (const AssetExpectation& expected:assets) {
        Mesh baked;
        const auto path=source_root/"assets"/"meshes"/expected.name;
        check(load_mesh_binary(path.string(),baked,&error),"checked-in binary asset loads");
        check(baked.vertices.size()==expected.vertices&&baked.indices.size()/3u==expected.triangles,
              "checked-in binary asset topology matches manifest");
        check(validate_mesh(baked).valid,"checked-in binary asset validates");
    }

    Mesh obj_mesh;
    check(load_obj((source_root/"assets"/"cube.obj").string(),obj_mesh,&error),"checked-in OBJ sample loads");
    check(validate_mesh(obj_mesh).valid,"checked-in OBJ sample validates");

    const char* material_names[]={"rust_metal","blue_enamel","oak_wood","glazed_ceramic","fine_concrete"};
    const struct MapExpectation { const char* filename; TextureColorSpace color_space; } map_expectations[]={
        {"base_color_srgb.png",TextureColorSpace::SRGB},
        {"normal_linear.png",TextureColorSpace::Linear},
        {"metallic_roughness_linear.png",TextureColorSpace::Linear},
        {"occlusion_linear.png",TextureColorSpace::Linear},
        {"emissive_srgb.png",TextureColorSpace::SRGB}
    };
    for (const char* material_name:material_names) for (const MapExpectation& expected:map_expectations) {
        Texture loaded_texture;
        const auto path=source_root/"assets"/"materials"/material_name/expected.filename;
        check(load_png_texture(path.string(),loaded_texture,expected.color_space),"checked-in PBR texture loads");
        check(!loaded_texture.empty()&&loaded_texture.width()==1024&&loaded_texture.height()==1024,
              "checked-in PBR texture has expected dimensions");
    }

    const uint8_t linear_pixel[3]={128,128,128};
    const Texture srgb=Texture::from_rgb8(1,1,linear_pixel,3);
    const Texture linear=Texture::from_rgb8_linear(1,1,linear_pixel,3);
    check(srgb.mips.front().rgb[0].x<0.25f,"sRGB input decoded to linear light");
    check(linear.mips.front().rgb[0].x>0.49f&&linear.mips.front().rgb[0].x<0.51f,"linear data texture bypasses sRGB decoding");

    const uint8_t alpha_pixels[] = {255,0,0,0, 0,255,0,255};
    const Texture alpha_texture = Texture::from_rgb8(2,1,alpha_pixels,4);
    check(!alpha_texture.mips.front().alpha.empty() && alpha_texture.mips.back().alpha.size()==1u,
          "RGBA texture retains alpha through mip generation");
    check(alpha_texture.mips.back().rgb[0].y > 0.99f && alpha_texture.mips.back().rgb[0].x < 0.01f,
          "alpha-aware mip generation filters color in premultiplied space");

    const uint8_t filter_pixels[] = {0,0,0, 255,255,255};
    Texture filtered_texture = Texture::from_rgb8_linear(2,1,filter_pixels,3);
    filtered_texture.mag_filter = TextureFilter::Nearest;
    const Vec3 nearest_sample = filtered_texture.sample(0.375f,0.5f,0.0f);
    filtered_texture.mag_filter = TextureFilter::Linear;
    const Vec3 linear_sample = filtered_texture.sample(0.375f,0.5f,0.0f);
    check(nearest_sample.x < 0.01f && linear_sample.x > 0.20f && linear_sample.x < 0.30f,
          "texture magnification supports nearest and linear filtering");
    filtered_texture.min_filter = TextureFilter::Nearest;
    filtered_texture.mip_filter = MipFilter::None;
    const Vec3 no_mip_sample = filtered_texture.sample(0.375f,0.5f,1.0f);
    filtered_texture.mip_filter = MipFilter::Nearest;
    const Vec3 nearest_mip_sample = filtered_texture.sample(0.375f,0.5f,1.0f);
    check(no_mip_sample.x < 0.01f && nearest_mip_sample.x > 0.20f,
          "texture minification honors mip selection mode");

    CubeMap environment;
    std::array<uint8_t,48> environment_pixels{};
    for (size_t i=0;i<16u;++i) {
        environment_pixels[i*3u]=128u; environment_pixels[i*3u+1u]=160u; environment_pixels[i*3u+2u]=192u;
    }
    for (Texture& face:environment.faces) face=Texture::from_rgb8_linear(4,4,environment_pixels.data(),3);
    environment.build_mipmaps_seamless();
    check(environment.complete(), "seamless environment cubemap mip chain validates");
    const CubeMap diffuse_ibl = make_diffuse_irradiance_cubemap(environment,4,32);
    const CubeMap specular_ibl = make_ggx_prefiltered_cubemap(environment,4,32);
    check(diffuse_ibl.complete() && diffuse_ibl.faces[0].mips.size()==1u, "diffuse irradiance cubemap is complete");
    check(specular_ibl.complete() && specular_ibl.faces[0].mips.size()==3u, "GGX specular prefilter creates complete roughness mip chain");
    const Vec3 ibl_probe = specular_ibl.sample(normalize(Vec3{1,1,1}),1.0f);
    check(near(ibl_probe.x,128.0f/255.0f,2.0e-2f)&&near(ibl_probe.y,160.0f/255.0f,2.0e-2f),
          "constant environment remains stable across GGX prefilter levels");
    const Texture brdf_lut = make_brdf_integration_lut(16,64);
    bool lut_finite = !brdf_lut.empty() && brdf_lut.width()==16 && brdf_lut.height()==16;
    for (const Vec3 value : brdf_lut.mips.front().rgb)
        lut_finite = lut_finite && finite(value) && value.x>=0.0f && value.y>=0.0f && value.x<=1.0f && value.y<=1.0f;
    check(lut_finite,"split-sum GGX BRDF integration LUT contains finite bounded scale/bias values");

    Framebuffer hdr_fb(32,32,2);
    hdr_fb.enable_hdr(ToneMapper::ACES,0.0f);
    hdr_fb.hdr_color[0]={4.0f,2.0f,0.5f}; hdr_fb.hdr_color[1]={2.0f,1.0f,0.25f};
    const Framebuffer hdr_resolved=resolve_multisampled(hdr_fb);
    check(hdr_resolved.hdr_enabled,"MSAA resolve preserves HDR storage");
    check(near(hdr_resolved.hdr_color[0].x,3.0f)&&near(hdr_resolved.hdr_color[0].y,1.5f),"MSAA resolves linear HDR samples");
    const auto hdr_path=std::filesystem::temp_directory_path()/"soft-raster-hdr-test.png";
    check(write_png(hdr_resolved,hdr_path.string()),"HDR tone-mapped PNG export");
    std::error_code hdr_ec; std::filesystem::remove(hdr_path,hdr_ec);

    PbrMaterial material;
    material.base_color_factor={0.8f,0.3f,0.1f,1.0f}; material.metallic=0.4f; material.roughness=0.3f;
    PbrLighting lighting;
    lighting.environment = &specular_ibl;
    lighting.diffuse_environment = &diffuse_ibl;
    lighting.brdf_lut = &brdf_lut;
    lighting.camera_position={0,0,3};
    lighting.ambient_irradiance={0.05f,0.05f,0.05f};
    lighting.directional.push_back({{0,0,1},{1,1,1},2.0f});
    lighting.point.push_back({{0,0,2},{0.5f,0.7f,1.0f},10.0f,5.0f});
    const FragmentShader pbr=make_pbr_fs(material,lighting);
    FSIn fragment; fragment.normal={0,0,1}; fragment.world_pos={0,0,0}; fragment.tangent={1,0,0,1};
    const Vec3 shade=pbr(fragment);
    check(finite(shade)&&shade.x>0.0f&&shade.y>0.0f,"PBR shader returns finite illuminated color with split-sum IBL");
    lighting.point.resize(257u);
    rejected=false;
    try { (void)make_pbr_fs(material,lighting); } catch (const std::invalid_argument&) { rejected=true; }
    check(rejected,"excessive light count rejected");
    material.roughness=0.0f;
    check(!validate_pbr_material(material,&error),"invalid material roughness rejected");
    material.roughness=0.3f;

    Scene scene;
    scene.ambient_irradiance={0.08f,0.08f,0.08f};
    scene.directional_lights.push_back({{0,1,1},{1,1,1},1.5f});
    auto sphere_ptr=std::make_shared<Mesh>(make_uv_sphere(0.9f,24,12));
    SceneObject object; object.mesh=sphere_ptr; object.material=material;
    scene.add_object(object);
    SceneObject hidden=object; hidden.visible=false; scene.add_object(hidden);
    SceneObject partly_visible=object; partly_visible.model=translate({3.1f,0.0f,0.0f}); scene.add_object(partly_visible);
    SceneObject outside=object; outside.model=translate({1000.0f,0.0f,0.0f}); scene.add_object(outside);
    Framebuffer framebuffer(160,120,1);
    SceneRenderOptions options; options.pipeline.worker_threads=1;
    const SceneRenderStats stats=render_scene(scene,camera,framebuffer,options);
    check(stats.submitted_objects==4u&&stats.rendered_objects==2u&&stats.skipped_objects==2u,"scene submission, visibility and frustum culling stats");
    check(stats.frustum_culled_objects==1u,"objects outside the camera frustum are culled");
    check(stats.submitted_triangles==2u*(sphere_ptr->indices.size()/3u),"scene triangle accounting includes visible and intersecting objects");
    check(framebuffer_hash(framebuffer)!=0u,"scene renderer writes framebuffer");

    auto cube_ptr = std::make_shared<Mesh>(make_cube());
    Scene lod_scene;
    SceneObject lod_object;
    lod_object.mesh = sphere_ptr;
    lod_object.lods.push_back({4.0f, cube_ptr});
    lod_scene.add_object(lod_object);
    Framebuffer lod_framebuffer(160,120,1);
    const SceneRenderStats lod_stats = render_scene(lod_scene, camera, lod_framebuffer, options);
    check(lod_stats.lod_selected_objects == 1u, "distance-based LOD selected beyond threshold");
    check(lod_stats.submitted_triangles == cube_ptr->indices.size()/3u, "scene triangle statistics use selected LOD geometry");
    SceneObject invalid_lod = lod_object;
    invalid_lod.lods.push_back({3.0f, sphere_ptr});
    rejected = false;
    try { lod_scene.add_object(invalid_lod); } catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "non-monotonic LOD thresholds are rejected");

    options.frustum_culling=false;
    const SceneRenderStats uncull_stats=render_scene(scene,camera,framebuffer,options);
    check(uncull_stats.frustum_culled_objects==0u&&uncull_stats.rendered_objects==3u,"frustum culling can be disabled without changing visibility filters");
    options.frustum_culling=true;
    PipelineConfig shadow_config; shadow_config.worker_threads=1;
    scene.objects[0].layer_mask=0x2u;
    const ShadowMap filtered_shadow=render_scene_shadow_map(scene,Mat4::identity(),96,96,shadow_config,0x1u);
    bool filtered_shadow_written=false;
    for (float depth:filtered_shadow.depth) if (depth<1.0f) { filtered_shadow_written=true; break; }
    check(!filtered_shadow_written,"scene shadow pass respects layer mask");
    const ShadowMap scene_shadow=render_scene_shadow_map(scene,Mat4::identity(),96,96,shadow_config,0x2u);
    bool shadow_written=false;
    for (float depth:scene_shadow.depth) if (depth<1.0f) { shadow_written=true; break; }
    check(shadow_written,"scene shadow pass writes selected-layer depth values");

    if (failures) { std::cerr << failures << " professional renderer checks failed\n"; return 1; }
    std::cout << "Professional renderer systems: all checks passed\n";
    return 0;
}
