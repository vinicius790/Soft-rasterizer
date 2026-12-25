#include "raster/gltf.hpp"
#include "raster/mesh.hpp"
#include "internal/minijson.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

namespace raster {
namespace {
using detail::JsonValue;
using Bytes = std::vector<uint8_t>;
constexpr uint32_t kGlbMagic=0x46546c67u;
constexpr uint32_t kGlbJson=0x4e4f534au;
constexpr uint32_t kGlbBin=0x004e4942u;

void set_error(std::string* out,const std::string& message) { if (out) *out=message; }
bool as_u32(const JsonValue* v,uint32_t& out) { return detail::json_u32(v,out); }
const JsonValue* array_at(const JsonValue* v,size_t i) { return v?v->at(i):nullptr; }
std::vector<float> number_array(const JsonValue* value,size_t expected,const std::vector<float>& fallback,bool& ok) {
    std::vector<float> result=fallback; ok=true;
    if (!value) return result;
    if (value->size()!=expected) { ok=false; return {}; }
    result.clear(); result.reserve(expected);
    for (size_t i=0;i<expected;++i) {
        double n=0.0;
        if (!array_at(value,i)->number(n)||!std::isfinite(n)||std::fabs(n)>std::numeric_limits<float>::max()) { ok=false; return {}; }
        result.push_back(static_cast<float>(n));
    }
    return result;
}

bool read_file(const std::filesystem::path& path,size_t limit,Bytes& bytes,std::string* error) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) { set_error(error,"unable to open resource: "+path.string()); return false; }
    const std::streamoff length=file.tellg();
    if (length<0||static_cast<uint64_t>(length)>limit) { set_error(error,"resource exceeds configured size limit: "+path.string()); return false; }
    bytes.resize(static_cast<size_t>(length)); file.seekg(0);
    if (!bytes.empty()) file.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if (!file) { set_error(error,"failed to read resource: "+path.string()); return false; }
    return true;
}

bool percent_decode(const std::string& input,std::string& output) {
    output.clear(); output.reserve(input.size());
    auto hex=[](char c)->int { if(c>='0'&&c<='9')return c-'0'; if(c>='a'&&c<='f')return c-'a'+10; if(c>='A'&&c<='F')return c-'A'+10; return -1; };
    for (size_t i=0;i<input.size();++i) {
        if (input[i]=='%') {
            if (i+2u>=input.size()) return false;
            const int a=hex(input[i+1u]),b=hex(input[i+2u]); if(a<0||b<0) return false;
            const char value=static_cast<char>((a<<4)|b); if(value=='\0') return false;
            output.push_back(value); i+=2u;
        } else output.push_back(input[i]);
    }
    return true;
}

bool decode_base64(const std::string& input,Bytes& output,size_t limit) {
    static const std::array<int8_t,256> table=[] {
        std::array<int8_t,256> t{}; t.fill(-1);
        const char* alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i=0;i<64;++i) t[static_cast<unsigned char>(alphabet[i])]=static_cast<int8_t>(i);
        return t;
    }();
    output.clear(); output.reserve(std::min(limit,input.size()*3u/4u));
    uint32_t accumulator=0; unsigned bits=0;
    for (char raw:input) {
        const unsigned char c=static_cast<unsigned char>(raw);
        if (c=='=') break;
        const int value=table[c]; if (value<0) { if(c==' '||c=='\r'||c=='\n'||c=='\t') continue; return false; }
        accumulator=(accumulator<<6u)|static_cast<uint32_t>(value); bits+=6u;
        if (bits>=8u) {
            bits-=8u; output.push_back(static_cast<uint8_t>((accumulator>>bits)&0xffu));
            if (output.size()>limit) return false;
        }
    }
    return true;
}

bool resolve_uri(const std::filesystem::path& base,const std::string& uri,bool allow_external,
                 size_t limit,Bytes& bytes,std::string* error) {
    if (uri.rfind("data:",0)==0) {
        const size_t comma=uri.find(',');
        if (comma==std::string::npos||uri.substr(0,comma).find(";base64")==std::string::npos) {
            set_error(error,"only base64 data URIs are supported"); return false;
        }
        if (!decode_base64(uri.substr(comma+1u),bytes,limit)) { set_error(error,"invalid or oversized base64 data URI"); return false; }
        return true;
    }
    if (!allow_external) { set_error(error,"external glTF resources are disabled by load options"); return false; }
    if (uri.empty()||uri.find(':')!=std::string::npos||uri.find('?')!=std::string::npos||uri.find('#')!=std::string::npos) {
        set_error(error,"remote, absolute or decorated resource URI is not allowed: "+uri); return false;
    }
    std::string decoded;
    if (!percent_decode(uri,decoded)) { set_error(error,"invalid percent-encoded resource URI"); return false; }
    const std::filesystem::path relative=std::filesystem::u8path(decoded);
    if (relative.is_absolute()||relative.has_root_name()) { set_error(error,"absolute resource paths are not allowed"); return false; }
    for (const auto& part:relative) if (part=="..") { set_error(error,"resource path traversal is not allowed"); return false; }
    std::error_code ec;
    const auto canonical_base=std::filesystem::canonical(base,ec);
    if (ec) { set_error(error,"unable to canonicalize glTF resource directory"); return false; }
    const auto canonical_file=std::filesystem::canonical(canonical_base/relative,ec);
    if (ec) { set_error(error,"unable to resolve glTF resource: "+decoded); return false; }
    const auto relation=canonical_file.lexically_relative(canonical_base);
    if (relation.empty()||relation.is_absolute()||*relation.begin()=="..") {
        set_error(error,"resource escapes the glTF directory sandbox: "+decoded); return false;
    }
    return read_file(canonical_file,limit,bytes,error);
}

bool read_u32_le(const Bytes& b,size_t offset,uint32_t& value) {
    if (offset>b.size()||b.size()-offset<4u) return false;
    value=static_cast<uint32_t>(b[offset])|(static_cast<uint32_t>(b[offset+1u])<<8u)|
          (static_cast<uint32_t>(b[offset+2u])<<16u)|(static_cast<uint32_t>(b[offset+3u])<<24u);
    return true;
}

