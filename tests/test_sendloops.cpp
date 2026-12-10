// dsp/sendloops.ti.c: send A's classic delay (Enaga's loop with a low cut in the feedback and the
// first echo filtered) and send C's BBD ensemble.
#include "check.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <enaga/dsp.hpp>

#include "sendloops.h"

namespace {

constexpr float kRate = 48000.0f;
constexpr int kBlock = 64;

// One pole's corner in Hz as its coefficient (enaga_one_pole_coefficient).
float pole(float hz) { return enaga_one_pole_coefficient(hz, kRate); }

// A 50 Hz + 3 kHz burst into a 100 ms delay at feedback 0.8; the energy of each band in the
// echo of pass `pass` (1 = the first echo), split by a pair of one-poles at 300 Hz.
void echo_bands(float tone, float cut_hz, int pass, double &low, double &high) {
    static enaga::dsp::StereoDelay delay;
    delay.init(1.0f, kRate);
    delay.set(0.1f, 0.8f, tone, false);
    float hp[2] = {0.0f, 0.0f};
    const float cut = cut_hz > 0.0f ? pole(cut_hz) : 0.0f;
    const int period = int(0.1f * kRate);
    const int from = pass * period - 200, to = pass * period + 1800;
    enaga_one_pole split{0.0f};
    const float a = pole(300.0f);
    low = high = 0.0;
    float in[kBlock], l[kBlock], r[kBlock];
    for (int at = 0; at < to; at += kBlock) {
        for (int i = 0; i < kBlock; i++) {
            const int t = at + i;
            const float turns50 = float(t) * 50.0f / kRate, turns3k = float(t) * 3000.0f / kRate;
            in[i] = t < 1600 ? 0.4f * enaga_sin_turns(turns50 - float(int(turns50))) +
                                   0.2f * enaga_sin_turns(turns3k - float(int(turns3k)))
                             : 0.0f;
            l[i] = r[i] = 0.0f;
        }
        strata_classic_delay(&delay.state_, hp, cut, in, in, l, r, kBlock, 1.0f);
        for (int i = 0; i < kBlock; i++) {
            const float lo = enaga_one_pole_step(&split, l[i], a);
            const float hi = l[i] - lo;
            if (at + i >= from && at + i < to) {
                low += double(lo) * lo;
                high += double(hi) * hi;
            }
        }
    }
}

}  // namespace

// ROUTE's LCT works on the classic delay too: the repeats lose their lows pass by pass, as they
// lose their highs to TON, instead of piling up under the kick (the engine review of 2026-12-09:
// a riser's wet ended 3.6 dB over the dry mix at 63 Hz). At 20 Hz it leaves them alone.
TEST(sendloops_the_classic_delay_cuts_the_lows_from_its_repeats) {
    double low_open1, high_open1, low_open4, high_open4, low_cut4, high_cut4;
    echo_bands(1.0f, 20.0f, 1, low_open1, high_open1);
    echo_bands(1.0f, 20.0f, 4, low_open4, high_open4);
    echo_bands(1.0f, 250.0f, 4, low_cut4, high_cut4);
    const double open_db = 10.0 * __builtin_log10(low_open4 / low_open1);
    const double cut_db = 10.0 * __builtin_log10(low_cut4 / low_open4);
    const double cut_high_db = 10.0 * __builtin_log10(high_cut4 / high_open4);
    std::printf("    50 Hz in the 4th echo: %.1f dB of the 1st open, LCT 250 Hz %.1f dB more; "
                "3 kHz %.1f dB\n", open_db, cut_db, cut_high_db);
    CHECK(open_db > -9.0);       // feedback 0.8 three more times: -5.8 dB, nothing taken
    CHECK(cut_db < -12.0);       // the lows go
    CHECK(cut_high_db > -1.5);   // the highs stay
}

// TON shapes the first echo too: it used to be the unfiltered read, and only the repeats darkened.
TEST(sendloops_the_classic_delays_first_echo_goes_through_ton) {
    double low_bright, high_bright, low_dark, high_dark;
    echo_bands(1.0f, 20.0f, 1, low_bright, high_bright);
    echo_bands(0.0f, 20.0f, 1, low_dark, high_dark);
    const double dark_db = 10.0 * __builtin_log10(high_dark / high_bright);
    std::printf("    3 kHz in the first echo at TON 0: %.1f dB\n", dark_db);
    CHECK(dark_db < -6.0);
    CHECK(10.0 * __builtin_log10(low_dark / low_bright) > -1.0);
}

