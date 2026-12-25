#include "raster/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <vector>
#include <filesystem>
#include <atomic>
#include <chrono>
#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace raster {
namespace {

void append_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xffu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xffu));
}
void append_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (unsigned s=0;s<32;s+=8) out.push_back(static_cast<uint8_t>((v >> s) & 0xffu));
}
void append_f32(std::vector<uint8_t>& out, float v) {
    uint32_t bits=0;
    static_assert(sizeof(bits)==sizeof(v), "32-bit floats required");
    std::memcpy(&bits,&v,sizeof(bits));
    append_u32(out,bits);
}
uint32_t read_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1])<<8u) |
           (static_cast<uint32_t>(p[2])<<16u) | (static_cast<uint32_t>(p[3])<<24u);
}
uint16_t read_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1])<<8u));
}
float read_f32(const uint8_t* p) {
    const uint32_t bits=read_u32(p);
    float value=0.0f;
    std::memcpy(&value,&bits,sizeof(value));
    return value;
}
uint32_t crc32(const uint8_t* data,size_t size) {
    uint32_t crc=0xffffffffu;
    for (size_t i=0;i<size;++i) {
        crc^=data[i];
        for (int bit=0;bit<8;++bit) crc=(crc>>1u)^(0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}
void set_error(std::string* out,const std::string& value) { if (out) *out=value; }
void append_string(std::vector<uint8_t>& out,const std::string& value) {
    append_u32(out,static_cast<uint32_t>(value.size()));
    out.insert(out.end(),value.begin(),value.end());
}
bool read_string(const std::vector<uint8_t>& data,size_t& offset,std::string& out) {
    if (offset>data.size()||data.size()-offset<4u) return false;
    const uint32_t length=read_u32(data.data()+offset); offset+=4u;
    if (length>4096u||length>data.size()-offset) return false;
    out.assign(reinterpret_cast<const char*>(data.data()+offset),length);
    offset+=length;
    return out.find('\0')==std::string::npos;
}

bool atomic_replace_file(const std::filesystem::path& temporary,const std::filesystem::path& destination,std::string* error) {
#if defined(_WIN32)
    if (!MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        set_error(error,"unable to atomically replace mesh asset (Win32 error "+std::to_string(GetLastError())+")");
        return false;
    }
#else
    std::error_code ec;
    std::filesystem::rename(temporary,destination,ec); // POSIX rename is atomic on the same volume.
    if (ec) { set_error(error,"unable to atomically replace mesh asset: "+ec.message()); return false; }
#endif
    return true;
}

} // namespace

MeshValidation validate_mesh(const Mesh& mesh,float area_epsilon) {
    MeshValidation result;
    if (!std::isfinite(area_epsilon)||area_epsilon<0.0f) {
        result.message="area_epsilon must be finite and non-negative";
        return result;
    }
    if (mesh.vertices.size()>kMaxMeshVertices||mesh.indices.size()>kMaxMeshIndices) {
        result.message="mesh exceeds the shared vertex/index resource limits";
        return result;
    }
    if (mesh.indices.size()%3u!=0u) {
        result.message="index count is not divisible by three";
        return result;
    }
    for (const Vertex& v:mesh.vertices) {
        if (!finite(v.position)||!finite(v.normal)||!finite(v.uv)||!finite(v.tangent)||!finite(v.color)) {
            ++result.non_finite_vertices;
            continue;
        }
        const float n2=dot(v.normal,v.normal);
        if (n2<=1.0e-12f||std::fabs(n2-1.0f)>2.0e-2f) ++result.invalid_normals;
        const Vec3 tangent=v.tangent.xyz();
        const float t2=dot(tangent,tangent);
        if (t2<=1.0e-12f||!std::isfinite(v.tangent.w)||std::fabs(std::fabs(v.tangent.w)-1.0f)>1.0e-3f)
            ++result.invalid_tangents;
        else if (n2>1.0e-12f&&std::fabs(dot(normalize(v.normal),normalize(tangent)))>2.0e-2f)
            ++result.non_orthogonal_tangents;
    }
    for (uint32_t i:mesh.indices) if (i>=mesh.vertices.size()) ++result.invalid_indices;
    if (result.non_finite_vertices||result.invalid_indices) {
        result.message="mesh contains non-finite vertex attributes or out-of-range indices";
        return result;
    }
    for (size_t i=0;i<mesh.indices.size();i+=3u) {
        const Vec3 a=mesh.vertices[mesh.indices[i]].position;
        const Vec3 b=mesh.vertices[mesh.indices[i+1u]].position;
        const Vec3 c=mesh.vertices[mesh.indices[i+2u]].position;
        const Vec3 n=cross(b-a,c-a);
        if (!finite(n)||dot(n,n)<=area_epsilon) ++result.degenerate_triangles;
    }
    if (result.invalid_normals||result.invalid_tangents||result.non_orthogonal_tangents) {
        result.message="mesh contains invalid normal/tangent frames";
        return result;
    }
    result.valid=true;
    result.message=result.degenerate_triangles?"valid structure; degenerate triangles detected":"valid";
    return result;
}

Bounds3 compute_bounds(const Mesh& mesh) {
    Bounds3 b;
    if (mesh.vertices.empty()) return b;
    b.minimum=b.maximum=mesh.vertices.front().position;
    if (!finite(b.minimum)) return Bounds3{};
    for (const Vertex& v:mesh.vertices) {
        if (!finite(v.position)) return Bounds3{};
        b.minimum.x=std::min(b.minimum.x,v.position.x); b.minimum.y=std::min(b.minimum.y,v.position.y); b.minimum.z=std::min(b.minimum.z,v.position.z);
        b.maximum.x=std::max(b.maximum.x,v.position.x); b.maximum.y=std::max(b.maximum.y,v.position.y); b.maximum.z=std::max(b.maximum.z,v.position.z);
    }
    b.center=(b.minimum+b.maximum)*0.5f;
    b.extent=(b.maximum-b.minimum)*0.5f;
    for (const Vertex& v:mesh.vertices) b.radius=std::max(b.radius,length(v.position-b.center));
    b.valid=true;
    return b;
}

void compute_vertex_normals(Mesh& mesh,bool preserve_existing) {
    if (mesh.indices.size()%3u!=0u) throw std::invalid_argument("normal generation requires triangle-list indices");
    for (uint32_t i:mesh.indices) if (i>=mesh.vertices.size()) throw std::invalid_argument("normal generation found an invalid index");
    std::vector<Vec3> sums(mesh.vertices.size(),Vec3{});
    for (size_t i=0;i<mesh.indices.size();i+=3u) {
        const uint32_t ia=mesh.indices[i],ib=mesh.indices[i+1u],ic=mesh.indices[i+2u];
        const Vec3 n=cross(mesh.vertices[ib].position-mesh.vertices[ia].position,
                           mesh.vertices[ic].position-mesh.vertices[ia].position);
        if (!finite(n)||dot(n,n)<=1.0e-20f) continue;
        sums[ia]+=n; sums[ib]+=n; sums[ic]+=n;
    }
    for (size_t i=0;i<mesh.vertices.size();++i) {
        if (preserve_existing&&finite(mesh.vertices[i].normal)&&dot(mesh.vertices[i].normal,mesh.vertices[i].normal)>1.0e-12f) {
            mesh.vertices[i].normal=normalize(mesh.vertices[i].normal);
        } else mesh.vertices[i].normal=normalize(sums[i]);
    }
}

void compute_tangents(Mesh& mesh) {
    if (mesh.indices.size()%3u!=0u) throw std::invalid_argument("tangent generation requires triangle-list indices");
    for (uint32_t i:mesh.indices) if (i>=mesh.vertices.size()) throw std::invalid_argument("tangent generation found an invalid index");
    std::vector<Vec3> tan(mesh.vertices.size(),Vec3{}),bitan(mesh.vertices.size(),Vec3{});
    for (size_t i=0;i<mesh.indices.size();i+=3u) {
        const uint32_t ids[3]={mesh.indices[i],mesh.indices[i+1u],mesh.indices[i+2u]};
        const Vertex& a=mesh.vertices[ids[0]]; const Vertex& b=mesh.vertices[ids[1]]; const Vertex& c=mesh.vertices[ids[2]];
        const Vec3 e1=b.position-a.position,e2=c.position-a.position;
        const Vec2 d1=b.uv-a.uv,d2=c.uv-a.uv;
        const float det=d1.x*d2.y-d1.y*d2.x;
        if (!std::isfinite(det)||std::fabs(det)<=1.0e-12f) continue;
        const float r=1.0f/det;
        const Vec3 t=(e1*d2.y-e2*d1.y)*r;
        const Vec3 bt=(e2*d1.x-e1*d2.x)*r;
        for (uint32_t id:ids) { tan[id]+=t; bitan[id]+=bt; }
    }
    for (size_t i=0;i<mesh.vertices.size();++i) {
        const Vec3 n=normalize(mesh.vertices[i].normal);
        Vec3 t=tan[i]-n*dot(n,tan[i]);
        if (dot(t,t)<=1.0e-16f||!finite(t)) {
            const Vec3 axis=std::fabs(n.z)<0.9f?Vec3{0,0,1}:Vec3{0,1,0};
            t=normalize(cross(axis,n));
        } else t=normalize(t);
        const float handed=dot(cross(n,t),bitan[i])<0.0f?-1.0f:1.0f;
        mesh.vertices[i].tangent={t.x,t.y,t.z,handed};
    }
}

Mesh make_plane(float width,float depth,unsigned sx,unsigned sz) {
    if (!std::isfinite(width)||!std::isfinite(depth)||width<=0.0f||depth<=0.0f||sx==0u||sz==0u||sx>2048u||sz>2048u)
        throw std::invalid_argument("invalid plane dimensions or subdivisions");
    const uint64_t count=static_cast<uint64_t>(sx+1u)*static_cast<uint64_t>(sz+1u);
    if (count>4000000u) throw std::length_error("plane exceeds vertex budget");
    Mesh m; m.vertices.reserve(static_cast<size_t>(count)); m.indices.reserve(static_cast<size_t>(sx)*sz*6u);
    for (unsigned z=0;z<=sz;++z) for (unsigned x=0;x<=sx;++x) {
        const float u=static_cast<float>(x)/static_cast<float>(sx),v=static_cast<float>(z)/static_cast<float>(sz);
        m.vertices.push_back({{(u-0.5f)*width,0.0f,(v-0.5f)*depth},{0,1,0},{u,v},{1,0,0,1}});
    }
    for (unsigned z=0;z<sz;++z) for (unsigned x=0;x<sx;++x) {
        const uint32_t a=z*(sx+1u)+x,b=a+1u,c=a+(sx+1u),d=c+1u;
        // Counter-clockwise from above, with +Y normals.
        m.indices.insert(m.indices.end(),{a,c,b,b,c,d});
    }
    compute_tangents(m);
    return m;
}

Mesh make_uv_sphere(float radius,unsigned segments,unsigned rings) {
    if (!std::isfinite(radius)||radius<=0.0f||segments<3u||rings<2u||segments>2048u||rings>2048u)
        throw std::invalid_argument("invalid sphere radius or tessellation");
    const uint64_t count=static_cast<uint64_t>(segments+1u)*static_cast<uint64_t>(rings+1u);
    if (count>4000000u) throw std::length_error("sphere exceeds vertex budget");
    Mesh m; m.vertices.reserve(static_cast<size_t>(count)); m.indices.reserve(static_cast<size_t>(segments)*rings*6u);
    for (unsigned y=0;y<=rings;++y) {
        const float v=static_cast<float>(y)/static_cast<float>(rings),phi=v*kPi;
        for (unsigned x=0;x<=segments;++x) {
            const float u=static_cast<float>(x)/static_cast<float>(segments),theta=u*2.0f*kPi;
            const Vec3 n{std::sin(phi)*std::cos(theta),std::cos(phi),std::sin(phi)*std::sin(theta)};
            m.vertices.push_back({n*radius,n,{u,v},{-std::sin(theta),0.0f,std::cos(theta),1.0f}});
        }
    }
    for (unsigned y=0;y<rings;++y) for (unsigned x=0;x<segments;++x) {
        const uint32_t a=y*(segments+1u)+x,b=a+1u,c=a+(segments+1u),d=c+1u;
        m.indices.insert(m.indices.end(),{a,b,c,b,d,c});
    }
    compute_tangents(m);
    return m;
}

Mesh make_torus(float major,float minor,unsigned major_segments,unsigned minor_segments) {
    if (!std::isfinite(major)||!std::isfinite(minor)||major<=0.0f||minor<=0.0f||minor>=major||
        major_segments<3u||minor_segments<3u||major_segments>2048u||minor_segments>2048u)
        throw std::invalid_argument("invalid torus radii or tessellation");
    const uint64_t count=static_cast<uint64_t>(major_segments+1u)*static_cast<uint64_t>(minor_segments+1u);
    if (count>4000000u) throw std::length_error("torus exceeds vertex budget");
    Mesh m; m.vertices.reserve(static_cast<size_t>(count)); m.indices.reserve(static_cast<size_t>(major_segments)*minor_segments*6u);
    for (unsigned y=0;y<=minor_segments;++y) {
        const float v=static_cast<float>(y)/static_cast<float>(minor_segments),phi=v*2.0f*kPi;
        for (unsigned x=0;x<=major_segments;++x) {
            const float u=static_cast<float>(x)/static_cast<float>(major_segments),theta=u*2.0f*kPi;
            const Vec3 n{std::cos(phi)*std::cos(theta),std::sin(phi),std::cos(phi)*std::sin(theta)};
            const Vec3 p{(major+minor*std::cos(phi))*std::cos(theta),minor*std::sin(phi),
                         (major+minor*std::cos(phi))*std::sin(theta)};
            m.vertices.push_back({p,n,{u,v},{-std::sin(theta),0.0f,std::cos(theta),1.0f}});
        }
    }
    for (unsigned y=0;y<minor_segments;++y) for (unsigned x=0;x<major_segments;++x) {
        const uint32_t a=y*(major_segments+1u)+x,b=a+1u,c=a+(major_segments+1u),d=c+1u;
        m.indices.insert(m.indices.end(),{a,c,b,b,c,d});
    }
    compute_tangents(m);
    return m;
}

bool save_mesh_binary(const std::string& path,const Mesh& mesh,std::string* error) {
    const MeshValidation check=validate_mesh(mesh);
    if (!check.valid||mesh.vertices.size()>kMaxMeshVertices||mesh.indices.size()>kMaxMeshIndices||
        mesh.vertices.size()>std::numeric_limits<uint32_t>::max()||mesh.indices.size()>std::numeric_limits<uint32_t>::max()) {
        set_error(error,"refusing to serialize invalid or oversized mesh: "+check.message); return false;
    }
    if (mesh.submeshes.size()>kMaxObjFaces||mesh.material_libraries.size()>kMaxObjMaterialLibraries) {
        set_error(error,"mesh metadata exceeds supported submesh/material-library limits"); return false;
    }
    for (const MeshSubmesh& sub:mesh.submeshes) {
        const uint64_t end=static_cast<uint64_t>(sub.first_index)+sub.index_count;
        if (sub.index_count%3u!=0u||end>mesh.indices.size()||sub.object_name.size()>4096u||
            sub.group_name.size()>4096u||sub.material_name.size()>4096u) {
            set_error(error,"mesh contains invalid or oversized submesh metadata"); return false;
        }
    }
    std::vector<uint8_t> payload;
    const uint64_t geometry_bytes=static_cast<uint64_t>(mesh.vertices.size())*64u+static_cast<uint64_t>(mesh.indices.size())*4u;
    if (geometry_bytes>kMaxMeshPayloadBytes) { set_error(error,"mesh payload exceeds the shared 512 MiB limit"); return false; }
    payload.reserve(static_cast<size_t>(geometry_bytes));
    for (const Vertex& v:mesh.vertices) {
        const float values[16]={v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,
                                v.uv.x,v.uv.y,v.tangent.x,v.tangent.y,v.tangent.z,v.tangent.w,
                                v.color.x,v.color.y,v.color.z,v.color.w};
        for (float value:values) append_f32(payload,value);
    }
    for (uint32_t index:mesh.indices) append_u32(payload,index);
    const size_t geometry_size=payload.size();
    append_u32(payload,static_cast<uint32_t>(mesh.submeshes.size()));
    for (const MeshSubmesh& sub:mesh.submeshes) {
        append_u32(payload,sub.first_index); append_u32(payload,sub.index_count);
        append_string(payload,sub.object_name); append_string(payload,sub.group_name); append_string(payload,sub.material_name);
    }
    append_u32(payload,static_cast<uint32_t>(mesh.material_libraries.size()));
    for (const std::string& library:mesh.material_libraries) {
        if (library.size()>4096u||library.find('\0')!=std::string::npos) {
            set_error(error,"material library path is invalid or exceeds 4096 bytes"); return false;
        }
        append_string(payload,library);
    }
    const size_t metadata_size=payload.size()-geometry_size;
    if (payload.size()>kMaxMeshPayloadBytes||metadata_size>4u*1024u*1024u) {
        set_error(error,"mesh payload/metadata exceeds supported limits"); return false;
    }
    std::vector<uint8_t> header{'R','S','M','H'};
    append_u16(header,3u); append_u16(header,0u);
    append_u32(header,static_cast<uint32_t>(mesh.vertices.size()));
    append_u32(header,static_cast<uint32_t>(mesh.indices.size()));
    append_u32(header,crc32(payload.data(),payload.size()));
    append_u32(header,static_cast<uint32_t>(metadata_size));

    static std::atomic<uint64_t> sequence{0u};
    const std::filesystem::path destination(path);
    const std::filesystem::path temporary=destination.parent_path() /
        (destination.filename().string()+".tmp."+std::to_string(sequence.fetch_add(1u,std::memory_order_relaxed)));
    {
        std::ofstream f(temporary,std::ios::binary|std::ios::trunc);
        if (!f) { set_error(error,"unable to open temporary mesh output: "+temporary.string()); return false; }
        f.write(reinterpret_cast<const char*>(header.data()),static_cast<std::streamsize>(header.size()));
        if (!payload.empty()) f.write(reinterpret_cast<const char*>(payload.data()),static_cast<std::streamsize>(payload.size()));
        f.flush();
        if (!f) {
            f.close(); std::error_code ignore; std::filesystem::remove(temporary,ignore);
            set_error(error,"failed while writing temporary mesh asset: "+temporary.string()); return false;
        }
    }
    if (!atomic_replace_file(temporary,destination,error)) {
        std::error_code ignore; std::filesystem::remove(temporary,ignore); return false;
    }
    if (error) error->clear();
    return true;
}

bool load_mesh_binary(const std::string& path,Mesh& out,std::string* error) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if (!f) { set_error(error,"unable to open mesh asset: "+path); return false; }
    const std::streamoff size=f.tellg();
    constexpr std::streamoff v1_header_size=20, v2_header_size=24;
    if (size<v1_header_size||size>static_cast<std::streamoff>(kMaxMeshPayloadBytes+4u*1024u*1024u+v2_header_size)) {
        set_error(error,"mesh asset has an invalid file size"); return false;
    }
    f.seekg(0);
    std::array<uint8_t,24> header{};
    f.read(reinterpret_cast<char*>(header.data()),v1_header_size);
    if (!f||std::memcmp(header.data(),"RSMH",4)!=0||read_u16(header.data()+6)!=0u) {
        set_error(error,"unsupported or corrupt RSMH header"); return false;
    }
    const uint16_t version=read_u16(header.data()+4);
    if (version != 1u && version != 2u && version != 3u) { set_error(error,"unsupported RSMH version"); return false; }
    if (version >= 2u) {
        f.read(reinterpret_cast<char*>(header.data()+20),4);
        if (!f) { set_error(error,"truncated RSMH v2 header"); return false; }
    }
    const uint32_t vc=read_u32(header.data()+8),ic=read_u32(header.data()+12),expected_crc=read_u32(header.data()+16);
    const uint32_t metadata_size=version>=2u?read_u32(header.data()+20):0u;
    const std::streamoff header_size=version>=2u?v2_header_size:v1_header_size;
    if (ic%3u!=0u||vc>kMaxMeshVertices||ic>kMaxMeshIndices||metadata_size>4u*1024u*1024u) {
        set_error(error,"mesh asset counts or metadata exceed shared supported limits"); return false;
    }
    const uint64_t geometry_size=static_cast<uint64_t>(vc)*(version>=3u?64u:48u)+static_cast<uint64_t>(ic)*4u;
    const uint64_t expected=geometry_size+metadata_size;
    if (expected>kMaxMeshPayloadBytes||expected!=static_cast<uint64_t>(size-header_size)) {
        set_error(error,"mesh asset payload size does not match header"); return false;
    }
    std::vector<uint8_t> payload(static_cast<size_t>(expected));
    if (!payload.empty()) f.read(reinterpret_cast<char*>(payload.data()),static_cast<std::streamsize>(payload.size()));
    if (!f||crc32(payload.data(),payload.size())!=expected_crc) { set_error(error,"mesh asset checksum mismatch or truncated payload"); return false; }
    Mesh candidate; candidate.vertices.resize(vc); candidate.indices.resize(ic);
    size_t offset=0;
    for (Vertex& v:candidate.vertices) {
        float values[16]{};
        const size_t value_count = version >= 3u ? 16u : 12u;
        for (size_t i=0;i<value_count;++i) { values[i]=read_f32(payload.data()+offset); offset+=4u; }
        v.position={values[0],values[1],values[2]}; v.normal={values[3],values[4],values[5]};
        v.uv={values[6],values[7]}; v.tangent={values[8],values[9],values[10],values[11]};
        if (version >= 3u) v.color={values[12],values[13],values[14],values[15]};
    }
    for (uint32_t& index:candidate.indices) { index=read_u32(payload.data()+offset); offset+=4u; }
    if (version>=2u) {
        if (offset>payload.size()||payload.size()-offset<4u) { set_error(error,"RSMH metadata is truncated"); return false; }
        const uint32_t submesh_count=read_u32(payload.data()+offset); offset+=4u;
        if (submesh_count>kMaxObjFaces) { set_error(error,"RSMH submesh count exceeds limit"); return false; }
        candidate.submeshes.reserve(submesh_count);
        for (uint32_t i=0;i<submesh_count;++i) {
            if (payload.size()-offset<8u) { set_error(error,"RSMH submesh entry is truncated"); return false; }
            MeshSubmesh sub; sub.first_index=read_u32(payload.data()+offset); offset+=4u;
            sub.index_count=read_u32(payload.data()+offset); offset+=4u;
            if (!read_string(payload,offset,sub.object_name)||!read_string(payload,offset,sub.group_name)||
                !read_string(payload,offset,sub.material_name)||sub.index_count%3u!=0u||
                static_cast<uint64_t>(sub.first_index)+sub.index_count>candidate.indices.size()) {
                set_error(error,"RSMH submesh metadata is invalid"); return false;
            }
            candidate.submeshes.push_back(std::move(sub));
        }
        if (payload.size()-offset<4u) { set_error(error,"RSMH material-library metadata is truncated"); return false; }
        const uint32_t library_count=read_u32(payload.data()+offset); offset+=4u;
        if (library_count>kMaxObjMaterialLibraries) { set_error(error,"RSMH material-library count exceeds limit"); return false; }
        candidate.material_libraries.reserve(library_count);
        for (uint32_t i=0;i<library_count;++i) {
            std::string library;
            if (!read_string(payload,offset,library)) { set_error(error,"RSMH material-library entry is invalid"); return false; }
            candidate.material_libraries.push_back(std::move(library));
        }
        if (offset!=payload.size()) { set_error(error,"RSMH metadata has trailing or unparsed bytes"); return false; }
    }
    const MeshValidation check=validate_mesh(candidate);
    if (!check.valid) { set_error(error,"decoded mesh is invalid: "+check.message); return false; }
    out=std::move(candidate); if (error) error->clear(); return true;
}

} // namespace raster
