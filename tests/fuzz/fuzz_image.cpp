#include "raster/texture.hpp"
#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0u || size > 1024u * 1024u) return 0;
    raster::Texture texture;
    (void)raster::load_image_texture_from_memory(data, size, texture, raster::TextureColorSpace::SRGB);
    return 0;
}