// Ping-pong at the top feedback with the low cut and a dark tone stays bounded, and a block of
// any length gives the same samples as blocks of 64 (the chunks keep the reads before the writes).
TEST(sendloops_the_classic_delay_is_bounded_and_block_length_free) {
    static enaga::dsp::StereoDelay a, b;
    a.init(1.0f, kRate);
    b.init(1.0f, kRate);
    a.set(0.0004f, 0.95f, 0.2f, true);   // held at the 16-frame floor
    b.set(0.0004f, 0.95f, 0.2f, true);
    float hpa[2] = {}, hpb[2] = {};
    const float cut = pole(150.0f);
    uint32_t seed = 7;
    float peak = 0.0f;
    bool same = true;
    float in[kBlock], la[kBlock], ra[kBlock], lb[kBlock], rb[kBlock];
    for (int block = 0; block < 4000; block++) {
        for (int i = 0; i < kBlock; i++) {
            in[i] = block < 200 ? enaga_bipolar(enaga_xorshift(&seed)) : 0.0f;
            la[i] = ra[i] = lb[i] = rb[i] = 0.0f;
        }
        strata_classic_delay(&a.state_, hpa, cut, in, in, la, ra, kBlock, 1.0f);
        const int split = 1 + block % 63;
        strata_classic_delay(&b.state_, hpb, cut, in, in, lb, rb, split, 1.0f);
        strata_classic_delay(&b.state_, hpb, cut, in + split, in + split, lb + split, rb + split,
                             kBlock - split, 1.0f);
        same = same && std::memcmp(la, lb, sizeof la) == 0 && std::memcmp(ra, rb, sizeof ra) == 0;
        for (int i = 0; i < kBlock; i++) {
            const float m = la[i] < 0.0f ? -la[i] : la[i];
            peak = m > peak ? m : peak;
        }
    }
    std::printf("    ping-pong 0.95 peak %.2f\n", double(peak));
    CHECK(same);
    CHECK(peak < 40.0f);
    CHECK(peak == peak);
}

namespace {

float bbd_ring[STRATA_BBD_RING];

strata_bbd fresh_bbd() {
    std::memset(bbd_ring, 0, sizeof bbd_ring);
    strata_bbd c{};
    c.ring = bbd_ring;
    return c;
}

strata_bbd_block bbd_settings(float rate_hz, float depth) {
    strata_bbd_block b{};
    b.step = 2.0f * rate_hz / kRate;
    b.min_frames = 0.00166f * kRate;
    b.span_frames = 0.00732f * kRate * depth;
    b.lp = pole(8000.0f);
    return b;
}

}  // namespace

// The ensemble's two sides sweep in antiphase: the left's delay plus the right's is the same at
// every frame. Fed an impulse train, each side's echo moves, and the two move opposite ways.
TEST(sendloops_the_chorus_sides_sweep_in_antiphase) {
    strata_bbd c = fresh_bbd();
    const strata_bbd_block b = bbd_settings(0.5f, 0.5f);
    float in[kBlock], l[kBlock], r[kBlock];
    // An impulse every 2400 frames (50 ms); where each side's echo lands after it.
    int lag_l[40], lag_r[40], count = 0, last_impulse = 0;
    float best_l = 0.0f, best_r = 0.0f;
    int at_l = 0, at_r = 0;
    for (int at = 0; at < 40 * 2400; at += kBlock) {
        for (int i = 0; i < kBlock; i++) {
            in[i] = (at + i) % 2400 == 0 ? 1.0f : 0.0f;
            l[i] = r[i] = 0.0f;
        }
        strata_bbd_process(&c, &b, in, l, r, kBlock, 1.0f);
        for (int i = 0; i < kBlock; i++) {
            const int t = at + i;
            if (t % 2400 == 0 && t > 0) {
                lag_l[count] = at_l - last_impulse;
                lag_r[count] = at_r - last_impulse;
                count++;
                best_l = best_r = 0.0f;
                last_impulse = t;
            }
            if (l[i] > best_l) { best_l = l[i]; at_l = t; }
            if (r[i] > best_r) { best_r = r[i]; at_r = t; }
        }
    }
    int lo_l = 1 << 30, hi_l = 0, worst_sum = 0;
    for (int k = 1; k < count; k++) {
        lo_l = lag_l[k] < lo_l ? lag_l[k] : lo_l;
        hi_l = lag_l[k] > hi_l ? lag_l[k] : hi_l;
        const int sum = lag_l[k] + lag_r[k] - lag_l[1] - lag_r[1];
        worst_sum = (sum < 0 ? -sum : sum) > worst_sum ? (sum < 0 ? -sum : sum) : worst_sum;
    }
    std::printf("    left echo %d to %d frames, L+R varies by %d\n", lo_l, hi_l, worst_sum);
    CHECK(lo_l >= 79 && lo_l <= 90);       // 1.66 ms
    CHECK(hi_l >= 240 && hi_l <= 260);     // 1.66 + 3.66 ms at DEP 64
    CHECK(worst_sum <= 2);
}

