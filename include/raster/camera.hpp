#pragma once

#include "raster/export.hpp"

#include "math.hpp"
#include <string>

namespace raster {

enum class ProjectionType { Perspective, Orthographic };

/** Explicit camera value type; all dimensions and planes are validated. */
struct RASTER_API Camera {
    Vec3 position{0.0f,0.0f,4.0f};
    Vec3 target{0.0f,0.0f,0.0f};
    Vec3 up{0.0f,1.0f,0.0f};
    ProjectionType projection_type = ProjectionType::Perspective;
    float vertical_fov_radians = 60.0f*kPi/180.0f;
    float orthographic_height = 4.0f;
    float near_plane = 0.1f;
    float far_plane = 100.0f;

    Mat4 view_matrix() const;
    Mat4 projection_matrix(float aspect_ratio) const;
    bool validate(std::string* error = nullptr) const;
};

Mat4 orthographic(float left,float right,float bottom,float top,float near_plane,float far_plane);

} // namespace raster
