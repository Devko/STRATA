// dsp/ringcodec.h: the 16-bit samples the send effects' rings hold.
#include "check.hpp"

#include <cstdint>
#include <initializer_list>

#include "ringcodec.h"

namespace {

float magnitude(float x) { return x < 0.0f ? -x : x; }

// The worst relative error of a round trip over a sweep of magnitudes from `low` to `high`, both
// signs, at many mantissas.
template <typename Put, typename Get>
float worst_relative(Put put, Get get, float low, float high) {
    float worst = 0.0f;
    for (float m = low; m < high; m *= 1.0137f) {
        for (float sign : {1.0f, -1.0f}) {
            const float x = sign * m;
            const float y = get(put(x));
            const float e = magnitude(y - x) / magnitude(x);
            worst = e > worst ? e : worst;
            if ((y < 0.0f) != (x < 0.0f)) return 1.0f;   // the sign must survive
        }
    }
    return worst;
}

}  // namespace

TEST(ringcodec_the_reverbs_format_keeps_eight_significant_bits_at_every_level) {
    // Rounded to nearest with 7 stored mantissa bits: at most half of 2^-7, relative.
    const float worst = worst_relative(strata_ring_put, strata_ring_get, 1e-30f, 1e30f);
    CHECK(worst <= 1.0f / 256.0f + 1e-7f);
    CHECK(worst > 1.0f / 1024.0f);   // and it is a 16-bit format, not a float in disguise
    CHECK(strata_ring_get(strata_ring_put(0.0f)) == 0.0f);
    CHECK(strata_ring_get(strata_ring_put(1.0f)) == 1.0f);
    CHECK(strata_ring_get(strata_ring_put(-0.5f)) == -0.5f);
}

TEST(ringcodec_the_echoes_format_keeps_eleven_significant_bits_from_minus_120_db_to_2048) {
    // 10 stored mantissa bits: at most half of 2^-10, relative, across its whole range.
    const float worst = worst_relative(strata_echo_put, strata_echo_get, 1.0e-6f, 2000.0f);
    CHECK(worst <= 1.0f / 2048.0f + 1e-7f);
    CHECK(worst > 1.0f / 8192.0f);
    CHECK(strata_echo_get(strata_echo_put(0.0f)) == 0.0f);
    CHECK(strata_echo_get(strata_echo_put(1.0f)) == 1.0f);
    CHECK(strata_echo_get(strata_echo_put(-0.25f)) == -0.25f);
    CHECK(strata_echo_get(strata_echo_put(1024.0f)) == 1024.0f);
    // Below 2^-20 it fades to nothing rather than wrapping into something loud.
    CHECK(magnitude(strata_echo_get(strata_echo_put(1e-9f))) < 2e-9f);
    CHECK(magnitude(strata_echo_get(strata_echo_put(-1e-12f))) < 2e-12f);
}

TEST(ringcodec_a_value_written_twice_reads_the_same) {
    // A held loop (the LONG delay's freeze) writes back what it read: that must not drift.
    for (float x = -3.0f; x < 3.0f; x += 0.000371f) {
        const float a = strata_ring_get(strata_ring_put(x));
        CHECK_EQ(strata_ring_get(strata_ring_put(a)), a);
        const float b = strata_echo_get(strata_echo_put(x));
        CHECK_EQ(strata_echo_get(strata_echo_put(b)), b);
    }
}
