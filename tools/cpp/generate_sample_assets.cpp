#include "raster/mesh.hpp"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace fs=std::filesystem;

static bool write(const fs::path& path,const raster::Mesh& mesh) {
    std::string error;
    if (!raster::save_mesh_binary(path.string(),mesh,&error)) {
        std::fprintf(stderr,"%s: %s\n",path.string().c_str(),error.c_str());
        return false;
    }
    std::printf("%-30s %8zu vertices %8zu triangles\n",path.filename().string().c_str(),mesh.vertices.size(),mesh.indices.size()/3u);
    return true;
}

int main(int argc,char** argv) {
    const fs::path out=argc>1?argv[1]:"assets/meshes";
    try { fs::create_directories(out); }
    catch (const fs::filesystem_error& e) { std::fprintf(stderr,"Cannot create output folder: %s\n",e.what()); return 1; }

    bool ok=true;
    ok=write(out/"sphere_256x128.rmesh",raster::make_uv_sphere(1.0f,256,128))&&ok;
    ok=write(out/"torus_256x64.rmesh",raster::make_torus(1.0f,0.28f,256,64))&&ok;
    ok=write(out/"plane_256x256.rmesh",raster::make_plane(20.0f,20.0f,256,256))&&ok;

    raster::Mesh terrain=raster::make_plane(32.0f,32.0f,384,384);
    for (raster::Vertex& v:terrain.vertices) {
        const float x=v.position.x,z=v.position.z;
        v.position.y=0.55f*std::sin(x*0.42f)*std::cos(z*0.37f)+
                     0.22f*std::sin(x*1.3f+z*0.7f)+0.08f*std::cos(z*2.1f-x*1.7f);
    }
    raster::compute_vertex_normals(terrain,false);
    raster::compute_tangents(terrain);
    ok=write(out/"terrain_384x384.rmesh",terrain)&&ok;
    return ok?0:1;
}