struct BufferView { uint32_t buffer=0; size_t offset=0,length=0,stride=0; };
struct BufferData { Bytes bytes; };

bool get_buffer_view(const JsonValue& root,uint32_t view_index,const std::vector<BufferData>& buffers,
                     BufferView& view,std::string* error) {
    const JsonValue* views=root.get("bufferViews"); const JsonValue* item=array_at(views,view_index);
    if (!item||!as_u32(item->get("buffer"),view.buffer)) { set_error(error,"invalid bufferView.buffer"); return false; }
    uint32_t offset=0,length=0,stride=0;
    if (item->get("byteOffset")&&!as_u32(item->get("byteOffset"),offset)) { set_error(error,"invalid bufferView.byteOffset"); return false; }
    if (!as_u32(item->get("byteLength"),length)) { set_error(error,"invalid bufferView.byteLength"); return false; }
    if (item->get("byteStride")&&!as_u32(item->get("byteStride"),stride)) { set_error(error,"invalid bufferView.byteStride"); return false; }
    if (view.buffer>=buffers.size()||static_cast<uint64_t>(offset)+length>buffers[view.buffer].bytes.size()||
        (stride!=0u&&(stride<4u||stride>252u))) { set_error(error,"bufferView range or stride is invalid"); return false; }
    view.offset=offset; view.length=length; view.stride=stride; return true;
}

size_t component_size(uint32_t component) {
    switch(component) { case 5120:case 5121:return 1u; case 5122:case 5123:return 2u; case 5125:case 5126:return 4u; default:return 0u; }
}
size_t type_components(const std::string& type) {
    if (type == "SCALAR") return 1u;
    if (type == "VEC2") return 2u;
    if (type == "VEC3") return 3u;
    if (type == "VEC4") return 4u;
    if (type == "MAT2") return 4u;
    if (type == "MAT3") return 9u;
    if (type == "MAT4") return 16u;
    return 0u;
}
float decode_component(const uint8_t* ptr,uint32_t component,bool normalized) {
    switch(component) {
      case 5120: { int8_t v=0; std::memcpy(&v,ptr,1u); return normalized?std::max(-1.0f,static_cast<float>(v)/127.0f):static_cast<float>(v); }
      case 5121: { uint8_t v=*ptr; return normalized?static_cast<float>(v)/255.0f:static_cast<float>(v); }
      case 5122: { int16_t v=0; std::memcpy(&v,ptr,2u); return normalized?std::max(-1.0f,static_cast<float>(v)/32767.0f):static_cast<float>(v); }
      case 5123: { uint16_t v=0; std::memcpy(&v,ptr,2u); return normalized?static_cast<float>(v)/65535.0f:static_cast<float>(v); }
      case 5125: { uint32_t v=0; std::memcpy(&v,ptr,4u); return normalized?static_cast<float>(static_cast<double>(v)/4294967295.0):static_cast<float>(v); }
      case 5126: { float v=0; std::memcpy(&v,ptr,4u); return v; }
      default:return 0.0f;
    }
}

bool view_slice(const JsonValue& root,const std::vector<BufferData>& buffers,uint32_t index,
                size_t byte_offset,size_t byte_count,const uint8_t*& ptr,std::string* error) {
    BufferView view;
    if (!get_buffer_view(root,index,buffers,view,error)) return false;
    if (byte_offset>view.length||byte_count>view.length-byte_offset) { set_error(error,"bufferView slice exceeds declared length"); return false; }
    ptr=buffers[view.buffer].bytes.data()+view.offset+byte_offset; return true;
}

