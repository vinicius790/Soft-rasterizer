#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace raster {

constexpr float kEpsilon = 1.0e-7f;
constexpr float kPi = 3.14159265358979323846f;

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    constexpr Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    constexpr Vec3 operator*(Vec3 o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3& operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(Vec3 o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    float& operator[](int i) { assert(i >= 0 && i < 3); return i == 0 ? x : (i == 1 ? y : z); }
    float operator[](int i) const { assert(i >= 0 && i < 3); return i == 0 ? x : (i == 1 ? y : z); }
};

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    constexpr Vec4() = default;
    constexpr Vec4(float x_, float y_, float z_, float w_ = 1.0f) : x(x_), y(y_), z(z_), w(w_) {}
    explicit constexpr Vec4(Vec3 v, float w_ = 1.0f) : x(v.x), y(v.y), z(v.z), w(w_) {}
    constexpr Vec4 operator+(Vec4 o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    constexpr Vec4 operator-(Vec4 o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    constexpr Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    float& operator[](int i) { assert(i >= 0 && i < 4); return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    float operator[](int i) const { assert(i >= 0 && i < 4); return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    constexpr Vec3 xyz() const { return {x, y, z}; }
};

inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec2 v) { return std::sqrt(dot(v, v)); }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) {
    const float l2 = dot(v, v);
    return std::isfinite(l2) && l2 > kEpsilon * kEpsilon ? v * (1.0f / std::sqrt(l2)) : Vec3{};
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a * (1.0f - t) + b * t; }
inline Vec2 lerp(Vec2 a, Vec2 b, float t) { return a * (1.0f - t) + b * t; }
inline float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
inline bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }
inline bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
inline bool finite(Vec4 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::isfinite(v.w); }
inline Vec3 reflect(Vec3 incident, Vec3 normal) { return incident - normal * (2.0f * dot(incident, normal)); }

struct Mat4 {
    float m[16]{}; // column-major

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }

    float& operator()(int row, int col) { return m[col * 4 + row]; }
    float operator()(int row, int col) const { return m[col * 4 + row]; }

    Vec4 operator*(Vec4 v) const {
        return {
            (*this)(0,0) * v.x + (*this)(0,1) * v.y + (*this)(0,2) * v.z + (*this)(0,3) * v.w,
            (*this)(1,0) * v.x + (*this)(1,1) * v.y + (*this)(1,2) * v.z + (*this)(1,3) * v.w,
            (*this)(2,0) * v.x + (*this)(2,1) * v.y + (*this)(2,2) * v.z + (*this)(2,3) * v.w,
            (*this)(3,0) * v.x + (*this)(3,1) * v.y + (*this)(3,2) * v.z + (*this)(3,3) * v.w
        };
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r{};
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row)
                for (int k = 0; k < 4; ++k)
                    r(row, c) += (*this)(row, k) * b(k, c);
        return r;
    }
};

inline Mat4 translate(Vec3 t) {
    Mat4 r = Mat4::identity();
    r(0,3) = t.x; r(1,3) = t.y; r(2,3) = t.z;
    return r;
}
inline Mat4 scale(Vec3 s) {
    Mat4 r{};
    r(0,0) = s.x; r(1,1) = s.y; r(2,2) = s.z; r(3,3) = 1.0f;
    return r;
}
inline Mat4 rotate_y(float rad) {
    Mat4 r = Mat4::identity();
    const float c = std::cos(rad), s = std::sin(rad);
    r(0,0) = c; r(0,2) = s; r(2,0) = -s; r(2,2) = c;
    return r;
}
inline Mat4 rotate_x(float rad) {
    Mat4 r = Mat4::identity();
    const float c = std::cos(rad), s = std::sin(rad);
    r(1,1) = c; r(1,2) = -s; r(2,1) = s; r(2,2) = c;
    return r;
}

/** Determinant of the model transform's linear 3x3 component. */
inline double linear_determinant(const Mat4& model) {
    const double a=model(0,0), b=model(0,1), c=model(0,2);
    const double d=model(1,0), e=model(1,1), f=model(1,2);
    const double g=model(2,0), h=model(2,1), i=model(2,2);
    return a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
}

/** Orientation of a nonsingular model transform: +1 preserves winding, -1 mirrors it. */
inline float linear_orientation_sign(const Mat4& model) {
    const double det=linear_determinant(model);
    return std::isfinite(det)&&det<0.0?-1.0f:1.0f;
}

/** Returns a normal matrix (inverse-transpose of the model's upper-left 3x3).
 *  False means the transform is singular or non-finite. */
