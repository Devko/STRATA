#include "starterpack.hpp"

#include "lzunpack.hpp"

namespace strata {

int32_t starter_unpack(const StarterFile &file, uint8_t *out, uint32_t max) {
    if (file.offset > starter_packed_bytes() ||
        file.packed_bytes > starter_packed_bytes() - file.offset) {
        return -1;
    }
    const int32_t got = lz_unpack(starter_packed() + file.offset, file.packed_bytes, out, max);
    return got == int32_t(file.raw_bytes) ? got : -1;
}

}  // namespace strata
