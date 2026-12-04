#include "lzunpack.hpp"

namespace strata {

namespace {

// One varint at `in[pos]`, moving `pos` past it. False when it runs off the end, is longer than
// five bytes or does not fit 32 bits.
bool read_varint(const uint8_t *in, uint32_t in_bytes, uint32_t &pos, uint32_t &value) {
    uint32_t v = 0;
    for (int i = 0; i < 5; i++) {
        if (pos >= in_bytes) return false;
        const uint32_t byte = in[pos++];
        if (i == 4 && byte > 0x0Fu) return false;   // bits past 32
        v |= (byte & 0x7Fu) << (7 * i);
        if ((byte & 0x80u) == 0) {
            value = v;
            return true;
        }
    }
    return false;
}

}  // namespace

int32_t lz_unpack(const uint8_t *in, uint32_t in_bytes, uint8_t *out, uint32_t max) {
    if (in == nullptr || out == nullptr || max > 0x7FFFFFFFu) return -1;
    uint32_t pos = 0;
    uint32_t done = 0;
    for (;;) {
        uint32_t literals = 0;
        if (!read_varint(in, in_bytes, pos, literals)) return -1;
        if (literals > in_bytes - pos || literals > max - done) return -1;
        for (uint32_t i = 0; i < literals; i++) out[done + i] = in[pos + i];
        pos += literals;
        done += literals;

        uint32_t code = 0;
        if (!read_varint(in, in_bytes, pos, code)) return -1;
        if (code == 0) {
            // The end, and it must be the stream's end too: trailing bytes mean the stream is not
            // what the encoder wrote.
            return pos == in_bytes ? int32_t(done) : -1;
        }
        uint32_t back = 0;
        if (!read_varint(in, in_bytes, pos, back)) return -1;
        if (code > 0xFFFFFFFFu - kLzMinMatch) return -1;
        const uint32_t length = code + kLzMinMatch;
        if (back == 0 || back > done || length > max - done) return -1;
        // Byte by byte, forward: an overlapping match reads what it has just written.
        const uint8_t *from = out + (done - back);
        for (uint32_t i = 0; i < length; i++) out[done + i] = from[i];
        done += length;
    }
}

}  // namespace strata
