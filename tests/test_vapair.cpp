// dsp/vapairloops.ti.c: two VA voices' back halves in one loop, against strata_va_back on each
// voice in turn (which tests/test_va.cpp holds to Enaga's own filter, envelope and tail).
//
// Every filter mode, DRV off and on, every pair of starting stages (the paired loops' four
// cases and the single-call fallback for idle and held voices), levels at which stages change
// inside a slice, and a dozen slices of different lengths with state carried. Compared with
// memcmp: the pair must be the two calls bit for bit, the shared bus included.
#include "check.hpp"

#include <cstring>

#include <enaga/dsp.h>

#include "valoops.h"
#include "vapairloops.h"

namespace {

enaga_svf_coefficients svf_coefficients(float g, float k) {
    const float a1 = enaga_reciprocal(1.0f + g * (g + k));
    return {a1, g * a1, g * g * a1, k};
}

}  // namespace

TEST(vapair_the_pair_is_two_fused_back_halves) {
    constexpr int kN = 16;
    // Different voices: their own cutoffs, resonances and (an accented one) shapes.
    const enaga_svf_coefficients a1 = svf_coefficients(0.35f, 1.0f), a2 = svf_coefficients(0.35f, 0.1f);
    const enaga_svf_coefficients b1 = svf_coefficients(0.08f, 1.0f), b2 = svf_coefficients(0.08f, 0.6f);
    const enaga_envelope_shape shape_a = {0.3f, 0.2f, 0.0f, 0.25f, 0};
    const enaga_envelope_shape shape_b = {0.05f, 0.01f, 0.4f, 0.02f, 0};
    const int starts[] = {ENAGA_ENV_ATTACK, ENAGA_ENV_DECAY, ENAGA_ENV_SUSTAIN, ENAGA_ENV_RELEASE,
                          ENAGA_ENV_IDLE, ENAGA_ENV_HOLD};
    const float levels[] = {0.0f, 0.9f, 0.03f};
    const float pres[] = {0.0f, 2.2f};

    int compared = 0;
    for (const float pre : pres) {
        const float inv_pre = pre > 0.0f ? 1.0f / pre : 0.0f;
        for (int mode = STRATA_VA_LP24; mode <= STRATA_VA_HP12; mode++) {
            for (int start_a : starts) {
                for (int start_b : starts) {
                    for (float level : levels) {
                        // r: the reference, two strata_va_back calls; p: the pair.
                        enaga_svf ra1{0.01f, -0.02f}, ra2{0.2f, 0.1f}, rb1{-0.1f, 0.0f}, rb2{0.0f, 0.3f};
                        enaga_svf pa1 = ra1, pa2 = ra2, pb1 = rb1, pb2 = rb2;
                        enaga_envelope ramp_a{start_a, level, 0}, ramp_b{start_b, 1.0f - level, 0};
                        enaga_envelope pamp_a = ramp_a, pamp_b = ramp_b;
                        float rbus[kN], pbus[kN];
                        for (int i = 0; i < kN; i++) rbus[i] = pbus[i] = 0.25f - float(i) * 0.03f;
                        uint32_t seed = 0xBEEFu + uint32_t(mode * 131 + start_a * 17 + start_b);
                        float gain_a = 0.2f, gain_b = 0.7f;
                        for (int slice = 0; slice < 12; slice++) {
                            const int n = 1 + (slice * 5) % kN;
                            float wa[kN], wb[kN];
                            for (int i = 0; i < n; i++) {
                                wa[i] = enaga_bipolar(enaga_xorshift(&seed)) * 1.7f;
                                wb[i] = enaga_bipolar(enaga_xorshift(&seed)) * 0.9f;
                            }
                            const float step_a = slice % 3 == 0 ? -0.01f : 0.004f;
                            const float step_b = slice % 2 == 0 ? 0.006f : -0.002f;
                            strata_va_back(rbus, wa, n, mode, &ra1, &a1, &ra2, &a2, pre, inv_pre,
                                           &ramp_a, &shape_a, 1.3f, gain_a, step_a);
                            strata_va_back(rbus, wb, n, mode, &rb1, &b1, &rb2, &b2, pre, inv_pre,
                                           &ramp_b, &shape_b, 1.3f, gain_b, step_b);
                            const strata_va_lane la = {wa, &pa1, &a1, &pa2, &a2, &pamp_a, &shape_a,
                                                       gain_a, step_a};
                            const strata_va_lane lb = {wb, &pb1, &b1, &pb2, &b2, &pamp_b, &shape_b,
                                                       gain_b, step_b};
                            strata_va_back_pair(pbus, n, mode, pre, inv_pre, 1.3f, &la, &lb);
                            gain_a += step_a * float(n);
                            gain_b += step_b * float(n);

                            CHECK(std::memcmp(rbus, pbus, sizeof rbus) == 0);
                            CHECK(std::memcmp(&ra1, &pa1, sizeof ra1) == 0);
                            CHECK(std::memcmp(&ra2, &pa2, sizeof ra2) == 0);
                            CHECK(std::memcmp(&rb1, &pb1, sizeof rb1) == 0);
                            CHECK(std::memcmp(&rb2, &pb2, sizeof rb2) == 0);
                            CHECK(std::memcmp(&ramp_a, &pamp_a, sizeof ramp_a) == 0);
                            CHECK(std::memcmp(&ramp_b, &pamp_b, sizeof ramp_b) == 0);
                            compared++;
                        }
                    }
                }
            }
        }
    }
    CHECK_EQ(compared, 2 * 4 * 6 * 6 * 3 * 12);
}

TEST(vapair_an_empty_slice_touches_nothing) {
    const enaga_svf_coefficients c = svf_coefficients(0.2f, 0.5f);
    const enaga_envelope_shape shape = {0.3f, 0.2f, 0.5f, 0.25f, 0};
    enaga_svf s1{0.1f, 0.2f}, s2{0.3f, 0.4f};
    enaga_envelope amp{ENAGA_ENV_DECAY, 0.8f, 0};
    float out[1] = {0.5f}, work[1] = {1.0f};
    const strata_va_lane lane = {work, &s1, &c, &s2, &c, &amp, &shape, 1.0f, 0.0f};
    strata_va_back_pair(out, 0, STRATA_VA_LP24, 0.0f, 0.0f, 1.0f, &lane, &lane);
    CHECK_EQ(out[0], 0.5f);
    CHECK_EQ(s1.s1, 0.1f);
    CHECK_EQ(s2.s2, 0.4f);
    CHECK_EQ(amp.stage, ENAGA_ENV_DECAY);
    CHECK_EQ(amp.level, 0.8f);
}
