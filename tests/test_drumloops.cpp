// dsp/drumloops.ti.c: the hat's fused back half against the three passes it replaced.
//
// strata_hat_back exists for cl6x's sake (two filter recurrences in one loop overlap), and it must
// not change a sample to get there. The passes it replaced are still in the build, so the test
// runs them beside it -- every mode the hat uses, odd and short lengths, loud input that drives
// the VCA's clip, state carried from one call into the next -- and compares with `==`.
#include "check.hpp"

#include <cstring>

#include <enaga/dsp.h>

#include "drumloops.h"
#include "filterloops.h"

namespace {

void signal(float *x, int n, uint32_t &s) {
    for (int i = 0; i < n; i++) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        x[i] = float(int32_t(s)) * (1.5f / 2147483648.0f);
    }
}

enaga_svf_coefficients coefficients(float g, float k) {
    enaga_svf_coefficients c;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    c.k = k;
    c.a1 = a1;
    c.a2 = g * a1;
    c.a3 = g * c.a2;
    return c;
}

}  // namespace

TEST(drumloops_the_hat_back_half_is_bit_exact_against_its_three_passes) {
    const enaga_svf_coefficients band = coefficients(0.9f, 0.6f), high = coefficients(0.3f, 1.4f);
    const int lengths[] = {1, 2, 7, 16, 63, 64, 0, 33};
    enaga_svf a_band{}, a_high{}, b_band{}, b_high{};
    uint32_t seed = 0xC0FFEEu;
    float level = 0.3f;
    for (int round = 0; round < 40; round++) {
        for (const int n : lengths) {
            float x[64], env[64], passes[64], fused[64];
            signal(x, n, seed);
            for (int i = 0; i < n; i++) env[i] = 1.0f - float(i) * (1.0f / 64.0f);
            std::memcpy(passes, x, sizeof x);
            std::memcpy(fused, x, sizeof x);

            strata_svf_inplace(&a_band, &band, ENAGA_SVF_BAND, passes, n);
            strata_hat_vca(passes, env, n, level);
            strata_svf_inplace(&a_high, &high, ENAGA_SVF_HIGH, passes, n);

            strata_hat_back(fused, env, n, &b_band, &band, &b_high, &high, level);

            CHECK(std::memcmp(passes, fused, sizeof(float) * size_t(n)) == 0);
            CHECK(std::memcmp(&a_band, &b_band, sizeof a_band) == 0);
            CHECK(std::memcmp(&a_high, &b_high, sizeof a_high) == 0);
        }
        level = level < 1.0f ? level + 0.05f : 0.3f;
    }
}

TEST(drumloops_the_rng_skip_leaves_the_state_noise_would) {
    // KICK steps its noise generator with strata_rng_skip while its click path is spent, so the
    // next hit draws the noise it always did: the state must be exactly what enaga_noise_add
    // leaves after the same number of samples.
    uint32_t a = 0x5F2A41C7u, b = a;
    float scratch[64] = {};
    const int lengths[] = {1, 64, 0, 17, 63, 2};
    for (int round = 0; round < 50; round++) {
        for (const int n : lengths) {
            enaga_noise_add(&a, scratch, n, 1.0f);
            strata_rng_skip(&b, n);
            CHECK_EQ(a, b);
        }
    }
}

// PERC's FM pair moved from perc.cpp into strata_perc_fm for cl6x. The C++ loop it replaced, kept
// here as it was, against the kernel: sweeps, indices and ratios from gentle to the caps, phases
// that wrap, odd lengths, state carried from one call into the next. Compared with `==`.
namespace {

void perc_fm_reference(float *out, int n, float &carrier_phase, float &mod_phase, float &index,
                       float &sweep, float dt_carrier, float dt_mod, float sweep_amount,
                       float sweep_decay, float index_decay, float cap) {
    for (int i = 0; i < n; i++) {
        const float bend = 1.0f + sweep_amount * sweep;
        sweep *= sweep_decay;
        float dp_mod = dt_mod * bend;
        dp_mod = dp_mod > cap ? cap : dp_mod;
        float dp_carrier = dt_carrier * bend;
        dp_carrier = dp_carrier > cap ? cap : dp_carrier;
        mod_phase += dp_mod;
        mod_phase -= mod_phase >= 1.0f ? 1.0f : 0.0f;
        carrier_phase += dp_carrier;
        carrier_phase -= carrier_phase >= 1.0f ? 1.0f : 0.0f;
        out[i] = enaga_sin_turns(carrier_phase + index * enaga_sin_turns(mod_phase));
        index *= index_decay;
    }
}

}  // namespace

TEST(drumloops_the_perc_fm_pair_is_bit_exact_against_the_loop_it_replaced) {
    struct Case { float dt_c, ratio, sweep_amount, sweep_decay, index, index_decay; };
    const Case cases[] = {
        {300.0f / 48000.0f, 1.0f, 0.0f, 0.999f, 0.0f, 0.999f},
        {60.0f / 48000.0f, 1.41f, 4.0f, 0.995f, 3.0f, 0.9995f},
        {1800.0f / 48000.0f, 3.5f, 8.0f, 0.98f, 12.0f, 0.99f},
        {0.2f, 2.7f, 6.0f, 0.9999f, 1.5f, 0.9f},   // the bend pushes both increments to the cap
    };
    const int lengths[] = {64, 1, 7, 33, 64, 2, 64};
    for (const Case &c : cases) {
        float a_cp = 0.0f, a_mp = 0.25f, a_ix = c.index, a_sw = 1.0f;
        float b_cp = a_cp, b_mp = a_mp, b_ix = a_ix, b_sw = a_sw;
        float a[64], b[64];
        for (int round = 0; round < 40; round++) {
            for (int n : lengths) {
                const float dt_mod = c.dt_c * c.ratio;
                strata_perc_fm(a, n, &a_cp, &a_mp, &a_ix, &a_sw, c.dt_c, dt_mod, c.sweep_amount,
                               c.sweep_decay, c.index_decay, 0.49f);
                perc_fm_reference(b, n, b_cp, b_mp, b_ix, b_sw, c.dt_c, dt_mod, c.sweep_amount,
                                  c.sweep_decay, c.index_decay, 0.49f);
                CHECK(std::memcmp(a, b, sizeof(float) * size_t(n)) == 0);
            }
        }
        CHECK(a_cp == b_cp);
        CHECK(a_mp == b_mp);
        CHECK(a_ix == b_ix);
        CHECK(a_sw == b_sw);
    }
}

