#pragma once

#include "math.hpp"

namespace raster {

/** Clip a 2D line segment against an axis-aligned rectangle (inclusive bounds).
 *  Returns false when the segment is outside or the inputs are invalid.
 *  On success, both endpoints are replaced by their clipped coordinates.
 */
bool clip_line_segment(Vec2& a, Vec2& b, float xmin, float ymin, float xmax, float ymax);

} // namespace raster
