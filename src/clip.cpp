#include "raster/line_clip.hpp"

#include <cmath>

namespace raster {
namespace {
constexpr unsigned left_bit=1u;
constexpr unsigned right_bit=2u;
constexpr unsigned bottom_bit=4u;
constexpr unsigned top_bit=8u;

unsigned outcode(Vec2 p,float xmin,float ymin,float xmax,float ymax) {
    unsigned code=0;
    if (p.x<xmin) code|=left_bit;
    else if (p.x>xmax) code|=right_bit;
    if (p.y<ymin) code|=bottom_bit;
    else if (p.y>ymax) code|=top_bit;
    return code;
}
} // namespace

bool clip_line_segment(Vec2& a,Vec2& b,float xmin,float ymin,float xmax,float ymax) {
    if (!finite(a)||!finite(b)||!std::isfinite(xmin)||!std::isfinite(ymin)||
        !std::isfinite(xmax)||!std::isfinite(ymax)||xmin>xmax||ymin>ymax) return false;

    // Cohen–Sutherland requires at most four boundary intersections. The
    // iteration cap is defensive against floating-point corner cases.
    for (int iteration=0;iteration<8;++iteration) {
        const unsigned ca=outcode(a,xmin,ymin,xmax,ymax);
        const unsigned cb=outcode(b,xmin,ymin,xmax,ymax);
        if ((ca|cb)==0) return true;
        if ((ca&cb)!=0) return false;

        const unsigned code=ca?ca:cb;
        const Vec2 delta=b-a;
        Vec2 intersection{};
        if (code&top_bit) {
            if (std::fabs(delta.y)<=kEpsilon) return false;
            intersection={a.x+delta.x*((ymax-a.y)/delta.y),ymax};
        } else if (code&bottom_bit) {
            if (std::fabs(delta.y)<=kEpsilon) return false;
            intersection={a.x+delta.x*((ymin-a.y)/delta.y),ymin};
        } else if (code&right_bit) {
            if (std::fabs(delta.x)<=kEpsilon) return false;
            intersection={xmax,a.y+delta.y*((xmax-a.x)/delta.x)};
        } else {
            if (std::fabs(delta.x)<=kEpsilon) return false;
            intersection={xmin,a.y+delta.y*((xmin-a.x)/delta.x)};
        }
        if (!finite(intersection)) return false;
        if (code==ca) a=intersection;
        else b=intersection;
    }
    return false;
}

} // namespace raster
