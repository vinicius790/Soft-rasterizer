#include "internal/minijson.hpp"
#include <cstddef>
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size > 1024u * 1024u) return 0;
    try {
        const std::string input(reinterpret_cast<const char*>(data), size);
        raster::detail::JsonValue value;
        std::string error;
        (void)raster::detail::JsonParser(input).parse(value, error);
    } catch (...) {
        // Malformed input is expected; crashes and sanitizer diagnostics are not.
    }
    return 0;
}
