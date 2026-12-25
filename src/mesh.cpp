#include "raster/mesh.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <filesystem>
#include <limits>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace raster {
namespace {

struct ObjKey {
    int position=-1,uv=-1,normal=-1,smoothing=0;
    bool operator==(const ObjKey& o) const noexcept {
        return position==o.position&&uv==o.uv&&normal==o.normal&&smoothing==o.smoothing;
    }
};
struct ObjKeyHash {
    size_t operator()(const ObjKey& k) const noexcept {
        size_t h=static_cast<size_t>(k.position+1);
        h=(h*16777619u)^static_cast<size_t>(k.uv+2);
        h=(h*16777619u)^static_cast<size_t>(k.normal+2);
        h=(h*16777619u)^static_cast<size_t>(k.smoothing);
        return h;
    }
};

bool parse_int(std::string_view s,int& value) {
    if (s.empty()) return false;
    const char* first=s.data();
    const char* last=first+s.size();
    auto result=std::from_chars(first,last,value);
    return result.ec==std::errc{}&&result.ptr==last&&value!=0;
}

bool resolve_index(int raw,size_t count,int& resolved) {
    if (raw==0||count>static_cast<size_t>(std::numeric_limits<int>::max())) return false;
    const int64_t idx=raw>0?static_cast<int64_t>(raw)-1:static_cast<int64_t>(count)+raw;
    if (idx<0||idx>=static_cast<int64_t>(count)) return false;
    resolved=static_cast<int>(idx);
    return true;
}

bool parse_face_token(const std::string& token,size_t pos_count,size_t uv_count,size_t normal_count,ObjKey& key) {
    const size_t first=token.find('/');
    const std::string_view sv(token);
    int raw=0;
    const std::string_view p=first==std::string::npos?sv:sv.substr(0,first);
    if (!parse_int(p,raw)||!resolve_index(raw,pos_count,key.position)) return false;
    if (first==std::string::npos) { key.uv=-1; key.normal=-1; return true; }
    const size_t second=token.find('/',first+1);
    const std::string_view t=second==std::string::npos?sv.substr(first+1):sv.substr(first+1,second-first-1);
    if (!t.empty()) {
        if (!parse_int(t,raw)||!resolve_index(raw,uv_count,key.uv)) return false;
    } else key.uv=-1;
    if (second==std::string::npos) { key.normal=-1; return true; }
    const std::string_view n=sv.substr(second+1);
    if (!n.empty()) {
        if (!parse_int(n,raw)||!resolve_index(raw,normal_count,key.normal)) return false;
    } else key.normal=-1;
    if (n.empty()&&t.empty()) return false;
    return token.find('/',second+1)==std::string::npos;
}

float cross2(Vec2 a,Vec2 b,Vec2 c) {
    return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
}

bool point_in_triangle(Vec2 p,Vec2 a,Vec2 b,Vec2 c,float orientation) {
    const float e0=cross2(a,b,p)*orientation;
    const float e1=cross2(b,c,p)*orientation;
    const float e2=cross2(c,a,p)*orientation;
    const float eps=1.0e-7f;
    return e0>=-eps&&e1>=-eps&&e2>=-eps;
}

/** Ear clipping after projection onto the polygon's dominant plane. */
bool triangulate_polygon(const std::vector<uint32_t>& face,const std::vector<Vertex>& vertices,
                         std::vector<uint32_t>& triangles) {
    if (face.size()<3) return false;
    if (face.size()==3) { triangles.insert(triangles.end(),face.begin(),face.end()); return true; }

    Vec3 newell{};
    for (size_t i=0;i<face.size();++i) {
        const Vec3 a=vertices[face[i]].position;
        const Vec3 b=vertices[face[(i+1)%face.size()]].position;
        newell.x+=(a.y-b.y)*(a.z+b.z);
        newell.y+=(a.z-b.z)*(a.x+b.x);
        newell.z+=(a.x-b.x)*(a.y+b.y);
    }
    const Vec3 absn{std::fabs(newell.x),std::fabs(newell.y),std::fabs(newell.z)};
    if (dot(absn,absn)<1.0e-16f) return false;
    int drop=absn.x>=absn.y&&absn.x>=absn.z?0:(absn.y>=absn.z?1:2);
    std::vector<Vec2> p(face.size());
    for (size_t i=0;i<face.size();++i) {
        const Vec3 v=vertices[face[i]].position;
        p[i]=drop==0?Vec2{v.y,v.z}:(drop==1?Vec2{v.x,v.z}:Vec2{v.x,v.y});
    }
    double signed_area=0.0;
    for (size_t i=0;i<p.size();++i) signed_area+=static_cast<double>(p[i].x)*p[(i+1)%p.size()].y-static_cast<double>(p[(i+1)%p.size()].x)*p[i].y;
    if (std::fabs(signed_area)<1.0e-12) return false;
    const float orientation=signed_area>0.0?1.0f:-1.0f;
    std::vector<size_t> remaining(face.size());
    for (size_t i=0;i<remaining.size();++i) remaining[i]=i;
    size_t guard=0;
    while (remaining.size()>3&&guard<face.size()*face.size()) {
        bool ear_found=false;
        for (size_t j=0;j<remaining.size();++j) {
            const size_t prev=remaining[(j+remaining.size()-1)%remaining.size()];
            const size_t curr=remaining[j];
            const size_t next=remaining[(j+1)%remaining.size()];
            if (cross2(p[prev],p[curr],p[next])*orientation<=1.0e-8f) continue;
            bool contains=false;
            for (size_t candidate:remaining) {
                if (candidate==prev||candidate==curr||candidate==next) continue;
                if (point_in_triangle(p[candidate],p[prev],p[curr],p[next],orientation)) { contains=true; break; }
            }
            if (contains) continue;
            triangles.push_back(face[prev]);
            triangles.push_back(face[curr]);
            triangles.push_back(face[next]);
            remaining.erase(remaining.begin()+static_cast<std::ptrdiff_t>(j));
            ear_found=true;
            break;
        }
        if (!ear_found) return false; // self-intersecting or degenerate polygon
        ++guard;
    }
    if (remaining.size()!=3) return false;
    triangles.push_back(face[remaining[0]]);
    triangles.push_back(face[remaining[1]]);
    triangles.push_back(face[remaining[2]]);
    return true;
}

} // namespace

