#include "raster/material.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace raster {
namespace {

float saturate(float x) { return std::clamp(std::isfinite(x)?x:0.0f,0.0f,1.0f); }
Vec3 safe_color(Vec3 v) {
    if (!finite(v)) return {};
    return {std::max(0.0f,v.x),std::max(0.0f,v.y),std::max(0.0f,v.z)};
}
Vec3 fresnel_schlick(float cos_theta,Vec3 f0) {
    const float f=std::pow(1.0f-saturate(cos_theta),5.0f);
    return f0+(Vec3{1,1,1}-f0)*f;
}
float distribution_ggx(float ndh,float roughness) {
    const float a=roughness*roughness,a2=a*a;
    const float d=ndh*ndh*(a2-1.0f)+1.0f;
    return a2/std::max(kPi*d*d,1.0e-7f);
}
float geometry_schlick_ggx(float ndv,float roughness) {
    const float r=roughness+1.0f;
    const float k=(r*r)/8.0f;
    return ndv/std::max(ndv*(1.0f-k)+k,1.0e-6f);
}
float geometry_smith(float ndv,float ndl,float roughness) {
    return geometry_schlick_ggx(ndv,roughness)*geometry_schlick_ggx(ndl,roughness);
}
Vec3 evaluate_brdf(Vec3 N,Vec3 V,Vec3 L,Vec3 albedo,float metallic,float roughness) {
    const Vec3 H=normalize(V+L);
    const float ndv=std::max(dot(N,V),0.0f),ndl=std::max(dot(N,L),0.0f);
    const float ndh=std::max(dot(N,H),0.0f),hdv=std::max(dot(H,V),0.0f);
    if (ndl<=0.0f||ndv<=0.0f) return {};
    const Vec3 f0=lerp(Vec3{0.04f,0.04f,0.04f},albedo,metallic);
    const Vec3 F=fresnel_schlick(hdv,f0);
    const float D=distribution_ggx(ndh,roughness);
    const float G=geometry_smith(ndv,ndl,roughness);
    const Vec3 specular=F*(D*G/std::max(4.0f*ndv*ndl,1.0e-6f));
    const Vec3 kD=(Vec3{1,1,1}-F)*(1.0f-metallic);
    const Vec3 diffuse=kD*albedo*(1.0f/kPi);
    return (diffuse+specular)*ndl;
}

Vec3 mapped_normal(const FSIn& in,const PbrMaterial& m) {
    Vec3 N=normalize(in.normal);
    if (!m.normal_map||m.normal_map->empty()) return N;
    Vec3 T=normalize(in.tangent.xyz()-N*dot(N,in.tangent.xyz()));
    if (dot(T,T)<=1.0e-12f) {
        const Vec3 axis=std::fabs(N.z)<0.9f?Vec3{0,0,1}:Vec3{0,1,0};
        T=normalize(cross(axis,N));
    }
    const float sign=in.tangent.w<0.0f?-1.0f:1.0f;
    const Vec3 B=normalize(cross(N,T))*sign;
    const Vec3 sample=m.normal_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
    Vec3 map_n{(sample.x*2.0f-1.0f)*m.normal_scale,
               (sample.y*2.0f-1.0f)*m.normal_scale,
               sample.z*2.0f-1.0f};
    map_n=normalize(map_n);
    return normalize(T*map_n.x+B*map_n.y+N*map_n.z);
}

} // namespace

bool validate_pbr_material(const PbrMaterial& m,std::string* error) {
    auto fail=[&](const char* message){if(error)*error=message;return false;};
    if (!finite(Vec3{m.base_color_factor.x,m.base_color_factor.y,m.base_color_factor.z})||!std::isfinite(m.base_color_factor.w))
        return fail("base color factor must be finite");
    if (!std::isfinite(m.metallic)||m.metallic<0.0f||m.metallic>1.0f) return fail("metallic factor must be in [0,1]");
    if (!std::isfinite(m.roughness)||m.roughness<0.045f||m.roughness>1.0f) return fail("roughness factor must be in [0.045,1]");
    if (!std::isfinite(m.normal_scale)||m.normal_scale<0.0f||!std::isfinite(m.occlusion_strength)||m.occlusion_strength<0.0f||m.occlusion_strength>1.0f)
        return fail("normal scale and occlusion strength must be finite; occlusion strength must be in [0,1]");
    if (!finite(m.emissive_factor)||m.emissive_factor.x<0.0f||m.emissive_factor.y<0.0f||m.emissive_factor.z<0.0f)
        return fail("emissive factor must be finite and non-negative");
    if (!std::isfinite(m.alpha_cutoff)||m.alpha_cutoff<0.0f||m.alpha_cutoff>1.0f)
        return fail("alpha cutoff must be finite and in [0,1]");
    if (error) error->clear();
    return true;
}

