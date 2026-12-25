#include "raster/camera.hpp"

#include <cmath>
#include <stdexcept>

namespace raster {

Mat4 orthographic(float left,float right,float bottom,float top,float near_plane,float far_plane) {
    if (!std::isfinite(left)||!std::isfinite(right)||!std::isfinite(bottom)||!std::isfinite(top)||
        !std::isfinite(near_plane)||!std::isfinite(far_plane)||right<=left||top<=bottom||
        near_plane<=0.0f||far_plane<=near_plane) return Mat4{};
    Mat4 m=Mat4::identity();
    m(0,0)=2.0f/(right-left); m(1,1)=2.0f/(top-bottom); m(2,2)=-2.0f/(far_plane-near_plane);
    m(0,3)=-(right+left)/(right-left); m(1,3)=-(top+bottom)/(top-bottom);
    m(2,3)=-(far_plane+near_plane)/(far_plane-near_plane);
    return m;
}

bool Camera::validate(std::string* error) const {
    auto fail=[&](const char* message){if(error)*error=message;return false;};
    if (!finite(position)||!finite(target)||!finite(up)) return fail("camera vectors must be finite");
    if (dot(target-position,target-position)<=kEpsilon*kEpsilon) return fail("camera position and target must differ");
    if (dot(cross(target-position,up),cross(target-position,up))<=kEpsilon*kEpsilon) return fail("camera up vector must not be parallel to view direction");
    if (!std::isfinite(near_plane)||!std::isfinite(far_plane)||near_plane<=0.0f||far_plane<=near_plane) return fail("camera clipping planes are invalid");
    if (projection_type==ProjectionType::Perspective) {
        if (!std::isfinite(vertical_fov_radians)||vertical_fov_radians<=0.0f||vertical_fov_radians>=kPi) return fail("camera field of view must be in (0, pi)");
    } else if (!std::isfinite(orthographic_height)||orthographic_height<=0.0f) return fail("orthographic height must be positive");
    if (error) error->clear();
    return true;
}

Mat4 Camera::view_matrix() const {
    std::string error;
    if (!validate(&error)) throw std::invalid_argument("invalid camera: "+error);
    return look_at(position,target,up);
}

Mat4 Camera::projection_matrix(float aspect) const {
    std::string error;
    if (!validate(&error)) throw std::invalid_argument("invalid camera: "+error);
    if (!std::isfinite(aspect)||aspect<=0.0f) throw std::invalid_argument("camera aspect ratio must be positive and finite");
    if (projection_type==ProjectionType::Perspective) return perspective(vertical_fov_radians,aspect,near_plane,far_plane);
    const float half_h=orthographic_height*0.5f,half_w=half_h*aspect;
    return orthographic(-half_w,half_w,-half_h,half_h,near_plane,far_plane);
}

} // namespace raster