bool decode_accessor(const JsonValue& root,const std::vector<BufferData>& buffers,uint32_t accessor_index,
                     std::vector<float>& result,size_t& count,size_t expected_components,std::string* error) {
    const JsonValue* accessors=root.get("accessors"); const JsonValue* accessor=array_at(accessors,accessor_index);
    if (!accessor) { set_error(error,"accessor index is out of range"); return false; }
    uint32_t component=0; uint64_t count64=0;
    if (!as_u32(accessor->get("componentType"),component)||!accessor->get("count")||!accessor->get("count")->integer(count64)||
        count64>kMaxMeshIndices||count64>std::numeric_limits<size_t>::max()) { set_error(error,"accessor component type or count is invalid"); return false; }
    count=static_cast<size_t>(count64);
    const std::string type=detail::json_string(accessor->get("type"));
    const size_t components=type_components(type),unit=component_size(component);
    if (components==0u||components!=expected_components||unit==0u||count>kMaxMeshVertices||
        count>std::numeric_limits<size_t>::max()/components) { set_error(error,"accessor shape, component type or count is unsupported"); return false; }
    bool normalized=false; if (accessor->get("normalized")&&!accessor->get("normalized")->boolean(normalized)) { set_error(error,"accessor.normalized must be boolean"); return false; }
    if (component==5126u&&normalized) { set_error(error,"FLOAT accessors cannot be normalized"); return false; }
    const size_t element_size=unit*components;
    result.assign(count*components,0.0f);
    if (accessor->get("bufferView")) {
        uint32_t view_index=0,offset=0;
        if (!as_u32(accessor->get("bufferView"),view_index)) { set_error(error,"invalid accessor.bufferView"); return false; }
        if (accessor->get("byteOffset")&&!as_u32(accessor->get("byteOffset"),offset)) { set_error(error,"invalid accessor.byteOffset"); return false; }
        BufferView view; if (!get_buffer_view(root,view_index,buffers,view,error)) return false;
        const size_t stride=view.stride?view.stride:element_size;
        if (stride<element_size||offset>view.length||(count>0u&&(count-1u)>(std::numeric_limits<size_t>::max()-element_size)/stride)) {
            set_error(error,"accessor byte stride/offset overflow"); return false;
        }
        const size_t required=count==0u?0u:(count-1u)*stride+element_size;
        if (required>view.length-offset) { set_error(error,"accessor range exceeds bufferView"); return false; }
        const uint8_t* bytes=buffers[view.buffer].bytes.data()+view.offset+offset;
        for (size_t i=0;i<count;++i) for (size_t c=0;c<components;++c) {
            const float v=decode_component(bytes+i*stride+c*unit,component,normalized);
            if (!std::isfinite(v)) { set_error(error,"accessor contains a non-finite float"); return false; }
            result[i*components+c]=v;
        }
    }
    // Sparse accessors override selected elements. Sparse indices must be strictly increasing.
    if (const JsonValue* sparse=accessor->get("sparse")) {
        uint32_t sparse_count=0;
        if (!as_u32(sparse->get("count"),sparse_count)||sparse_count>count) { set_error(error,"invalid sparse accessor count"); return false; }
        const JsonValue* indices=sparse->get("indices"),*values=sparse->get("values");
        uint32_t index_view=0,index_component=0,value_view=0,index_offset=0,value_offset=0;
        if (!indices||!values||!as_u32(indices->get("bufferView"),index_view)||
            !as_u32(indices->get("componentType"),index_component)||!as_u32(values->get("bufferView"),value_view)) {
            set_error(error,"invalid sparse accessor descriptors"); return false;
        }
        if (indices->get("byteOffset")&&!as_u32(indices->get("byteOffset"),index_offset)) return false;
        if (values->get("byteOffset")&&!as_u32(values->get("byteOffset"),value_offset)) return false;
        if (index_component!=5121u&&index_component!=5123u&&index_component!=5125u) { set_error(error,"unsupported sparse index component type"); return false; }
        const size_t index_size=component_size(index_component);
        const uint8_t* index_bytes=nullptr; const uint8_t* value_bytes=nullptr;
        if (!view_slice(root,buffers,index_view,index_offset,static_cast<size_t>(sparse_count)*index_size,index_bytes,error)||
            !view_slice(root,buffers,value_view,value_offset,static_cast<size_t>(sparse_count)*element_size,value_bytes,error)) return false;
        uint32_t previous=0;
        for (uint32_t i=0;i<sparse_count;++i) {
            const uint32_t target=static_cast<uint32_t>(decode_component(index_bytes+static_cast<size_t>(i)*index_size,index_component,false));
            if (target>=count||(i>0u&&target<=previous)) { set_error(error,"sparse accessor indices must be increasing and in range"); return false; }
            previous=target;
            for (size_t c=0;c<components;++c) {
                const float v=decode_component(value_bytes+static_cast<size_t>(i)*element_size+c*unit,component,normalized);
                if (!std::isfinite(v)) { set_error(error,"sparse accessor contains non-finite data"); return false; }
                result[static_cast<size_t>(target)*components+c]=v;
            }
        }
    }
    return true;
}

bool decode_indices(const JsonValue& root,const std::vector<BufferData>& buffers,uint32_t accessor_index,
                    std::vector<uint32_t>& output,std::string* error) {
    const JsonValue* accessor=array_at(root.get("accessors"),accessor_index);
    if (!accessor) { set_error(error,"index accessor is out of range"); return false; }
    uint32_t component=0; uint64_t count=0;
    if (!as_u32(accessor->get("componentType"),component)||!accessor->get("count")||!accessor->get("count")->integer(count)||
        (component!=5121u&&component!=5123u&&component!=5125u)||detail::json_string(accessor->get("type"))!="SCALAR"||count>kMaxMeshIndices) {
        set_error(error,"indices accessor must be an unsigned scalar accessor within limits"); return false;
    }
    std::vector<float> floats; size_t decoded_count=0;
    if (!decode_accessor(root,buffers,accessor_index,floats,decoded_count,1u,error)) return false;
    output.resize(decoded_count);
    for (size_t i=0;i<decoded_count;++i) {
        const float v=floats[i]; if (!std::isfinite(v)||v<0.0f||v>static_cast<float>(kMaxMeshVertices)) { set_error(error,"index value exceeds supported vertex limit"); return false; }
        output[i]=static_cast<uint32_t>(v);
    }
    return true;
}

Mat4 node_transform(const JsonValue& node,bool& ok) {
    ok=true;
    if (const JsonValue* matrix=node.get("matrix")) {
        bool valid=false; const auto values=number_array(matrix,16u,{},valid); if (!valid) {ok=false;return Mat4::identity();}
        Mat4 result; for(size_t i=0;i<16u;++i) result.m[i]=values[i]; return result;
    }
    bool valid=true;
    const auto t=number_array(node.get("translation"),3u,{0,0,0},valid); if (!valid) {ok=false;return Mat4::identity();}
    const auto sc=number_array(node.get("scale"),3u,{1,1,1},valid); if (!valid) {ok=false;return Mat4::identity();}
    const auto q=number_array(node.get("rotation"),4u,{0,0,0,1},valid); if (!valid) {ok=false;return Mat4::identity();}
    const float qlen=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    if (!std::isfinite(qlen)||qlen<=1.0e-8f) {ok=false;return Mat4::identity();}
    const float x=q[0]/qlen,y=q[1]/qlen,z=q[2]/qlen,w=q[3]/qlen;
    Mat4 r=Mat4::identity();
    r(0,0)=1-2*(y*y+z*z); r(0,1)=2*(x*y-z*w); r(0,2)=2*(x*z+y*w);
    r(1,0)=2*(x*y+z*w); r(1,1)=1-2*(x*x+z*z); r(1,2)=2*(y*z-x*w);
    r(2,0)=2*(x*z-y*w); r(2,1)=2*(y*z+x*w); r(2,2)=1-2*(x*x+y*y);
    return translate({t[0],t[1],t[2]})*r*scale({sc[0],sc[1],sc[2]});
}

AddressMode address_mode(uint32_t mode) {
    if (mode == 10497u) return AddressMode::Repeat;
    if (mode == 33071u) return AddressMode::Clamp;
    if (mode == 33648u) return AddressMode::Mirror;
    throw std::runtime_error("sampler wrap mode has an invalid glTF enum value");
}

} // namespace