Mesh make_cube() {
    struct Face { Vec3 n; Vec3 p[4]; };
    const float h=0.5f;
    const Face faces[6]={
        {{0,0,1},{{-h,-h,h},{h,-h,h},{h,h,h},{-h,h,h}}},
        {{0,0,-1},{{h,-h,-h},{-h,-h,-h},{-h,h,-h},{h,h,-h}}},
        {{1,0,0},{{h,-h,h},{h,-h,-h},{h,h,-h},{h,h,h}}},
        {{-1,0,0},{{-h,-h,-h},{-h,-h,h},{-h,h,h},{-h,h,-h}}},
        {{0,1,0},{{-h,h,h},{h,h,h},{h,h,-h},{-h,h,-h}}},
        {{0,-1,0},{{-h,-h,-h},{h,-h,-h},{h,-h,h},{-h,-h,h}}}
    };
    const Vec2 uvs[4]={{0,0},{1,0},{1,1},{0,1}};
    Mesh mesh;
    mesh.vertices.reserve(24); mesh.indices.reserve(36);
    for (const Face& face:faces) {
        const uint32_t base=static_cast<uint32_t>(mesh.vertices.size());
        for (int i=0;i<4;++i) mesh.vertices.push_back({face.p[i],face.n,uvs[i]});
        mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2,base,base+2,base+3});
    }
    compute_tangents(mesh);
    return mesh;
}