inline bool make_normal_matrix(const Mat4& model, Mat4& out) {
    const double a=model(0,0), b=model(0,1), c=model(0,2);
    const double d=model(1,0), e=model(1,1), f=model(1,2);
    const double g=model(2,0), h=model(2,1), i=model(2,2);
    const double A=e*i-f*h, B=f*g-d*i, C=d*h-e*g;
    const double det=a*A+b*B+c*C;
    const double scale_value=std::max({std::fabs(a),std::fabs(b),std::fabs(c),std::fabs(d),std::fabs(e),
                                       std::fabs(f),std::fabs(g),std::fabs(h),std::fabs(i)});
    if (!std::isfinite(det)||!std::isfinite(scale_value)||scale_value==0.0||
        std::fabs(det)<=std::numeric_limits<double>::epsilon()*64.0*scale_value*scale_value*scale_value) return false;
    const double inv=1.0/det;
    const double values[9]={A*inv,(c*h-b*i)*inv,(b*f-c*e)*inv,
                            B*inv,(a*i-c*g)*inv,(c*d-a*f)*inv,
                            C*inv,(b*g-a*h)*inv,(a*e-b*d)*inv};
    for (double value:values)
        if (!std::isfinite(value)||std::fabs(value)>std::numeric_limits<float>::max()) return false;
    out=Mat4::identity();
    out(0,0)=static_cast<float>(values[0]); out(0,1)=static_cast<float>(values[1]); out(0,2)=static_cast<float>(values[2]);
    out(1,0)=static_cast<float>(values[3]); out(1,1)=static_cast<float>(values[4]); out(1,2)=static_cast<float>(values[5]);
    out(2,0)=static_cast<float>(values[6]); out(2,1)=static_cast<float>(values[7]); out(2,2)=static_cast<float>(values[8]);
    return true;
}
inline Vec3 transform_normal(const Mat4& normal_matrix, Vec3 n) {
    return normalize((normal_matrix * Vec4(n, 0.0f)).xyz());
}

/** Right-handed look-at matrix. */
inline Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) {
    const Vec3 f = normalize(target - eye);
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    Mat4 r = Mat4::identity();
    r(0,0)=s.x; r(0,1)=s.y; r(0,2)=s.z;
    r(1,0)=u.x; r(1,1)=u.y; r(1,2)=u.z;
    r(2,0)=-f.x; r(2,1)=-f.y; r(2,2)=-f.z;
    r(0,3)=-dot(s,eye); r(1,3)=-dot(u,eye); r(2,3)=dot(f,eye);
    return r;
}

/** Right-handed perspective projection with OpenGL NDC Z in [-1, 1]. */
inline Mat4 perspective(float fovy, float aspect, float znear, float zfar) {
    if (!(std::isfinite(fovy) && std::isfinite(aspect) && std::isfinite(znear) && std::isfinite(zfar)) ||
        fovy <= 0.0f || fovy >= kPi || aspect <= 0.0f || znear <= 0.0f || zfar <= znear)
        return Mat4{};
    const float t = std::tan(fovy * 0.5f);
    if (!std::isfinite(t) || std::fabs(t) <= kEpsilon) return Mat4{};
    Mat4 r{};
    r(0,0)=1.0f/(aspect*t); r(1,1)=1.0f/t;
    r(2,2)=-(zfar+znear)/(zfar-znear);
    r(2,3)=-(2.0f*zfar*znear)/(zfar-znear);
    r(3,2)=-1.0f;
    return r;
}

/** Screen-space affine barycentric weights. Degenerate triangles return zero. */
inline Vec3 barycentric(Vec2 a, Vec2 b, Vec2 c, Vec2 p) {
    const float area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    if (!std::isfinite(area) || std::fabs(area) < 1.0e-12f) return {};
    const float inv=1.0f/area;
    const float w0=((b.y-c.y)*(p.x-c.x)+(c.x-b.x)*(p.y-c.y))*inv;
    const float w1=((c.y-a.y)*(p.x-c.x)+(a.x-c.x)*(p.y-c.y))*inv;
    return {w0,w1,1.0f-w0-w1};
}

/** Homogeneous clip-plane distances. Plane order: +X, -X, +Y, -Y, +Z, -Z. */
inline float clip_plane_dist(const Vec4& v, int plane) {
    switch (plane) {
        case 0: return v.w-v.x;
        case 1: return v.w+v.x;
        case 2: return v.w-v.y;
        case 3: return v.w+v.y;
        case 4: return v.w-v.z;
        case 5: return v.w+v.z;
        default: return -std::numeric_limits<float>::infinity();
    }
}
inline float clip_intersect_t(float da, float db) {
    const float denom=da-db;
    if (!std::isfinite(denom) || std::fabs(denom) <= 1.0e-20f) return 0.0f;
    return std::clamp(da/denom, 0.0f, 1.0f);
}

} // namespace raster