namespace {

// The hat's six squares, all at `hz`, with no noise: `n` samples into out.
void hat_squares_at(float hz, float *out, int n, bool spread) {
    uint32_t phase[STRATA_HAT_OSCILLATORS] = {};
    uint32_t step[STRATA_HAT_OSCILLATORS];
    float scale[STRATA_HAT_OSCILLATORS];
    for (int j = 0; j < STRATA_HAT_OSCILLATORS; j++) {
        const double f = spread ? double(hz) * (1.0 + 0.37 * j) : double(hz);
        step[j] = uint32_t(f / 48000.0 * 4294967296.0);
        scale[j] = -0.165f / float(step[j]);
    }
    uint32_t hold_phase = 0, rng = 0x1234567u;
    float hold = 0.0f;
    strata_hat_squares(out, n, phase, step, scale, 0u, &hold_phase, &hold, &rng, 0.0f);
}

double tone(const float *x, int n, double hz) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; i++) {
        const double w = 2.0 * 3.14159265358979323846 * hz * i / 48000.0;
        re += x[i] * __builtin_cos(w);
        im += x[i] * __builtin_sin(w);
    }
    return 2.0 * __builtin_sqrt(re * re + im * im) / n;
}

}  // namespace

TEST(drumloops_the_hat_squares_are_the_old_squares_between_their_edges) {
    // Six oscillators at spread frequencies. Wherever no oscillator crossed an edge in the last
    // sample, the output is the old mix exactly: 0.33 x (how many are high) - 1, to rounding.
    static float out[4800];
    hat_squares_at(410.0f, out, 4800, true);
    uint32_t phase[STRATA_HAT_OSCILLATORS] = {};
    int flat = 0;
    for (int i = 0; i < 4800; i++) {
        int high = 0;
        bool edge = false;
        for (int j = 0; j < STRATA_HAT_OSCILLATORS; j++) {
            const uint32_t step = uint32_t(410.0 * (1.0 + 0.37 * j) / 48000.0 * 4294967296.0);
            const uint32_t before = phase[j];
            phase[j] += step;
            high += int(phase[j] >> 31);
            edge = edge || (before >> 31) != (phase[j] >> 31);
        }
        if (edge) continue;
        flat++;
        CHECK_NEAR(out[i], 0.33f * float(high) - 1.0f, 2e-4f);
    }
    CHECK(flat > 3000);
}

TEST(drumloops_the_hat_squares_fold_back_less_than_naive_ones) {
    // A square at 7 kHz has its fifth harmonic at 35 kHz, which a naive square folds to 13 kHz
    // at a fifth of the fundamental. Averaging each edge over its sample takes that to under a
    // twelfth, and leaves the fundamental within half a dB.
    static float out[48000];
    hat_squares_at(7000.0f, out, 48000, false);
    const double fundamental = tone(out, 48000, 7000.0), folded = tone(out, 48000, 13000.0);
    CHECK(fundamental > 0.95 * (4.0 / 3.14159265) * 0.99);      // six squares sum to 0.99
    CHECK(folded < fundamental / 12.0);
    CHECK(folded > fundamental / 30.0);                         // band-limited, not band-free
}

TEST(drumloops_the_snare_pair_starts_sharp_and_settles) {
    // With no snap the two phases are the plain accumulators they always were, bit for bit.
    static float plain[4096], snapped[4096];
    float pa = 0.0f, pb = 0.25f, snap = 0.0f;
    strata_snare_pair(plain, 4096, 0.004f, 0.00588f, &pa, &pb, &snap, 0.9965f);
    float ra = 0.0f, rb = 0.25f;
    for (int i = 0; i < 4096; i++) {
        ra += 0.004f;
        ra -= ra >= 1.0f ? 1.0f : 0.0f;
        rb += 0.00588f;
        rb -= rb >= 1.0f ? 1.0f : 0.0f;
    }
    CHECK(snap == 0.0f);
    CHECK(pa == ra);
    CHECK(pb == rb);

    // With it, the first samples advance 1.35 times as fast, and the extra phase the snap adds
    // in all is dp x snap / (1 - decay): a geometric series.
    float qa = 0.0f, qb = 0.25f, s = 0.35f;
    strata_snare_pair(snapped, 16, 0.0001f, 0.0f, &qa, &qb, &s, 0.9965f);
    CHECK(qa > 16.0f * 0.0001f * 1.33f && qa < 16.0f * 0.0001f * 1.35f);
    CHECK(s < 0.35f && s > 0.33f);
    qa = 0.0f;
    s = 0.35f;
    strata_snare_pair(snapped, 4096, 0.0001f, 0.0f, &qa, &qb, &s, 0.9965f);
    CHECK(s == 0.0f);              // gone, and at rest in exactly 0 rather than a denormal
    CHECK_NEAR(qa, 0.0001f * (4096.0f + 0.35f / 0.0035f), 2e-4f);
}
