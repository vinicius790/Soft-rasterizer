#pragma once

#include <cstdint>

#define RASTER_VERSION_MAJOR 10
#define RASTER_VERSION_MINOR 0
#define RASTER_VERSION_PATCH 0
#define RASTER_VERSION_STRING "10.0.0"

namespace raster {
struct Version {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
};
inline constexpr Version version{RASTER_VERSION_MAJOR, RASTER_VERSION_MINOR, RASTER_VERSION_PATCH};
inline constexpr const char* version_string = RASTER_VERSION_STRING;
} // namespace raster