bool load_gltf(const std::string& path,GltfAsset& out,const GltfLoadOptions& options,std::string* error) {
    auto fail=[&](const std::string& message){set_error(error,message);return false;};
    if (path.empty()) return fail("glTF path is empty");
    if (options.max_file_bytes == 0u || options.max_buffer_bytes == 0u || options.max_image_bytes == 0u ||
        options.max_nodes == 0u || options.max_primitives == 0u || options.max_textures == 0u ||
        options.max_total_vertices == 0u || options.max_total_indices == 0u || options.max_total_texture_pixels == 0u)
        return fail("glTF resource limits must be non-zero");
    if (options.max_file_bytes > 256u * 1024u * 1024u ||
        options.max_buffer_bytes > 512u * 1024u * 1024u ||
        options.max_image_bytes > 64u * 1024u * 1024u ||
        options.max_nodes > 100000u || options.max_primitives > 100000u || options.max_textures > 4096u ||
        options.max_total_vertices > 8u * 1000u * 1000u || options.max_total_indices > 48u * 1000u * 1000u ||
        options.max_total_texture_pixels > 64u * 1000u * 1000u)
        return fail("glTF load options cannot exceed the library's absolute resource ceilings");
    try {
    const std::filesystem::path source=std::filesystem::absolute(std::filesystem::u8path(path));
    Bytes file_bytes;
    if (!read_file(source,options.max_file_bytes,file_bytes,error)) return false;
    std::string json_text;
    Bytes glb_binary;
    if (file_bytes.size()>=12u&&std::memcmp(file_bytes.data(),"glTF",4u)==0) {
        uint32_t magic=0,version=0,total=0;
        read_u32_le(file_bytes,0,magic); read_u32_le(file_bytes,4,version); read_u32_le(file_bytes,8,total);
        if (magic!=kGlbMagic||version!=2u||total!=file_bytes.size()) return fail("invalid GLB header or total length");
        size_t cursor=12u; bool json_seen=false,bin_seen=false;
        while(cursor<file_bytes.size()) {
            uint32_t chunk_length=0,chunk_type=0;
            if(!read_u32_le(file_bytes,cursor,chunk_length)||!read_u32_le(file_bytes,cursor+4u,chunk_type)) return fail("truncated GLB chunk header");
            cursor+=8u;
            if(chunk_length>file_bytes.size()-cursor) return fail("GLB chunk exceeds file length");
            if (chunk_type == kGlbJson) {
                if (json_seen || cursor != 20u) return fail("GLB JSON chunk must be the first and only JSON chunk");
                json_text.assign(reinterpret_cast<const char*>(file_bytes.data()+cursor),chunk_length);
                while(!json_text.empty()&&(json_text.back()=='\0'||json_text.back()==' '||json_text.back()=='\r'||json_text.back()=='\n')) json_text.pop_back();
                json_seen=true;
            } else if (chunk_type == kGlbBin) {
                if (!json_seen || bin_seen) return fail("GLB BIN chunk must follow JSON and may appear only once");
                glb_binary.assign(file_bytes.begin()+static_cast<std::ptrdiff_t>(cursor),file_bytes.begin()+static_cast<std::ptrdiff_t>(cursor+chunk_length));
                bin_seen=true;
            }
            cursor+=chunk_length;
            if((cursor&3u)!=0u&&cursor<file_bytes.size()) return fail("GLB chunk is not 4-byte aligned");
        }
        if(!json_seen) return fail("GLB is missing its JSON chunk");
    } else {
        json_text.assign(reinterpret_cast<const char*>(file_bytes.data()),file_bytes.size());
    }
    JsonValue root; std::string parse_error;
    detail::JsonParser parser(json_text);
    if(!parser.parse(root,parse_error)) return fail("invalid glTF JSON: "+parse_error);
    const JsonValue* asset=root.get("asset");
    if(!asset||detail::json_string(asset->get("version"))!="2.0") return fail("only glTF 2.0 assets are supported");
    if(const JsonValue* required=root.get("extensionsRequired")) {
        if(required->size()>0u) {
            std::string extension;
            array_at(required,0)->string(extension);
            return fail("glTF uses required extensions not implemented by this build: "+extension);
        }
    }

    std::vector<BufferData> buffers;
    size_t total_buffer_bytes = 0u;
    const JsonValue* buffer_array=root.get("buffers");
    if(buffer_array) {
        if(buffer_array->size()>1024u) return fail("glTF buffer count exceeds 1024");
        buffers.reserve(buffer_array->size());
        for(size_t i=0;i<buffer_array->size();++i) {
            const JsonValue* item=buffer_array->at(i); uint32_t byte_length=0;
            if(!item||!as_u32(item->get("byteLength"),byte_length)||byte_length>options.max_buffer_bytes) return fail("invalid or oversized glTF buffer declaration");
            BufferData data;
            if(const JsonValue* uri_value=item->get("uri")) {
                const std::string uri=detail::json_string(uri_value);
                if(uri.empty()||!resolve_uri(source.parent_path(),uri,options.allow_external_resources,options.max_buffer_bytes,data.bytes,error)) return false;
            } else {
                if(glb_binary.empty()||i!=0u) return fail("buffer without URI requires the first GLB BIN chunk");
                data.bytes=glb_binary;
            }
            if (data.bytes.size() < byte_length) return fail("glTF buffer data is shorter than byteLength");
            if (byte_length > options.max_buffer_bytes - std::min(options.max_buffer_bytes, total_buffer_bytes))
                return fail("aggregate glTF buffer payload exceeds configured resource budget");
            total_buffer_bytes += byte_length;
            data.bytes.resize(byte_length);
            buffers.push_back(std::move(data));
        }
    }

    // Validate every bufferView once before accessors refer to it.
    if(const JsonValue* views=root.get("bufferViews")) {
        if(views->size()>1'000'000u) return fail("glTF bufferView count exceeds limit");
        for(size_t i=0;i<views->size();++i) { BufferView view; if(!get_buffer_view(root,static_cast<uint32_t>(i),buffers,view,error)) return false; }
    }

    GltfAsset candidate;
    const JsonValue* texture_defs=root.get("textures");
    const JsonValue* image_defs=root.get("images");
    const JsonValue* sampler_defs=root.get("samplers");
    if(texture_defs&&texture_defs->size()>options.max_textures) return fail("glTF texture count exceeds configured limit");
    if(image_defs&&image_defs->size()>options.max_textures) return fail("glTF image count exceeds configured limit");
    struct ImageBytes { Bytes bytes; };
    size_t total_image_bytes = 0u;
    std::vector<ImageBytes> images;
    if(image_defs) {
        images.resize(image_defs->size());
        for(size_t i=0;i<image_defs->size();++i) {
            const JsonValue* image=image_defs->at(i); if(!image) return fail("invalid glTF image entry");
            if(const JsonValue* uri=image->get("uri")) {
                const std::string value=detail::json_string(uri);
                if(!resolve_uri(source.parent_path(),value,options.allow_external_resources,options.max_image_bytes,images[i].bytes,error)) return false;
            } else if(image->get("bufferView")) {
                uint32_t view_index=0; if(!as_u32(image->get("bufferView"),view_index)) return fail("invalid image bufferView");
                BufferView view; if(!get_buffer_view(root,view_index,buffers,view,error)) return false;
                if(view.length>options.max_image_bytes) return fail("embedded image exceeds configured size limit");
                const Bytes& b=buffers[view.buffer].bytes;
                images[i].bytes.assign(b.begin()+static_cast<std::ptrdiff_t>(view.offset),b.begin()+static_cast<std::ptrdiff_t>(view.offset+view.length));
            } else return fail("glTF image requires uri or bufferView");
            if (images[i].bytes.size() > options.max_image_bytes - std::min(options.max_image_bytes, total_image_bytes))
                return fail("aggregate glTF image payload exceeds configured resource budget");
            total_image_bytes += images[i].bytes.size();
        }
    }

    struct TextureKey { uint32_t index; bool srgb; bool operator<(const TextureKey& other) const { return index<other.index||(index==other.index&&srgb<other.srgb); } };
    std::map<TextureKey,std::shared_ptr<Texture>> loaded_textures;
    size_t total_texture_pixels = 0u;
    auto get_texture=[&](const JsonValue* texture_info,bool srgb)->const Texture* {
        if(!texture_info) return nullptr;
        uint32_t texture_index=0;
        if(!as_u32(texture_info->get("index"),texture_index)||!texture_defs||texture_index>=texture_defs->size()) throw std::runtime_error("material texture index is invalid");
        uint32_t texcoord=0; if(texture_info->get("texCoord")&&!as_u32(texture_info->get("texCoord"),texcoord)) throw std::runtime_error("texture texCoord is invalid");
        if(texcoord!=0u) { candidate.report.warnings.push_back("texture coordinate set other than TEXCOORD_0 is not supported; map ignored"); return nullptr; }
        const TextureKey key{texture_index,srgb};
        auto found=loaded_textures.find(key); if(found!=loaded_textures.end()) return found->second.get();
        const JsonValue* tex=texture_defs->at(texture_index); uint32_t source_index=0;
        if(!tex||!as_u32(tex->get("source"),source_index)||source_index>=images.size()) throw std::runtime_error("texture source image index is invalid");
        auto texture=std::make_shared<Texture>();
        if (!load_image_texture_from_memory(images[source_index].bytes.data(), images[source_index].bytes.size(), *texture,
                                            srgb ? TextureColorSpace::SRGB : TextureColorSpace::Linear))
            throw std::runtime_error("unsupported, corrupt or oversized image referenced by glTF");
        const size_t pixels = static_cast<size_t>(texture->width()) * static_cast<size_t>(texture->height());
        if (pixels > options.max_total_texture_pixels - std::min(options.max_total_texture_pixels, total_texture_pixels))
            throw std::runtime_error("decoded glTF texture pixels exceed configured aggregate budget");
        total_texture_pixels += pixels;
        if(const JsonValue* sampler_index_value=tex->get("sampler")) {
            uint32_t sampler_index=0; if(!as_u32(sampler_index_value,sampler_index)||!sampler_defs||sampler_index>=sampler_defs->size()) throw std::runtime_error("texture sampler index is invalid");
            const JsonValue* sampler=sampler_defs->at(sampler_index); uint32_t wrap_s=10497u,wrap_t=10497u;
            uint32_t mag_filter=9729u,min_filter=9987u;
            if(sampler->get("wrapS")&&!as_u32(sampler->get("wrapS"),wrap_s)) throw std::runtime_error("invalid sampler.wrapS");
            if(sampler->get("wrapT")&&!as_u32(sampler->get("wrapT"),wrap_t)) throw std::runtime_error("invalid sampler.wrapT");
            if(sampler->get("magFilter")&&!as_u32(sampler->get("magFilter"),mag_filter)) throw std::runtime_error("invalid sampler.magFilter");
            if(sampler->get("minFilter")&&!as_u32(sampler->get("minFilter"),min_filter)) throw std::runtime_error("invalid sampler.minFilter");
            if(mag_filter!=9728u&&mag_filter!=9729u) throw std::runtime_error("sampler.magFilter must be NEAREST or LINEAR");
            texture->mag_filter=mag_filter==9728u?TextureFilter::Nearest:TextureFilter::Linear;
            switch(min_filter) {
                case 9728u: texture->min_filter=TextureFilter::Nearest; texture->mip_filter=MipFilter::None; break;
                case 9729u: texture->min_filter=TextureFilter::Linear; texture->mip_filter=MipFilter::None; break;
                case 9984u: texture->min_filter=TextureFilter::Nearest; texture->mip_filter=MipFilter::Nearest; break;
                case 9985u: texture->min_filter=TextureFilter::Linear; texture->mip_filter=MipFilter::Nearest; break;
                case 9986u: texture->min_filter=TextureFilter::Nearest; texture->mip_filter=MipFilter::Linear; break;
                case 9987u: texture->min_filter=TextureFilter::Linear; texture->mip_filter=MipFilter::Linear; break;
                default: throw std::runtime_error("sampler.minFilter has an invalid glTF enum value");
            }
            texture->address_u=address_mode(wrap_s); texture->address_v=address_mode(wrap_t);
        }
        loaded_textures.emplace(key,texture); candidate.textures.push_back(texture); ++candidate.report.textures; return texture.get();
    };

    std::vector<PbrMaterial> materials;
    const JsonValue* material_defs=root.get("materials");
    if(material_defs&&material_defs->size()>100000u) return fail("glTF material count exceeds limit");
    if(material_defs) {
        materials.reserve(material_defs->size());
        try {
            for(size_t i=0;i<material_defs->size();++i) {
                const JsonValue* item=material_defs->at(i); PbrMaterial material;
                // glTF 2.0 defaults differ from the standalone PbrMaterial defaults.
                material.metallic = 1.0f;
                material.roughness = 1.0f;
                const JsonValue* pbr=item?item->get("pbrMetallicRoughness"):nullptr;
                if(pbr) {
                    bool ok=false; const auto base=number_array(pbr->get("baseColorFactor"),4u,{1,1,1,1},ok); if(!ok) return fail("invalid baseColorFactor");
                    material.base_color_factor={base[0],base[1],base[2],base[3]};
                    double factor=1.0;
                    if(!detail::json_number(pbr->get("metallicFactor"),factor,1.0)||factor<0.0||factor>1.0) return fail("invalid metallicFactor");
                    material.metallic=static_cast<float>(factor);
                    if(!detail::json_number(pbr->get("roughnessFactor"),factor,1.0)||factor<0.0||factor>1.0) return fail("invalid roughnessFactor");
                    material.roughness=std::clamp(static_cast<float>(factor),0.045f,1.0f);
                    material.base_color_map=get_texture(pbr->get("baseColorTexture"),true);
                    material.metallic_roughness_map=get_texture(pbr->get("metallicRoughnessTexture"),false);
                }
                material.normal_map=get_texture(item?item->get("normalTexture"):nullptr,false);
                material.occlusion_map=get_texture(item?item->get("occlusionTexture"):nullptr,false);
                material.emissive_map=get_texture(item?item->get("emissiveTexture"):nullptr,true);
                bool ok=false; const auto emissive=number_array(item?item->get("emissiveFactor"):nullptr,3u,{0,0,0},ok); if(!ok) return fail("invalid emissiveFactor");
                material.emissive_factor={emissive[0],emissive[1],emissive[2]};
                if(item&&item->get("normalTexture")) {
                    double scale=1.0; if(!detail::json_number(item->get("normalTexture")->get("scale"),scale,1.0)||scale<0.0||scale>100.0) return fail("invalid normalTexture.scale");
                    material.normal_scale=static_cast<float>(scale);
                }
                if(item&&item->get("occlusionTexture")) {
                    double strength=1.0; if(!detail::json_number(item->get("occlusionTexture")->get("strength"),strength,1.0)||strength<0.0||strength>1.0) return fail("invalid occlusionTexture.strength");
                    material.occlusion_strength=static_cast<float>(strength);
                }
                const std::string alpha=detail::json_string(item?item->get("alphaMode"):nullptr,"OPAQUE");
                if(alpha=="MASK") material.alpha_mode=AlphaMode::Mask;
                else if(alpha=="BLEND") material.alpha_mode=AlphaMode::Blend;
                else if(alpha!="OPAQUE") return fail("invalid material.alphaMode");
                double cutoff=0.5; if(!detail::json_number(item?item->get("alphaCutoff"):nullptr,cutoff,0.5)||cutoff<0.0||cutoff>1.0) return fail("invalid material.alphaCutoff");
                material.alpha_cutoff=static_cast<float>(cutoff);
                bool double_sided=false; if(item&&item->get("doubleSided")&&!item->get("doubleSided")->boolean(double_sided)) return fail("material.doubleSided must be boolean");
                material.double_sided=double_sided;
                std::string validation; if(!validate_pbr_material(material,&validation)) return fail("invalid glTF material: "+validation);
                materials.push_back(material);
            }
        } catch(const std::exception& e) { return fail(std::string("glTF material import failed: ")+e.what()); }
    }
    if (materials.empty()) {
        PbrMaterial default_material;
        default_material.metallic = 1.0f;
        default_material.roughness = 1.0f;
        materials.push_back(default_material);
    }
    candidate.report.materials=material_defs?material_defs->size():0u;

    const JsonValue* mesh_defs=root.get("meshes");
    if(mesh_defs&&mesh_defs->size()>options.max_primitives) return fail("glTF mesh count exceeds configured limit");
    struct PrimitiveAsset { std::shared_ptr<Mesh> mesh; PbrMaterial material; };
    std::vector<std::vector<PrimitiveAsset>> mesh_assets(mesh_defs?mesh_defs->size():0u);
    size_t total_vertices = 0u;
    size_t total_indices = 0u;
    try {
        for(size_t mesh_index=0;mesh_defs&&mesh_index<mesh_defs->size();++mesh_index) {
            const JsonValue* mesh_def=mesh_defs->at(mesh_index); const JsonValue* primitives=mesh_def?mesh_def->get("primitives"):nullptr;
            if(!primitives||primitives->size()==0u) return fail("glTF mesh has no primitives");
            for(size_t primitive_index=0;primitive_index<primitives->size();++primitive_index) {
                if(candidate.report.primitives>=options.max_primitives) return fail("glTF primitive count exceeds configured limit");
                const JsonValue* primitive=primitives->at(primitive_index); const JsonValue* attributes=primitive?primitive->get("attributes"):nullptr;
                uint32_t position_accessor=0;
                if(!attributes||!as_u32(attributes->get("POSITION"),position_accessor)) return fail("glTF primitive requires POSITION accessor");
                std::vector<float> positions; size_t vertex_count=0;
                if(!decode_accessor(root,buffers,position_accessor,positions,vertex_count,3u,error)) return false;
                if (vertex_count == 0u || vertex_count > kMaxMeshVertices ||
                    vertex_count > options.max_total_vertices - std::min(options.max_total_vertices, total_vertices))
                    return fail("glTF primitive vertex count is invalid or exceeds aggregate vertex budget");
                total_vertices += vertex_count;
                auto mesh=std::make_shared<Mesh>(); mesh->vertices.resize(vertex_count);
                for(size_t i=0;i<vertex_count;++i) {
                    mesh->vertices[i].position={positions[i*3u],positions[i*3u+1u],positions[i*3u+2u]};
                    if(!finite(mesh->vertices[i].position)) return fail("glTF POSITION contains non-finite values");
                }
                auto read_attribute=[&](const char* name,size_t components,auto assign)->bool {
                    const JsonValue* value=attributes->get(name); if(!value) return true;
                    uint32_t accessor=0; if(!as_u32(value,accessor)) {set_error(error,std::string("invalid ")+name+" accessor index");return false;}
                    std::vector<float> decoded; size_t count=0;
                    if(!decode_accessor(root,buffers,accessor,decoded,count,components,error)) return false;
                    if(count!=vertex_count) {set_error(error,std::string(name)+" accessor count does not match POSITION");return false;}
                    for(size_t i=0;i<count;++i) assign(mesh->vertices[i],decoded.data()+i*components);
                    return true;
                };
                if(!read_attribute("NORMAL",3u,[](Vertex& v,const float* p){v.normal=normalize({p[0],p[1],p[2]});})) return false;
                if(!read_attribute("TEXCOORD_0",2u,[](Vertex& v,const float* p){v.uv={p[0],p[1]};})) return false;
                if(!read_attribute("TANGENT",4u,[](Vertex& v,const float* p){v.tangent={p[0],p[1],p[2],p[3]};})) return false;
                if (const JsonValue* color = attributes->get("COLOR_0")) {
                    uint32_t accessor = 0;
                    if (!as_u32(color, accessor)) return fail("invalid COLOR_0 accessor index");
                    const JsonValue* accessor_def = array_at(root.get("accessors"), accessor);
                    if (!accessor_def) return fail("COLOR_0 accessor index is out of range");
                    const std::string color_type = detail::json_string(accessor_def->get("type"));
                    const size_t comps = color_type == "VEC4" ? 4u : color_type == "VEC3" ? 3u : 0u;
                    uint32_t component_type = 0u;
                    bool normalized = false;
                    if (comps == 0u || !as_u32(accessor_def->get("componentType"), component_type) ||
                        !component_size(component_type) || (component_type != 5126u &&
                        !accessor_def->get("normalized")) ||
                        (component_type != 5126u && component_type != 5121u && component_type != 5123u) ||
                        (accessor_def->get("normalized") && !accessor_def->get("normalized")->boolean(normalized)) ||
                        (component_type != 5126u && !normalized))
                        return fail("COLOR_0 must use FLOAT or normalized unsigned byte/short components");
                    std::vector<float> decoded; size_t count = 0;
                    if (!decode_accessor(root, buffers, accessor, decoded, count, comps, error)) return false;
                    if (count != vertex_count) return fail("COLOR_0 accessor count does not match POSITION");
                    for (size_t i=0;i<count;++i) {
                        const float alpha = comps == 4u ? decoded[i*comps+3u] : 1.0f;
                        mesh->vertices[i].color = {decoded[i*comps], decoded[i*comps+1u], decoded[i*comps+2u], alpha};
                    }
                }
                if (primitive->get("targets")) candidate.report.warnings.push_back("glTF morph targets are not imported");
                if(const JsonValue* indices=primitive->get("indices")) {
                    uint32_t accessor=0; if(!as_u32(indices,accessor)||!decode_indices(root,buffers,accessor,mesh->indices,error)) return false;
                } else { mesh->indices.resize(vertex_count); for(size_t i=0;i<vertex_count;++i) mesh->indices[i]=static_cast<uint32_t>(i); }
                uint32_t mode=4u; if(primitive->get("mode")&&!as_u32(primitive->get("mode"),mode)) return fail("invalid primitive.mode");
                if(mode==5u||mode==6u) {
                    const std::vector<uint32_t> source_indices=mesh->indices; mesh->indices.clear();
                    if(source_indices.size()<3u) return fail("triangle strip/fan has fewer than three indices");
                    mesh->indices.reserve((source_indices.size()-2u)*3u);
                    if(mode==5u) {
                        for(size_t i=2u;i<source_indices.size();++i) {
                            if((i&1u)==0u) mesh->indices.insert(mesh->indices.end(),{source_indices[i-2u],source_indices[i-1u],source_indices[i]});
                            else mesh->indices.insert(mesh->indices.end(),{source_indices[i-1u],source_indices[i-2u],source_indices[i]});
                        }
                    } else {
                        for(size_t i=2u;i<source_indices.size();++i) mesh->indices.insert(mesh->indices.end(),{source_indices[0],source_indices[i-1u],source_indices[i]});
                    }
                } else if(mode!=4u) return fail("only TRIANGLES, TRIANGLE_STRIP and TRIANGLE_FAN primitives are supported");
                if (mesh->indices.size() % 3u != 0u || mesh->indices.size() > kMaxMeshIndices ||
                    mesh->indices.size() > options.max_total_indices - std::min(options.max_total_indices, total_indices))
                    return fail("primitive index count is invalid or exceeds aggregate index budget");
                total_indices += mesh->indices.size();
                for(uint32_t index:mesh->indices) if(index>=vertex_count) return fail("primitive index references a vertex out of range");
                bool normals_valid=true;
                for(const Vertex& vertex:mesh->vertices) if(dot(vertex.normal,vertex.normal)<=1.0e-12f) {normals_valid=false;break;}
                if(!normals_valid) compute_vertex_normals(*mesh,false);
                // Re-orthogonalize provided tangents; missing/degenerate frames are rebuilt from UVs.
                bool tangent_valid=true;
                for(Vertex& vertex:mesh->vertices) {
                    Vec3 tangent=vertex.tangent.xyz();
                    tangent=tangent-vertex.normal*dot(vertex.normal,tangent);
                    if(!finite(tangent)||dot(tangent,tangent)<=1.0e-12f||!std::isfinite(vertex.tangent.w)) {tangent_valid=false;break;}
                    tangent=normalize(tangent); vertex.tangent={tangent.x,tangent.y,tangent.z,vertex.tangent.w<0.0f?-1.0f:1.0f};
                }
                if(!tangent_valid||!attributes->get("TANGENT")) compute_tangents(*mesh);
                const MeshValidation validation=validate_mesh(*mesh);
                if(!validation.valid) return fail("glTF primitive mesh validation failed: "+validation.message);
                PbrMaterial material;
                material.metallic = 1.0f;
                material.roughness = 1.0f;
                if(const JsonValue* material_value=primitive->get("material")) {
                    uint32_t material_index=0; if(!as_u32(material_value,material_index)||material_index>=materials.size()) return fail("primitive material index is out of range");
                    material=materials[material_index];
                }
                candidate.meshes.push_back(mesh);
                mesh_assets[mesh_index].push_back({mesh,material});
                ++candidate.report.primitives;
            }
        }
    } catch(const std::exception& e) { return fail(std::string("glTF mesh/material processing failed: ")+e.what()); }
    candidate.report.meshes=mesh_defs?mesh_defs->size():0u;

    const JsonValue* node_defs=root.get("nodes");
    if (node_defs && node_defs->size() > options.max_nodes) return fail("glTF node count exceeds configured limit");
    candidate.report.nodes=node_defs?node_defs->size():0u;
    std::vector<uint8_t> visit_state(node_defs?node_defs->size():0u,0u);
    auto process_node=[&](auto&& self,uint32_t index,const Mat4& parent,unsigned depth)->bool {
        if(!node_defs||index>=node_defs->size()||depth>256u) {set_error(error,"node index or hierarchy depth is invalid");return false;}
        if(visit_state[index]==1u) {set_error(error,"cycle detected in glTF node hierarchy");return false;}
        if(visit_state[index]==2u) {set_error(error,"glTF node has multiple parents or duplicate roots");return false;}
        visit_state[index]=1u;
        const JsonValue* node=node_defs->at(index); bool transform_ok=false;
        const Mat4 world=parent*node_transform(*node,transform_ok);
        if(!transform_ok) {set_error(error,"invalid node matrix/TRS transform");return false;}
        if(const JsonValue* mesh_value=node->get("mesh")) {
            uint32_t mesh_index=0; if(!as_u32(mesh_value,mesh_index)||mesh_index>=mesh_assets.size()) {set_error(error,"node mesh index is out of range");return false;}
            for(const PrimitiveAsset& primitive:mesh_assets[mesh_index]) {
                SceneObject object; object.mesh=primitive.mesh; object.model=world; object.material=primitive.material;
                candidate.scene.add_object(std::move(object));
            }
        }
        if(const JsonValue* children=node->get("children")) {
            for(size_t child=0;child<children->size();++child) {
                uint32_t child_index=0; if(!as_u32(children->at(child),child_index)||!self(self,child_index,world,depth+1u)) return false;
            }
        }
        visit_state[index]=2u; return true;
    };
    if(node_defs&&node_defs->size()>0u) {
        std::vector<uint32_t> roots;
        const JsonValue* scenes=root.get("scenes"); uint32_t scene_index=0;
        if(root.get("scene")&&!as_u32(root.get("scene"),scene_index)) return fail("default scene index is invalid");
        if(scenes) {
            const JsonValue* scene=scenes->at(scene_index); if(!scene) return fail("default scene is out of range");
            if(const JsonValue* nodes=scene->get("nodes")) for(size_t i=0;i<nodes->size();++i) {
                uint32_t node=0; if(!as_u32(nodes->at(i),node)) return fail("scene root node index is invalid"); roots.push_back(node);
            }
        } else {
            std::vector<uint8_t> has_parent(node_defs->size(),0u);
            for(size_t i=0;i<node_defs->size();++i) if(const JsonValue* children=node_defs->at(i)->get("children"))
                for(size_t j=0;j<children->size();++j) { uint32_t child=0; if(!as_u32(children->at(j),child)||child>=has_parent.size()) return fail("node child index is out of range"); has_parent[child]=1u; }
            for(uint32_t i=0;i<has_parent.size();++i) if(has_parent[i]==0u) roots.push_back(i);
        }
        for(uint32_t root_index:roots) if(!process_node(process_node,root_index,Mat4::identity(),0u)) return false;
    } else {
        // Valid glTF may omit nodes: instantiate each mesh at the identity transform.
        for(const auto& mesh_primitives:mesh_assets) for(const PrimitiveAsset& primitive:mesh_primitives) {
            SceneObject object; object.mesh=primitive.mesh; object.material=primitive.material; candidate.scene.add_object(std::move(object));
        }
    }

    if(const JsonValue* extensions=root.get("extensionsUsed")) {
        for(size_t i=0;i<extensions->size();++i) {
            std::string extension; if(extensions->at(i)->string(extension)) {
                candidate.report.warnings.push_back("optional glTF extension not interpreted by this build: "+extension);
                if(options.strict_optional_extensions) return fail("strict mode rejects optional extension: "+extension);
            }
        }
    }
    if(root.get("animations")&&root.get("animations")->size()>0u) candidate.report.warnings.push_back("glTF animations are not imported; static node transforms are used");
    if(root.get("skins")&&root.get("skins")->size()>0u) candidate.report.warnings.push_back("glTF skins/skinning are not imported");
    if(root.get("cameras")&&root.get("cameras")->size()>0u) candidate.report.warnings.push_back("glTF cameras are not imported; caller supplies the raster camera");
    if(root.get("lights")) candidate.report.warnings.push_back("glTF punctual light extensions are not imported");
    out=std::move(candidate); if(error) error->clear(); return true;
    } catch (const std::exception& exception) {
        return fail(std::string("glTF loading failed safely: ") + exception.what());
    } catch (...) {
        return fail("glTF loading failed with an unknown error");
    }
}

} // namespace raster
