#pragma once

#include "math.hpp"
#include "mesh.hpp"
#include "shadow.hpp"
#include "texture.hpp"
#include <functional>

namespace raster {

struct VSOut {
    Vec4 clip;
    Vec4 light_clip;
    Vec3 world_pos;
    Vec3 normal;
    Vec2 uv;
    Vec4 color{1,1,1,1};
    Vec4 tangent{1,0,0,1};
    // Sign of the model transform's linear determinant; used for winding/culling.
    float front_face_sign = 1.0f;
};

struct FSIn {
    Vec3 world_pos;
    Vec3 normal;
    Vec2 uv;
    Vec2 uv_dx;
    Vec2 uv_dy;
    Vec4 color{1,1,1,1};
    Vec4 light_clip;
    float depth = 1.0f;
    Vec4 tangent{1,0,0,1};
};

struct FragmentOutput {
    Vec3 color{};
    float alpha=1.0f;
    bool discard=false;
    FragmentOutput()=default;
    FragmentOutput(Vec3 rgb):color(rgb),alpha(1.0f){}
    FragmentOutput(Vec4 rgba):color(rgba.xyz()),alpha(rgba.w){}
    FragmentOutput(Vec3 rgb,float a,bool should_discard=false):color(rgb),alpha(a),discard(should_discard){}
    operator Vec3() const noexcept { return color; }
};

using VertexShader = std::function<VSOut(const Vertex&)>;
using FragmentShader = std::function<FragmentOutput(const FSIn&)>;

struct ShaderUniforms {
    Mat4 model = Mat4::identity();
    Mat4 view = Mat4::identity();
    Mat4 proj = Mat4::identity();
    Mat4 mvp = Mat4::identity();
    Mat4 light_mvp = Mat4::identity();
    Vec3 camera_position{0,0,0};
    Vec3 light_dir{0.4f,1.0f,0.3f};
    Vec3 light_color{1.0f,0.98f,0.92f};
    Vec3 ambient{0.18f,0.20f,0.28f};
    const Texture* texture = nullptr;
    const CubeMap* environment = nullptr;
    const ShadowMap* shadow_map = nullptr;
    float shadow_bias = 0.0015f;
    int shadow_pcf_radius = 1;
};

inline VertexShader make_default_vs(const ShaderUniforms& u) {
    Mat4 normal_matrix{};
    const bool valid_normal_matrix=make_normal_matrix(u.model,normal_matrix);
    const float orientation_sign=linear_orientation_sign(u.model);
    // Copy uniforms: the returned callable must not dangle when the caller's
    // local ShaderUniforms object goes out of scope. Texture/map pointers remain
    // non-owning and their pointees must outlive the shader.
    return [u,normal_matrix,valid_normal_matrix,orientation_sign](const Vertex& in) -> VSOut {
        VSOut o;
        const Vec4 world=u.model*Vec4(in.position,1.0f);
        o.world_pos=world.xyz();
        o.clip=u.mvp*Vec4(in.position,1.0f);
        o.light_clip=u.light_mvp*world;
        o.normal=valid_normal_matrix?transform_normal(normal_matrix,in.normal):Vec3{};
        o.uv=in.uv;
        o.color=in.color;
        Vec3 tangent_world=normalize((u.model*Vec4(in.tangent.xyz(),0.0f)).xyz());
        tangent_world=normalize(tangent_world-o.normal*dot(o.normal,tangent_world));
        o.tangent=Vec4{tangent_world,in.tangent.w*orientation_sign};
        o.front_face_sign=orientation_sign;
        return o;
    };
}

inline FragmentShader make_textured_fs(const ShaderUniforms& u) {
    return [u](const FSIn& in) -> Vec3 {
        Vec3 albedo=in.color.xyz();
        if (u.texture && !u.texture->empty())
            albedo=u.texture->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
        const Vec3 N=normalize(in.normal);
        const Vec3 L=normalize(u.light_dir);
        const float ndl=std::max(0.0f,dot(N,L));
        return albedo*(u.ambient+u.light_color*ndl);
    };
}

inline FragmentShader make_shadowed_textured_fs(const ShaderUniforms& u) {
    return [u](const FSIn& in) -> Vec3 {
        Vec3 albedo=in.color.xyz();
        if (u.texture && !u.texture->empty())
            albedo=u.texture->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
        const Vec3 N=normalize(in.normal);
        const Vec3 L=normalize(u.light_dir);
        const float ndl=std::max(0.0f,dot(N,L));
        const float visibility=u.shadow_map?u.shadow_map->visibility(in.light_clip,u.shadow_bias,u.shadow_pcf_radius):1.0f;
        return albedo*(u.ambient+u.light_color*(ndl*visibility));
    };
}

inline FragmentShader make_environment_fs(const ShaderUniforms& u) {
    return [u](const FSIn& in) -> Vec3 {
        if (!u.environment || !u.environment->complete()) return in.color.xyz();
        const Vec3 incident=normalize(in.world_pos-u.camera_position);
        const Vec3 N=normalize(in.normal);
        return u.environment->sample(reflect(incident,N),0.0f);
    };
}

} // namespace raster