namespace {

bool read_obj_line(std::istream& input, std::string& line, size_t max_line_bytes,
                   size_t& consumed_bytes, size_t max_input_bytes, bool& too_long, bool& input_too_large) {
    line.clear(); too_long=false; input_too_large=false;
    std::streambuf* buffer=input.rdbuf();
    for (;;) {
        const auto ch=buffer->sbumpc();
        if (std::streambuf::traits_type::eq_int_type(ch,std::streambuf::traits_type::eof()))
            return !line.empty();
        ++consumed_bytes;
        if (consumed_bytes>max_input_bytes) { input_too_large=true; return false; }
        const char c=std::streambuf::traits_type::to_char_type(ch);
        if (c=='\n') return true;
        if (line.size()>=max_line_bytes) { too_long=true; return false; }
        line.push_back(c);
    }
}

bool parse_obj_stream(std::istream& input,const std::string& source,const ObjLoadLimits& requested_limits,Mesh& out,std::string* error) {
    auto fail=[&](const std::string& message) {
        if (error) *error=source.empty()?message:(source+": "+message);
        return false;
    };
    ObjLoadLimits limits=requested_limits;
    limits.max_input_bytes=std::min(limits.max_input_bytes,kMaxObjInputBytes);
    limits.max_line_bytes=std::min(limits.max_line_bytes,kMaxObjLineBytes);
    limits.max_lines=std::min(limits.max_lines,kMaxObjLines);
    limits.max_positions=std::min(limits.max_positions,kMaxObjPositions);
    limits.max_texcoords=std::min(limits.max_texcoords,kMaxObjTexcoords);
    limits.max_normals=std::min(limits.max_normals,kMaxObjNormals);
    limits.max_faces=std::min(limits.max_faces,kMaxObjFaces);
    limits.max_face_vertices=std::min(limits.max_face_vertices,kMaxObjFaceVertices);
    limits.max_unique_vertices=std::min(limits.max_unique_vertices,kMaxMeshVertices);
    limits.max_indices=std::min(limits.max_indices,kMaxMeshIndices);
    if (limits.max_line_bytes==0u||limits.max_lines==0u||limits.max_face_vertices<3u)
        return fail("OBJ limits are too small to parse any valid face");
    std::vector<Vec3> positions,normals;
    std::vector<Vec2> uvs;
    Mesh candidate;
    std::vector<bool> has_normal;
    std::unordered_map<ObjKey,uint32_t,ObjKeyHash> cache;
    std::string line;
    size_t line_number=0;
    int smoothing_group=0; // Wavefront OBJ defaults to smoothing off.
    int face_serial=1;
    size_t total_input_bytes=0;
    size_t face_count=0;
    std::string current_object,current_group,current_material;
    size_t active_submesh_start=0;
    auto close_submesh=[&]() {
        const size_t count=candidate.indices.size()-active_submesh_start;
        if (count>0u) {
            MeshSubmesh sub;
            sub.first_index=static_cast<uint32_t>(active_submesh_start);
            sub.index_count=static_cast<uint32_t>(count);
            sub.object_name=current_object; sub.group_name=current_group; sub.material_name=current_material;
            candidate.submeshes.push_back(std::move(sub));
            active_submesh_start=candidate.indices.size();
        }
    };
    while (true) {
        bool too_long=false,input_too_large=false;
        const bool have_line=read_obj_line(input,line,limits.max_line_bytes,total_input_bytes,limits.max_input_bytes,too_long,input_too_large);
        if (input_too_large) return fail("OBJ exceeds configured or absolute input-size limit");
        if (too_long) return fail("line exceeds configured or absolute OBJ line-size limit");
        if (!have_line) break;
        ++line_number;
        if (line_number>limits.max_lines) return fail("OBJ exceeds configured or absolute line-count limit");
        const size_t comment=line.find('#');
        if (comment!=std::string::npos) line.resize(comment);
        std::istringstream ss(line);
        std::string tag;
        if (!(ss>>tag)) continue;
        if (tag=="v") {
            Vec3 p;
            if (!(ss>>p.x>>p.y>>p.z)||!finite(p)) return fail("invalid vertex at line "+std::to_string(line_number));
            float w=1.0f;
            if (ss>>w) {
                if (!std::isfinite(w)||std::fabs(w)<=kEpsilon) return fail("invalid homogeneous vertex weight at line "+std::to_string(line_number));
                p=p/w;
            }
            if (positions.size()>=limits.max_positions) return fail("OBJ exceeds configured position-count limit");
            positions.push_back(p);
        } else if (tag=="vt") {
            Vec2 uv;
            if (!(ss>>uv.x>>uv.y)||!finite(uv)) return fail("invalid texture coordinate at line "+std::to_string(line_number));
            if (uvs.size()>=limits.max_texcoords) return fail("OBJ exceeds configured texture-coordinate limit");
            uvs.push_back(uv);
        } else if (tag=="vn") {
            Vec3 n;
            if (!(ss>>n.x>>n.y>>n.z)||!finite(n)) return fail("invalid normal at line "+std::to_string(line_number));
            if (normals.size()>=limits.max_normals) return fail("OBJ exceeds configured normal-count limit");
            normals.push_back(normalize(n));
        } else if (tag=="s") {
            std::string value;
            if (!(ss>>value)) return fail("missing smoothing-group value at line "+std::to_string(line_number));
            if (value=="off"||value=="0") smoothing_group=0;
            else if (value=="on") smoothing_group=1;
            else {
                int parsed=0;
                if (!parse_int(value,parsed)||parsed<0) return fail("invalid smoothing-group value at line "+std::to_string(line_number));
                smoothing_group=parsed;
            }
        } else if (tag=="o" || tag=="g" || tag=="usemtl") {
            close_submesh();
            std::string value;
            std::getline(ss,value);
            const size_t first=value.find_first_not_of(" \t\r");
            value=first==std::string::npos?std::string{}:value.substr(first);
            if (tag=="o") current_object=value;
            else if (tag=="g") current_group=value;
            else current_material=value;
        } else if (tag=="mtllib") {
            std::string library;
            while (ss>>std::quoted(library)) {
                if (candidate.material_libraries.size()>=kMaxObjMaterialLibraries)
                    return fail("OBJ exceeds material-library reference limit");
                candidate.material_libraries.push_back(library);
            }
        } else if (tag=="f") {
            if (face_serial==std::numeric_limits<int>::max()||face_count>=limits.max_faces) return fail("OBJ exceeds configured face-count limit");
            std::vector<uint32_t> face;
            std::string token;
            while (ss>>token) {
                if (face.size()>=limits.max_face_vertices) return fail("face exceeds configured vertex-count limit at line "+std::to_string(line_number));
                ObjKey key;
                if (!parse_face_token(token,positions.size(),uvs.size(),normals.size(),key))
                    return fail("invalid or out-of-range face index at line "+std::to_string(line_number));
                // A declared zero-length normal is semantically absent. Treat it as
                // missing so a geometric normal can be generated below.
                if (key.normal>=0) {
                    const Vec3 supplied=normals[static_cast<size_t>(key.normal)];
                    if (dot(supplied,supplied)<=1.0e-12f) key.normal=-1;
                }
                if (key.normal<0) key.smoothing=smoothing_group==0?-face_serial:smoothing_group;
                auto found=cache.find(key);
                if (found!=cache.end()) { face.push_back(found->second); continue; }
                if (candidate.vertices.size()>=limits.max_unique_vertices||candidate.vertices.size()>=std::numeric_limits<uint32_t>::max()) return fail("OBJ exceeds configured or absolute unique-vertex limit");
                Vertex vertex;
                vertex.position=positions[static_cast<size_t>(key.position)];
                if (key.uv>=0) vertex.uv=uvs[static_cast<size_t>(key.uv)];
                const bool has_n=key.normal>=0;
                if (has_n) vertex.normal=normals[static_cast<size_t>(key.normal)];
                const uint32_t index=static_cast<uint32_t>(candidate.vertices.size());
                candidate.vertices.push_back(vertex);
                has_normal.push_back(has_n);
                cache.emplace(key,index);
                face.push_back(index);
            }
            if (face.size()<3) return fail("face has fewer than three vertices at line "+std::to_string(line_number));
            // Each n-gon contributes exactly 3*(n-2) indices. Check the
            // remaining budget before ear clipping appends any output.
            const size_t remaining_index_budget=candidate.indices.size()<=limits.max_indices
                ? limits.max_indices-candidate.indices.size() : 0u;
            if (face.size()-2u>remaining_index_budget/3u)
                return fail("OBJ exceeds configured or absolute index-count limit");
            if (!triangulate_polygon(face,candidate.vertices,candidate.indices))
                return fail("cannot triangulate invalid/degenerate polygon at line "+std::to_string(line_number));
            ++face_serial;
            ++face_count;
        }
        // Object, group and material directives are preserved as submesh ranges;
        // MTL library references are retained for the higher-level asset loader.
    }
    if (!input.eof()&&input.fail()) return fail("I/O error while reading OBJ file");
    if (candidate.indices.empty()) return fail("OBJ contains no faces");
    close_submesh();

    std::vector<Vec3> generated(candidate.vertices.size(),Vec3{});
    for (size_t i=0;i<candidate.indices.size();i+=3) {
        const uint32_t ia=candidate.indices[i],ib=candidate.indices[i+1],ic=candidate.indices[i+2];
        const Vec3 n=cross(candidate.vertices[ib].position-candidate.vertices[ia].position,
                           candidate.vertices[ic].position-candidate.vertices[ia].position);
        if (dot(n,n)<=1.0e-16f) continue;
        if (!has_normal[ia]) generated[ia]+=n;
        if (!has_normal[ib]) generated[ib]+=n;
        if (!has_normal[ic]) generated[ic]+=n;
    }
    for (size_t i=0;i<candidate.vertices.size();++i) {
        if (!has_normal[i]) {
            candidate.vertices[i].normal=normalize(generated[i]);
            if (dot(candidate.vertices[i].normal,candidate.vertices[i].normal)<=1.0e-12f)
                return fail("cannot generate a valid normal for a degenerate OBJ vertex");
        }
    }
    compute_tangents(candidate);

    out=std::move(candidate);
    if (error) error->clear();
    return true;
}

} // namespace

bool load_obj(const std::string& path,Mesh& out,std::string* error) {
    return load_obj(path,out,ObjLoadLimits{},error);
}

bool load_obj(const std::string& path,Mesh& out,const ObjLoadLimits& limits,std::string* error) {
    std::error_code ec;
    const uintmax_t file_size=std::filesystem::file_size(path,ec);
    if (!ec&&file_size>limits.max_input_bytes) {
        if (error) *error="OBJ exceeds configured input-size limit: "+path;
        return false;
    }
    std::ifstream input(path);
    if (!input) {
        if (error) *error="unable to open OBJ file: "+path;
        return false;
    }
    return parse_obj_stream(input,path,limits,out,error);
}

bool load_obj_from_memory(std::string_view data,Mesh& out,std::string* error) {
    return load_obj_from_memory(data,out,ObjLoadLimits{},error);
}

bool load_obj_from_memory(std::string_view data,Mesh& out,const ObjLoadLimits& limits,std::string* error) {
    if (data.size()>limits.max_input_bytes) {
        if (error) *error="OBJ exceeds configured input-size limit";
        return false;
    }
    std::istringstream input{std::string(data)};
    return parse_obj_stream(input,"OBJ memory input",limits,out,error);
}

} // namespace raster
