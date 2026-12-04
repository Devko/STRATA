// A small LZ77 decoder for data built into the app (core/starterpack.hpp: the starter projects).
// tools/starter_pack.py is the encoder; the format is simple enough that both fit on a page.
//
// A stream is a run of tokens. Each token is
//
//   varint L      literal bytes that follow, 0 or more
//   L bytes       copied to the output as they are
//   varint M      0: the stream ends here. Otherwise a match of M + 3 bytes...
//   varint D      ...starting D bytes back in the output (1 <= D <= bytes written so far)
//
// A varint is 7 bits a byte, low bits first, the top bit set on every byte but the last, at most
// five bytes and below 2^32. A match may overlap what it writes (D smaller than its length), which
// is how a long run of one byte packs: one literal, then a match one byte back.
//
// The decoder trusts nothing: every read and write is bounds-checked, and a stream that runs off
// its end, points before the output's start, overflows `max` or never ends is refused. Plain C++,
// no allocation; about a millisecond for a 100 KB file on the C674x.
#pragma once

#include <cstdint>

namespace strata {

// The shortest match the format can say (M = 0 is the end).
constexpr uint32_t kLzMinMatch = 3;

// Decode `in` (`in_bytes` long) into `out`, which holds `max` bytes. The decoded length, or -1
// for a stream that is damaged or does not fit.
int32_t lz_unpack(const uint8_t *in, uint32_t in_bytes, uint8_t *out, uint32_t max);

}  // namespace strata