FragmentShader make_pbr_fs(const PbrMaterial& material,const PbrLighting& lighting) {
    std::string validation_error;
    if (!validate_pbr_material(material,&validation_error)) throw std::invalid_argument("invalid PBR material: "+validation_error);
    if (lighting.directional.size()>16u||lighting.point.size()>256u)
        throw std::invalid_argument("PBR lighting supports at most 16 directional and 256 point lights per draw");
    const PbrMaterial m=material;
    const PbrLighting lights=lighting;
    // Validate immutable environment resources once per shader construction, not per fragment.
    const bool has_specular_environment = lights.environment && lights.environment->complete();
    const bool has_diffuse_environment = lights.diffuse_environment && lights.diffuse_environment->complete();
    const bool has_brdf_lut = lights.brdf_lut && !lights.brdf_lut->empty();
    return [m,lights,has_specular_environment,has_diffuse_environment,has_brdf_lut](const FSIn& in)->FragmentOutput {
        Vec3 albedo=safe_color(Vec3{m.base_color_factor.x,m.base_color_factor.y,m.base_color_factor.z}*in.color.xyz());
        float alpha=std::clamp(m.base_color_factor.w*in.color.w,0.0f,1.0f);
        if (m.base_color_map&&!m.base_color_map->empty()) {
            albedo=albedo*m.base_color_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
            alpha*=m.base_color_map->sample_alpha_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
        }
        if (m.opacity_map && !m.opacity_map->empty())
            alpha *= saturate(m.opacity_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy).x);
        if (m.alpha_mode==AlphaMode::Mask&&alpha<m.alpha_cutoff) return FragmentOutput{{},0.0f,true};
        float metallic=saturate(m.metallic),roughness=std::clamp(std::isfinite(m.roughness)?m.roughness:1.0f,0.045f,1.0f);
        if (m.metallic_roughness_map&&!m.metallic_roughness_map->empty()) {
            const Vec3 mr=m.metallic_roughness_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy);
            roughness=std::clamp(roughness*mr.y,0.045f,1.0f);
            metallic=saturate(metallic*mr.z);
        }
        if (m.roughness_map && !m.roughness_map->empty())
            roughness = std::clamp(roughness * m.roughness_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy).x,0.045f,1.0f);
        if (m.metallic_map && !m.metallic_map->empty())
            metallic = saturate(metallic * m.metallic_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy).x);
        const Vec3 N=mapped_normal(in,m);
        const Vec3 V=normalize(lights.camera_position-in.world_pos);
        const float ndv=std::max(dot(N,V),0.0f);
        const Vec3 f0=lerp(Vec3{0.04f,0.04f,0.04f},albedo,metallic);
        Vec3 result=safe_color(lights.ambient_irradiance)*albedo*(1.0f-metallic);
        if (has_diffuse_environment) {
            const Vec3 diffuse_ibl = safe_color(lights.diffuse_environment->sample(N, 0.0f));
            const Vec3 diffuse_weight = (Vec3{1.0f,1.0f,1.0f} - f0) * (1.0f - metallic);
            result += diffuse_ibl * albedo * diffuse_weight;
        }
        if (m.occlusion_map&&!m.occlusion_map->empty()) {
            const float ao=m.occlusion_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy).x;
            result=result*(1.0f-saturate(m.occlusion_strength)*(1.0f-saturate(ao)));
        }
        for (const DirectionalLight& light:lights.directional) {
            const Vec3 L=normalize(light.direction);
            float visibility=1.0f;
            if (light.shadow_map) {
                const Vec4 light_clip=light.shadow_view_projection*Vec4(in.world_pos,1.0f);
                visibility=light.shadow_map->visibility(light_clip,light.shadow_bias,light.shadow_pcf_radius);
            } else if (lights.shadow_map&&lights.directional.size()==1u) {
                visibility=lights.shadow_map->visibility(in.light_clip,lights.shadow_bias,lights.shadow_pcf_radius);
            }
            const Vec3 radiance=safe_color(light.color)*std::max(0.0f,std::isfinite(light.intensity)?light.intensity:0.0f)*visibility;
            result+=evaluate_brdf(N,V,L,albedo,metallic,roughness)*radiance;
        }
        for (const PointLight& light:lights.point) {
            const Vec3 delta=light.position-in.world_pos;
            const float d2=dot(delta,delta);
            if (!std::isfinite(d2)||d2<=1.0e-10f) continue;
            const float distance=std::sqrt(d2);
            if (light.range>0.0f&&distance>=light.range) continue;
            const Vec3 L=delta/distance;
            float attenuation=1.0f/d2;
            if (light.range>0.0f) {
                const float x=saturate(1.0f-distance/light.range);
                attenuation*=x*x;
            }
            const Vec3 radiance=safe_color(light.color)*(std::max(0.0f,std::isfinite(light.intensity)?light.intensity:0.0f)*attenuation);
            result+=evaluate_brdf(N,V,L,albedo,metallic,roughness)*radiance;
        }
        if (has_specular_environment) {
            const Vec3 incident=normalize(in.world_pos-lights.camera_position);
            const Vec3 reflected=reflect(incident,N);
            const float max_lod=static_cast<float>(lights.environment->faces[0].mips.size()-1u);
            const Vec3 env=lights.environment->sample(reflected,roughness*max_lod);
            if (has_brdf_lut) {
                const Vec3 integration=lights.brdf_lut->sample(ndv,roughness,0.0f);
                result+=safe_color(env)*(f0*integration.x+Vec3{integration.y,integration.y,integration.y});
            } else {
                result+=safe_color(env)*fresnel_schlick(ndv,f0);
            }
        }
        if (m.emissive_map&&!m.emissive_map->empty())
            result+=safe_color(m.emissive_factor*m.emissive_map->sample_grad(in.uv.x,in.uv.y,in.uv_dx,in.uv_dy));
        else result+=safe_color(m.emissive_factor);
        return FragmentOutput{safe_color(result),m.alpha_mode==AlphaMode::Blend?alpha:1.0f,false};
    };
}

} // namespace raster