// Unity in the passband and the BBD's top end: a 500 Hz tone comes back at its level, a 12 kHz
// tone well under it.
TEST(sendloops_the_chorus_keeps_its_level_and_takes_the_top_off) {
    const strata_bbd_block b = bbd_settings(0.5f, 0.5f);
    double level[2];
    const float hz[2] = {500.0f, 12000.0f};
    for (int k = 0; k < 2; k++) {
        strata_bbd c = fresh_bbd();
        double in_e = 0.0, out_e = 0.0;
        float in[kBlock], l[kBlock], r[kBlock];
        for (int at = 0; at < 48000; at += kBlock) {
            for (int i = 0; i < kBlock; i++) {
                const float turns = float((at + i) % 48000) * hz[k] / kRate;
                in[i] = 0.5f * enaga_sin_turns(turns - float(int(turns)));
                l[i] = r[i] = 0.0f;
            }
            strata_bbd_process(&c, &b, in, l, r, kBlock, 1.0f);
            if (at >= 4800) {
                for (int i = 0; i < kBlock; i++) {
                    in_e += 2.0 * double(in[i]) * in[i];
                    out_e += double(l[i]) * l[i] + double(r[i]) * r[i];
                }
            }
        }
        level[k] = 10.0 * __builtin_log10(out_e / in_e);
    }
    std::printf("    chorus 500 Hz %.1f dB, 12 kHz %.1f dB\n", level[0], level[1]);
    CHECK(level[0] > -1.0 && level[0] < 0.5);
    CHECK(level[1] < -3.5);
}

// Send B's classic reverb is Enaga's on rings of 16-bit samples (sendloops.h): the same tail,
// with the rings' rounding as noise far under it. A 0.3 s noise burst through both, DEC 3 s, DMP
// 0.3: every half second of the tail the 16-bit one's difference from Enaga's is 40 dB or more
// under Enaga's, and both fade alike.
TEST(sendloops_the_classic_reverb_in_16_bits_is_enagas_reverb_under_a_noise_floor) {
    static float enaga_memory[1 << 16];
    static strata_ring16 rings[1 << 15];
    CHECK(enaga_reverb_memory(kRate) <= sizeof enaga_memory / sizeof enaga_memory[0]);
    CHECK(strata_reverb_frames(kRate) <= sizeof rings / sizeof rings[0]);
    CHECK(strata_reverb_frames(kRate) == enaga_reverb_memory(kRate));   // as many samples
    CHECK(2u * sizeof(strata_ring16) == sizeof(float));                 // in half the bytes
    std::memset(enaga_memory, 0, sizeof enaga_memory);
    std::memset(rings, 0, sizeof rings);
    enaga_reverb a;
    strata_reverb b;
    enaga_reverb_init(&a, enaga_memory, kRate);
    strata_reverb_init(&b, rings, kRate);
    enaga_reverb_set(&a, 3.0f, 0.3f);
    strata_reverb_set(&b, 3.0f, 0.3f);
    for (int j = 0; j < STRATA_REVERB_LINES; j++) CHECK_EQ(a.gain[j], b.gain[j]);
    CHECK_EQ(a.damping, b.damping);

    uint32_t seed = 0x9E3779B9u;
    const float silent[kBlock] = {};
    float in[kBlock], al[kBlock], ar[kBlock], bl[kBlock], br[kBlock];
    double wet[8] = {}, diff[8] = {};
    const int half = int(kRate / 2);
    for (int at = 0; at < 8 * half; at += kBlock) {
        for (int i = 0; i < kBlock; i++) {
            seed = seed * 1664525u + 1013904223u;
            in[i] = at + i < int(0.3f * kRate) ? float(int32_t(seed)) * (0.5f / 2147483648.0f) : 0.0f;
            al[i] = ar[i] = bl[i] = br[i] = 0.0f;
        }
        enaga_reverb_process(&a, in, silent, al, ar, kBlock, 2.0f);
        strata_reverb_process(&b, in, bl, br, kBlock, 2.0f);
        for (int i = 0; i < kBlock; i++) {
            const int k = (at + i) / half;
            wet[k] += double(al[i]) * al[i] + double(ar[i]) * ar[i];
            diff[k] += double(bl[i] - al[i]) * (bl[i] - al[i]) + double(br[i] - ar[i]) * (br[i] - ar[i]);
        }
    }
    for (int k = 0; k < 8; k++) {
        CHECK(wet[k] > 0.0);
        CHECK(diff[k] < wet[k] * 1e-4);   // -40 dB
        CHECK(diff[k] > 0.0);             // and the rings do round
    }
    CHECK(wet[7] < wet[1] * 1e-3);        // the tail fell 30 dB in 3 s of a 3 s RT60
}
