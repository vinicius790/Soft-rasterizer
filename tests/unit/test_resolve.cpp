#include "raster/framebuffer.hpp"
#include <stdexcept>
int main() {
 raster::Framebuffer fb(2,2);fb.color[0]={0,0,0,255};fb.color[1]={100,0,0,255};fb.color[2]={200,0,0,255};fb.color[3]={100,0,0,255};fb.depth[2]=0.2f;
 auto out=raster::resolve_supersampled(fb,2);
 // sRGB-encoded samples are resolved in linear light (not averaged as bytes).
 if(out.width!=1 || out.color[0].r!=126 || out.depth[0]!=0.2f) return 1;
 try {fb.resize(-1,2);return 2;} catch(const std::invalid_argument&) {}
 if(fb.width!=2 || fb.color.size()!=4)return 3;
 try {raster::resolve_supersampled(fb,3);return 4;}catch(const std::invalid_argument&){}
 return 0;
}
