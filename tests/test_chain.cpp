// Host tests for the per-track insert chain (dsp/chain.hpp) and the mixer buses (dsp/buses.hpp).
//
// These test measurable properties, not sample values: that the low-pass takes energy out of a
// near-Nyquist signal, that 24 dB takes out more than 12, that the drive is bounded, that a
// bypassed stage is bit-exact, that the limiter cannot be driven past full scale, and that
// nothing goes non-finite at the parameter extremes. A block or two of warm-up runs first
// wherever it matters, because every gain in the chain ramps across its first block on purpose.
#include "project.hpp"
#include "check.hpp"

#include <cmath>
#include <cstring>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "buses.hpp"
#include "chain.hpp"
#include "chainloops.h"
#include "track.hpp"

using namespace strata;
namespace ed = enaga::dsp;

namespace {

constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kFrames = int(ENAGA_BLOCK_FRAMES);

// The eight parameter slots the chain owns (dsp/chain.hpp).
constexpr int kDrv = 4, kCut = 5, kRes = 6, kMod = 7;
constexpr int kLof = 12, kPan = 13, kSna = 14, kSnb = 15;

// MOD knob values that land squarely inside each of the seven zones.
constexpr uint8_t kModOff = 0, kModLp12 = 20, kModLp24 = 40, kModBp12 = 60;
constexpr uint8_t kModBp24 = 80, kModHp12 = 100, kModHp24 = 120;

// Pan knob values: 0 and 127 are exactly hard left and hard right, 64 is exactly centre.
constexpr uint8_t kPanLeft = 0, kPanCentre = 64, kPanRight = 127;

float g_capture[200 * kFrames];

TrackParams params_all(uint8_t value) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, value);
    return p;
}

// A chain at its neutral settings: no drive, no filter, no lo-fi, centred, both sends at zero.
TrackParams neutral_params() {
    TrackParams p = params_all(0);
    p.set(kPan, kPanCentre);
    return p;
}

bool is_finite(float v) { return v == v && v < 1e30f && v > -1e30f; }

float absolute(float v) { return v < 0.0f ? -v : v; }

float peak_of(const float *x, int n) {
    float peak = 0.0f;
    for (int i = 0; i < n; i++) {
        const float a = absolute(x[i]);
        if (a > peak) peak = a;
    }
    return peak;
}

float energy_of(const float *x, int n) {
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += x[i] * x[i];
    return sum;
}

int distinct_values(const float *x, int n) {
    float seen[128];
    int count = 0;
    for (int i = 0; i < n; i++) {
        bool found = false;
        for (int j = 0; j < count; j++) {
            if (seen[j] == x[i]) {
                found = true;
                break;
            }
        }
        if (!found) {
            if (count >= 128) return count;
            seen[count++] = x[i];
        }
    }
    return count;
}

// Where one chain writes its block.
struct Buses {
    float l[kFrames] = {};
    float r[kFrames] = {};
    float a[kFrames] = {};
    float b[kFrames] = {};

    void clear() {
        for (int i = 0; i < kFrames; i++) l[i] = r[i] = a[i] = b[i] = 0.0f;
    }
    ChainOut out(const float *duck = nullptr) {
        ChainOut o;
        o.dry_l = l;
        o.dry_r = r;
        o.send_a = a;
        o.send_b = b;
        o.duck = duck;
        return o;
    }
};

// --- signals ---------------------------------------------------------------------------------

// Alternating +-level: the highest frequency a 48 kHz block can carry.
void fill_nyquist(float *out, int n, int start, float level) {
    for (int i = 0; i < n; i++) out[i] = ((start + i) % 2) ? -level : level;
}

void fill_dc(float *out, int n, float level) {
    for (int i = 0; i < n; i++) out[i] = level;
}

void fill_sine(float *out, int n, int start, float hz, float level) {
    const float dt = hz * (1.0f / kRate);
    for (int i = 0; i < n; i++) out[i] = level * ed::sin_turns(dt * float(start + i));
}

void fill_noise(float *out, int n, ed::Random &random, float level) {
    for (int i = 0; i < n; i++) out[i] = level * random.bipolar();
}

// --- running a chain -------------------------------------------------------------------------

enum class Signal { nyquist, dc, sine, impulse };

void fill_signal(Signal signal, float *out, int n, int block, float level) {
    const int start = block * n;
    switch (signal) {
        case Signal::nyquist: fill_nyquist(out, n, start, level); break;
        case Signal::dc: fill_dc(out, n, level); break;
        case Signal::sine: fill_sine(out, n, start, 440.0f, level); break;
        case Signal::impulse:
            for (int i = 0; i < n; i++) out[i] = 0.0f;
            if (block == 0) out[0] = level;
            break;
    }
}

// Runs `blocks` blocks of `signal` through a fresh chain; `buses` holds the last block only.
void run_chain(const TrackParams &params, const ChainMix &mix, Signal signal, float level,
               int blocks, Buses &buses, const float *duck = nullptr, bool tone = false) {
    InsertChain chain;
    chain.init(kRate);
    float mono[kFrames];
    for (int b = 0; b < blocks; b++) {
        fill_signal(signal, mono, kFrames, b, level);
        buses.clear();
        chain.prepare(params, mix, tone);
        chain.process(mono, kFrames, buses.out(duck));
    }
}

// --- running the mixer -----------------------------------------------------------------------

// One mixer block with a single track on track 0. `mono` may be null for silence.
void mixer_block(Mixer &mixer, const SendSettings &sends, const MasterSettings &master,
                 const TrackParams &params, const ChainMix &mix, const float *mono_in,
                 float *out) {
    mixer.prepare(sends, master);
    mixer.chain(0).prepare(params, mix);
    mixer.begin_block(kFrames);
    float *mono = mixer.scratch();
    for (int i = 0; i < kFrames; i++) mono[i] = mono_in ? mono_in[i] : 0.0f;
    mixer.add_track(0, mono);
    mixer.finish_block(out, kFrames);
}

// The delay's time glides to its setting at 0.0005 a sample, so a timing test has to let it
// settle first. A non-zero send gain keeps the delay running on a silent feed, which is exactly
// what the tail counter in buses.cpp promises.
void settle_delay(Mixer &mixer, const SendSettings &sends, const MasterSettings &master,
                  const TrackParams &params, const ChainMix &mix) {
    float out[2 * kFrames];
    for (int b = 0; b < 500; b++) mixer_block(mixer, sends, master, params, mix, nullptr, out);
}

// Captures the left channel of `blocks` mixer blocks into g_capture, with one impulse at 0.
int capture_impulse(Mixer &mixer, const SendSettings &sends, const MasterSettings &master,
                    const TrackParams &params, const ChainMix &mix, int blocks) {
    float out[2 * kFrames];
    float mono[kFrames];
    int captured = 0;
    for (int b = 0; b < blocks; b++) {
        fill_signal(Signal::impulse, mono, kFrames, b, 1.0f);
        mixer_block(mixer, sends, master, params, mix, mono, out);
        for (int i = 0; i < kFrames; i++) g_capture[captured++] = out[2 * i];
    }
    return captured;
}

// A master that does as little as possible, so a test measures one stage at a time.
MasterSettings transparent_master() {
    MasterSettings master;
    master.dj = 0.0f;
    master.compressor = 0.0f;
    master.limit = 0.98f;
    master.level = 1.0f;
    return master;
}

SendSettings silent_sends() {
    SendSettings sends;
    sends.delay_level = 0.0f;
    sends.delay_to_reverb = 0.0f;
    sends.reverb_level = 0.0f;
    return sends;
}

}  // namespace

// --- the filter ------------------------------------------------------------------------------

namespace {

// Duck::render's loop as it was in C++, branches and all: strata_duck_curve has to match it bit
// for bit, frame for frame (0 idle, 1 attack, 2 hold, 3 release).
void duck_curve_reference(float *out, int n, int at, float attack_step, float release_step,
                          int hold, int &stage, int &held, float &amount) {
    for (int i = 0; i < n; i++) {
        if (i == at) {
            stage = 1;
            held = hold;
        }
        switch (stage) {
            case 1:
                amount += attack_step;
                if (amount >= 1.0f) {
                    amount = 1.0f;
                    stage = 2;
                }
                break;
            case 2:
                if (--held <= 0) stage = 3;
                break;
            case 3:
                amount -= release_step;
                if (amount <= 0.0f) {
                    amount = 0.0f;
                    stage = 0;
                }
                break;
            default:
                break;
        }
        out[i] = amount;
    }
}

}  // namespace

TEST(chain_the_duck_curve_loop_is_the_state_machine_it_replaced) {
    // Every stage, every edge: steps that finish a ramp in one frame or never in a block, holds
    // of 0 and 1 frame and longer than a block, retriggers on any frame and mid-ramp.
    const float steps[] = {1.0f / 192.0f, 1.0f / 6720.0f, 0.3f, 1.0f, 2.5f, 1e-7f};
    const int holds[] = {0, 1, 2, 63, 64, 65, 2400};
    uint32_t rng = 12345u;
    auto next = [&rng]() {
        rng = rng * 1664525u + 1013904223u;
        return rng >> 8;
    };
    int mismatches = 0;
    int frames_checked = 0;
    for (float attack : steps) {
        for (float release : steps) {
            for (int hold : holds) {
                int s_ref = 0, h_ref = 0, s_new = 0, h_new = 0;
                float a_ref = 0.0f, a_new = 0.0f;
                for (int b = 0; b < 200; b++) {
                    const uint32_t r = next();
                    const int at = (r & 7u) < 3u ? int((r >> 3) % 64u) : -1;
                    float ref[64], got[64];
                    duck_curve_reference(ref, 64, at, attack, release, hold, s_ref, h_ref, a_ref);
                    strata_duck_curve(got, 64, at, attack, release, hold, &s_new, &h_new, &a_new);
                    for (int i = 0; i < 64; i++) mismatches += std::memcmp(&ref[i], &got[i], 4) != 0;
                    mismatches += s_ref != s_new || h_ref != h_new ||
                                  std::memcmp(&a_ref, &a_new, 4) != 0;
                    frames_checked += 64;
                }
            }
        }
    }
    CHECK_EQ(mismatches, 0);
    CHECK(frames_checked > 3000000);
}

TEST(chain_what_an_idle_chain_reads_sits_in_its_first_32_bytes) {
    // The engine asks every chain each block whether it is idle, has a tail or a width (idle,
    // tail, width_on, slap_on): those fields at the front, one cache line of a 1.3 KiB chain.
    static InsertChain chain;
    CHECK(chain.idle_bytes() <= 32u);
}

TEST(chain_low_pass_takes_out_a_nyquist_signal) {
    TrackParams open = neutral_params();
    TrackParams filtered = open;
    filtered.set(kMod, kModLp12);
    filtered.set(kCut, 20);        // about 58 Hz

    ChainMix mix;
    Buses reference, low_pass;
    run_chain(open, mix, Signal::nyquist, 1.0f, 4, reference);
    run_chain(filtered, mix, Signal::nyquist, 1.0f, 4, low_pass);

    CHECK(peak_of(reference.l, kFrames) > 0.6f);
    CHECK(peak_of(low_pass.l, kFrames) < 0.05f * peak_of(reference.l, kFrames));
}

TEST(chain_high_pass_takes_out_dc) {
    TrackParams open = neutral_params();
    TrackParams filtered = open;
    filtered.set(kMod, kModHp12);
    filtered.set(kCut, 100);       // about 4.2 kHz

    ChainMix mix;
    Buses reference, high_pass;
    run_chain(open, mix, Signal::dc, 1.0f, 20, reference);
    run_chain(filtered, mix, Signal::dc, 1.0f, 20, high_pass);

    CHECK(peak_of(reference.l, kFrames) > 0.6f);
    CHECK(peak_of(high_pass.l, kFrames) < 0.01f);
}

TEST(chain_band_pass_takes_out_dc_and_nyquist) {
    TrackParams band = neutral_params();
    band.set(kMod, kModBp12);
    band.set(kCut, 64);            // about 610 Hz

    ChainMix mix;
    Buses dc, nyquist, through;
    run_chain(band, mix, Signal::dc, 1.0f, 20, dc);
    run_chain(band, mix, Signal::nyquist, 1.0f, 20, nyquist);
    // 610 Hz through a band-pass centred there survives, so the rejections mean something.
    TrackParams band_at_centre = band;
    run_chain(band_at_centre, mix, Signal::sine, 1.0f, 20, through);

    CHECK(peak_of(dc.l, kFrames) < 0.05f);
    CHECK(peak_of(nyquist.l, kFrames) < 0.05f);
    CHECK(peak_of(through.l, kFrames) > 0.1f);
}

TEST(chain_24_db_attenuates_more_than_12_db) {
    TrackParams twelve = neutral_params();
    twelve.set(kMod, kModLp12);
    twelve.set(kCut, 70);          // about 1.4 kHz, so 12 dB still passes something
    TrackParams twentyfour = twelve;
    twentyfour.set(kMod, kModLp24);

    ChainMix mix;
    Buses a, b;
    run_chain(twelve, mix, Signal::nyquist, 1.0f, 8, a);
    run_chain(twentyfour, mix, Signal::nyquist, 1.0f, 8, b);

    const float energy_12 = energy_of(a.l, kFrames);
    const float energy_24 = energy_of(b.l, kFrames);
    CHECK(energy_12 > 0.0f);
    CHECK(energy_24 < energy_12);

    // The same at the high-pass end, where the rejected band is DC.
    TrackParams hp12 = neutral_params();
    hp12.set(kMod, kModHp12);
    hp12.set(kCut, 60);
    TrackParams hp24 = hp12;
    hp24.set(kMod, kModHp24);
    Buses c, d;
    run_chain(hp12, mix, Signal::sine, 1.0f, 8, c);
    run_chain(hp24, mix, Signal::sine, 1.0f, 8, d);
    CHECK(energy_of(d.l, kFrames) < energy_of(c.l, kFrames));
}

TEST(chain_filter_mode_knob_covers_seven_zones) {
    InsertChain chain;
    chain.init(kRate);
    ChainMix mix;
    TrackParams p = neutral_params();

    const uint8_t values[7] = {kModOff, kModLp12, kModLp24, kModBp12, kModBp24, kModHp12, kModHp24};
    for (int zone = 0; zone < 7; zone++) {
        p.set(kMod, values[zone]);
        chain.prepare(p, mix);
        CHECK_EQ(int(chain.mode()), zone);
    }
    // The ends of the knob are OFF and the steepest high-pass.
    p.set(kMod, 0);
    chain.prepare(p, mix);
    CHECK_EQ(int(chain.mode()), int(FilterMode::off));
    p.set(kMod, 127);
    chain.prepare(p, mix);
    CHECK_EQ(int(chain.mode()), int(FilterMode::hp24));
}

// --- drive -----------------------------------------------------------------------------------

TEST(chain_drive_raises_a_quiet_signal) {
    TrackParams quiet = neutral_params();
    quiet.set(kPan, kPanLeft);     // a hard pan gives a gain of exactly 1, so nothing else moves
    TrackParams driven = quiet;
    driven.set(kDrv, 127);

    ChainMix mix;
    Buses clean, hot;
    run_chain(quiet, mix, Signal::sine, 0.05f, 3, clean);
    run_chain(driven, mix, Signal::sine, 0.05f, 3, hot);

    CHECK(peak_of(clean.l, kFrames) < 0.06f);
    CHECK(peak_of(hot.l, kFrames) > 4.0f * peak_of(clean.l, kFrames));
}

TEST(chain_drive_stays_inside_full_scale) {
    TrackParams driven = neutral_params();
    driven.set(kPan, kPanLeft);
    driven.set(kDrv, 127);

    ChainMix mix;
    Buses hot;
    run_chain(driven, mix, Signal::sine, 6.0f, 3, hot);     // deliberately far past full scale
    CHECK(peak_of(hot.l, kFrames) <= 1.0f);

    Buses nyquist;
    run_chain(driven, mix, Signal::nyquist, 6.0f, 3, nyquist);
    CHECK(peak_of(nyquist.l, kFrames) <= 1.0f);
}

TEST(chain_drive_is_asymmetric) {
    TrackParams driven = neutral_params();
    driven.set(kPan, kPanLeft);
    driven.set(kDrv, 127);

    ChainMix mix;
    Buses out;
    run_chain(driven, mix, Signal::sine, 0.08f, 3, out);

    float high = 0.0f, low = 0.0f;
    for (int i = 0; i < kFrames; i++) {
        if (out.l[i] > high) high = out.l[i];
        if (out.l[i] < low) low = out.l[i];
    }
    CHECK(high > 0.0f);
    CHECK(low < 0.0f);
    // The clip is biased (chainloops.h): the positive side reaches its shoulder first and tops
    // out lower, which is where the even harmonics come from.
    CHECK(-low > high * 1.1f);
}

TEST(chain_drive_leaves_no_dc) {
    // The asymmetric clip shifts a held tone off zero (about 7% of full scale at DRV 32 on a
    // 0.5 sine). The blocker after it takes that out: the mean of the output, once it settles,
    // is a small fraction of what the clip alone leaves.
    TrackParams driven = neutral_params();
    driven.set(kPan, kPanLeft);
    driven.set(kDrv, 32);
    ChainMix mix;
    InsertChain chain;
    chain.init(kRate);
    Buses buses;
    float mono[kFrames];
    double sum = 0.0, raw = 0.0;
    int counted = 0;
    for (int b = 0; b < 1500; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        if (b >= 500) {
            for (int i = 0; i < kFrames; i++) {
                const float x = mono[i] * (mono[i] < 0.0f ? 0.7f : 1.0f) * 2.0110f;
                raw += x - x * x * x * (4.0f / 27.0f);   // the clip alone: DRV 32 is a gain of 2^(32 x 4 / 127)
            }
        }
        buses.clear();
        chain.prepare(driven, mix);
        chain.process(mono, kFrames, buses.out());
        if (b >= 500) {
            for (int i = 0; i < kFrames; i++) sum += buses.l[i];
            counted += kFrames;
        }
    }
    const double mean = sum / counted, raw_mean = raw / counted;
    CHECK(raw_mean > 0.02);                      // the clip alone is well off zero ...
    CHECK(std::fabs(mean) < 0.05 * raw_mean);    // ... and the chain's output is not
}

TEST(chain_drive_coming_back_on_starts_its_dc_blocker_afresh) {
    // A DRV lock of 0 on one step and not the next turns the drive off and on mid-note. The
    // blocker's state stood still while it was off, so the step back on subtracted the clipped
    // sample from where the drive last ran -- a step at the block's first sample, decaying over
    // tens of milliseconds: a click. Coming back on must sound as the drive does from cold.
    TrackParams driven = neutral_params();
    driven.set(kPan, kPanLeft);
    driven.set(kDrv, 64);
    TrackParams clean = driven;
    clean.set(kDrv, 0);
    ChainMix mix;
    InsertChain toggled, cold;
    toggled.init(kRate);
    cold.init(kRate);
    Buses a, b;
    float mono_a[kFrames], mono_b[kFrames];
    for (int block = 0; block < 40; block++) {
        // `toggled`: drive on, then off for the last ten blocks; `cold`: never on.
        fill_signal(Signal::sine, mono_a, kFrames, block, 0.5f);
        fill_signal(Signal::sine, mono_b, kFrames, block, 0.5f);
        a.clear();
        b.clear();
        toggled.prepare(block < 30 ? driven : clean, mix);
        cold.prepare(clean, mix);
        toggled.process(mono_a, kFrames, a.out());
        cold.process(mono_b, kFrames, b.out());
    }
    // Both on now, over the same signal: the same block, sample for sample.
    fill_signal(Signal::sine, mono_a, kFrames, 40, 0.5f);
    fill_signal(Signal::sine, mono_b, kFrames, 40, 0.5f);
    a.clear();
    b.clear();
    toggled.prepare(driven, mix);
    cold.prepare(driven, mix);
    toggled.process(mono_a, kFrames, a.out());
    cold.process(mono_b, kFrames, b.out());
    for (int i = 0; i < kFrames; i++) CHECK_NEAR(a.l[i], b.l[i], 1e-6f);
}

TEST(chain_a_synth_track_without_sat_takes_out_dc) {
    // A synth track's voice can leave DC (its DRV's clip, VA MONO's saturating filter: engine
    // review, 2026-12-09), so with SAT at 0 the chain runs the drive's DC blocker on its own: a
    // held offset under a tone is gone in a few tens of milliseconds. A drum track's chain has no
    // clip ahead of it and passes the offset, sample for sample as it always did.
    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);
    p.set(kRes, 0);                       // slot 6: SAT on a synth track, RES on a drum's
    p.set(kDrv, 0);
    ChainMix mix;
    InsertChain synth, drum;
    synth.init(kRate);
    drum.init(kRate);
    Buses a, b;
    float mono_a[kFrames], mono_b[kFrames];
    double sum_a = 0.0, sum_b = 0.0;
    int counted = 0;
    for (int block = 0; block < 600; block++) {
        fill_signal(Signal::sine, mono_a, kFrames, block, 0.3f);
        for (int i = 0; i < kFrames; i++) mono_a[i] += 0.1f;
        for (int i = 0; i < kFrames; i++) mono_b[i] = mono_a[i];
        a.clear();
        b.clear();
        synth.prepare(p, mix, true, true);
        drum.prepare(p, mix, false);
        synth.process(mono_a, kFrames, a.out());
        drum.process(mono_b, kFrames, b.out());
        if (block >= 300) {
            for (int i = 0; i < kFrames; i++) {
                sum_a += a.l[i];
                sum_b += b.l[i];
            }
            counted += kFrames;
        }
    }
    CHECK(sum_b / counted > 0.05);                       // the drum's chain keeps the offset
    CHECK(std::fabs(sum_a / counted) < 0.02 * (sum_b / counted));
}

// --- lo-fi -----------------------------------------------------------------------------------

TEST(chain_lofi_off_is_bit_identical) {
    // Hard left at full level is a gain of exactly 1, so with every stage bypassed the left
    // channel must be the machine's block, sample for sample.
    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);
    CHECK_EQ(int(p.get(kLof)), 0);     // lo-fi is off by default

    InsertChain chain;
    chain.init(kRate);
    ChainMix mix;

    float mono[kFrames], expected[kFrames];
    Buses buses;
    for (int b = 0; b < 2; b++) {      // the first block ramps the gain up from zero
        fill_sine(mono, kFrames, 0, 440.0f, 0.5f);
        for (int i = 0; i < kFrames; i++) expected[i] = mono[i];
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
    }
    for (int i = 0; i < kFrames; i++) CHECK_EQ(buses.l[i], expected[i]);
    CHECK_EQ(peak_of(buses.r, kFrames), 0.0f);
}

TEST(chain_lofi_quantizes_at_full_amount) {
    TrackParams clean = neutral_params();
    clean.set(kPan, kPanLeft);
    TrackParams crushed = clean;
    crushed.set(kLof, 127);

    ChainMix mix;
    Buses smooth, rough;
    run_chain(clean, mix, Signal::sine, 0.9f, 3, smooth);
    run_chain(crushed, mix, Signal::sine, 0.9f, 3, rough);

    CHECK(distinct_values(smooth.l, kFrames) > 32);
    CHECK(distinct_values(rough.l, kFrames) < 12);
}

// --- pan and level ---------------------------------------------------------------------------

TEST(chain_pan_hard_left_and_right) {
    TrackParams left = neutral_params();
    left.set(kPan, kPanLeft);
    TrackParams right = neutral_params();
    right.set(kPan, kPanRight);

    ChainMix mix;
    Buses a, b;
    run_chain(left, mix, Signal::dc, 0.5f, 2, a);
    run_chain(right, mix, Signal::dc, 0.5f, 2, b);

    CHECK(peak_of(a.l, kFrames) > 0.4f);
    CHECK_EQ(peak_of(a.r, kFrames), 0.0f);
    CHECK_EQ(peak_of(b.l, kFrames), 0.0f);
    CHECK(peak_of(b.r, kFrames) > 0.4f);
}

TEST(chain_pan_centre_is_balanced) {
    TrackParams centre = neutral_params();
    ChainMix mix;
    Buses out;
    run_chain(centre, mix, Signal::dc, 0.5f, 2, out);

    CHECK(peak_of(out.l, kFrames) > 0.3f);
    for (int i = 0; i < kFrames; i++) CHECK_EQ(out.l[i], out.r[i]);
    // Constant power: a centred track is about -3 dB in each channel, not -6.
    CHECK_NEAR(out.l[kFrames - 1], 0.5f * 0.7071f, 0.002);
}

// WID on a mono track (ChainMix::width): the highs, delayed, go left and come off the right.
// Runs `blocks` of a sine through one chain with the width line, collecting L and R from the
// last `keep` blocks.
namespace {
void run_wide(float hz, float width, int blocks, int keep, float *l, float *r, float *dry) {
    InsertChain chain;
    chain.init(kRate);
    chain.allocate_width();
    TrackParams p = neutral_params();
    ChainMix mix;
    mix.width = width;
    float mono[kFrames];
    Buses buses;
    int at = 0;
    for (int b = 0; b < blocks; b++) {
        fill_sine(mono, kFrames, b * kFrames, hz, 0.5f);
        const bool kept = b >= blocks - keep;
        if (kept) for (int i = 0; i < kFrames; i++) dry[at + i] = mono[i];
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        if (kept) {
            for (int i = 0; i < kFrames; i++) {
                l[at + i] = buses.l[i];
                r[at + i] = buses.r[i];
            }
            at += kFrames;
        }
    }
}
}  // namespace

TEST(chain_width_off_is_the_chain_without_it) {
    // A chain with the line but WID 0 is bit-identical to one without the line.
    Buses plain, lined;
    TrackParams p = neutral_params();
    ChainMix mix;
    run_chain(p, mix, Signal::sine, 0.5f, 6, plain);
    InsertChain chain;
    chain.init(kRate);
    chain.allocate_width();
    float mono[kFrames];
    for (int b = 0; b < 6; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        lined.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, lined.out());
    }
    CHECK(!chain.width_on());
    for (int i = 0; i < kFrames; i++) {
        CHECK_EQ(lined.l[i], plain.l[i]);
        CHECK_EQ(lined.r[i], plain.r[i]);
    }
}

TEST(chain_width_spreads_the_highs_keeps_the_lows_and_sums_to_mono) {
    constexpr int kKeep = 16;
    static float l[kKeep * kFrames], r[kKeep * kFrames], dry[kKeep * kFrames];
    // 3 kHz at full width: the sides differ by a large fraction of the signal...
    run_wide(3000.0f, 1.0f, 40, kKeep, l, r, dry);
    float diff = 0.0f, sum_err = 0.0f;
    for (int i = 0; i < kKeep * kFrames; i++) {
        diff += (l[i] - r[i]) * (l[i] - r[i]);
        const float mono = 0.5f * (l[i] + r[i]);
        sum_err = std::fmax(sum_err, absolute(mono - 0.70710678f * dry[i]));
    }
    // ...and the middle is the track as it was, to the rounding.
    CHECK(sum_err < 1e-5f);
    const float wide = diff / energy_of(dry, kKeep * kFrames);
    CHECK(wide > 0.3f);

    // 40 Hz: the split keeps it in the middle.
    run_wide(40.0f, 1.0f, 200, kKeep, l, r, dry);
    float diff_low = 0.0f;
    for (int i = 0; i < kKeep * kFrames; i++) diff_low += (l[i] - r[i]) * (l[i] - r[i]);
    CHECK(diff_low / energy_of(dry, kKeep * kFrames) < 0.02f);
}

TEST(chain_width_without_its_line_does_nothing) {
    // The line input's chain has no line: a width there is ignored.
    InsertChain chain;
    chain.init(kRate);
    ChainMix mix;
    mix.width = 1.0f;
    chain.prepare(neutral_params(), mix);
    CHECK(!chain.width_on());
}

TEST(chain_width_idle_forgets_the_last_note) {
    // A note, then the engine stops running the chain (the machine went idle), then silence
    // with the width on: nothing of the old note comes out of the line.
    InsertChain chain;
    chain.init(kRate);
    chain.allocate_width();
    TrackParams p = neutral_params();
    ChainMix mix;
    mix.width = 1.0f;
    float mono[kFrames];
    Buses buses;
    for (int b = 0; b < 20; b++) {
        fill_sine(mono, kFrames, b * kFrames, 5000.0f, 0.5f);
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
    }
    chain.idle();
    for (int b = 0; b < 20; b++) {
        for (int i = 0; i < kFrames; i++) mono[i] = 0.0f;
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        CHECK_EQ(peak_of(buses.l, kFrames), 0.0f);
        CHECK_EQ(peak_of(buses.r, kFrames), 0.0f);
    }
}

// SLAP (ChainMix::slap*): an impulse through a chain with the line, the left channel of every
// block into g_capture. `tail_blocks` more blocks run through process_tail, as the engine runs a
// chain whose machine went idle.
namespace {
int run_slap_impulse(const ChainMix &mix, int blocks, InsertChain &chain) {
    chain.init(kRate);
    chain.allocate_slap();
    TrackParams p = neutral_params();
    float mono[kFrames];
    Buses buses;
    int at = 0;
    for (int b = 0; b < blocks; b++) {
        fill_signal(Signal::impulse, mono, kFrames, b, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        for (int i = 0; i < kFrames; i++) g_capture[at++] = buses.l[i];
    }
    return at;
}
}  // namespace

TEST(chain_slap_off_is_the_chain_without_it) {
    Buses plain, lined;
    TrackParams p = neutral_params();
    ChainMix mix;
    mix.slap_frames = 2400.0f;
    mix.slap_feedback = 0.5f;
    run_chain(p, mix, Signal::sine, 0.5f, 6, plain);
    InsertChain chain;
    chain.init(kRate);
    chain.allocate_slap();
    float mono[kFrames];
    for (int b = 0; b < 6; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        lined.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, lined.out());
    }
    CHECK(!chain.slap_on());
    CHECK(!chain.tail());
    for (int i = 0; i < kFrames; i++) CHECK_EQ(lined.l[i], plain.l[i]);
}

TEST(chain_slap_echoes_at_its_time_and_feedback_repeats_it_quieter) {
    ChainMix mix;
    mix.slap = 1.0f;
    mix.slap_frames = 2400.0f;   // 50 ms
    mix.slap_feedback = 0.5f;
    mix.slap_tone_hz = 1000.0f;
    static InsertChain chain;
    const int n = run_slap_impulse(mix, 120, chain);
    // Nothing between the hit and the echo: the line started silent.
    CHECK(peak_of(g_capture + 8, 2300) < 1e-6f);
    // The first echo, band-passed (it rings, so measure around it), then the second, quieter.
    const float first = peak_of(g_capture + 2350, 400);
    const float second = peak_of(g_capture + 4750, 400);
    const float third = peak_of(g_capture + 7150, 400);
    CHECK(first > 0.01f);
    CHECK(second > 0.0f && second < first);
    CHECK(third < second);
    CHECK(n == 120 * kFrames);
}

TEST(chain_slap_rings_on_through_its_tail_and_then_stops) {
    ChainMix mix;
    mix.slap = 1.0f;
    mix.slap_frames = 2400.0f;
    mix.slap_feedback = 0.5f;
    static InsertChain chain;
    run_slap_impulse(mix, 4, chain);
    CHECK(chain.tail());
    // The machine stops: the engine runs the chain on silence while tail() holds.
    TrackParams p = neutral_params();
    float silence[kFrames];
    Buses buses;
    float heard = 0.0f;
    int blocks = 0;
    while (chain.tail() && blocks < 10000) {
        for (int i = 0; i < kFrames; i++) silence[i] = 0.0f;
        buses.clear();
        chain.prepare(p, mix);
        chain.process_tail(silence, kFrames, buses.out());
        heard = std::fmax(heard, peak_of(buses.l, kFrames));
        blocks++;
    }
    CHECK(heard > 0.01f);                // the echoes went on after the hit
    CHECK(blocks > 10 && blocks < 1000); // to -60 dB at 0.5 a pass: about 11 passes of 50 ms
    // Then the idle chain lets its line go (one block is enough: nothing is cleared), and a
    // later hit's gap is silent.
    chain.idle();
    float mono[kFrames];
    float gap = 0.0f;
    for (int b = 0; b < 30; b++) {
        fill_signal(Signal::impulse, mono, kFrames, b, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        if (b > 0) gap = std::fmax(gap, peak_of(buses.l, kFrames));
    }
    CHECK(gap < 1e-6f);
}

// A tail that ends costs nothing but the let-go (InsertChain::forget_slap): the blocks after it
// do no work on the line, which keeps the old echoes, unread. A note that comes back hears its
// own first echo at the time and nothing of the old ones before it, at the same time as before
// (the settled read, whose mask stops once the frames written pass the delay).
TEST(chain_slap_a_tail_that_ends_leaves_the_line_alone_and_restarts_clean) {
    ChainMix mix;
    mix.slap = 1.0f;
    mix.slap_frames = 2400.0f;
    mix.slap_feedback = 0.7f;
    static InsertChain chain;
    run_slap_impulse(mix, 4, chain);
    TrackParams p = neutral_params();
    float silence[kFrames];
    Buses buses;
    int blocks = 0;
    while (chain.tail() && blocks < 10000) {
        for (int i = 0; i < kFrames; i++) silence[i] = 0.0f;
        buses.clear();
        chain.prepare(p, mix);
        chain.process_tail(silence, kFrames, buses.out());
        blocks++;
    }
    CHECK(!chain.tail());
    static float before[48000];
    const uint32_t n = chain.slap_line_frames();
    CHECK(n <= 48000u);
    float held = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        before[i] = chain.slap_line()[i];
        held = std::fmax(held, std::fabs(before[i]));
    }
    CHECK(held > 1e-6f);                 // the old echoes are in the line
    // Twenty idle blocks, more than the eight the old clear took: let go in the first, and the
    // line untouched in every one.
    for (int b = 0; b < 20; b++) {
        chain.idle();
        CHECK_EQ(chain.slap_fresh(), 0);
    }
    bool same = true;
    for (uint32_t i = 0; i < n; i++) same = same && chain.slap_line()[i] == before[i];
    CHECK(same);
    // The next hit: silence up to its first echo, at 2400 frames, then the echo.
    float mono[kFrames];
    float gap = 0.0f, echo = 0.0f;
    const int first = 2400 / kFrames;            // the block the first echo lands in
    for (int b = 0; b < first + 2; b++) {
        fill_signal(Signal::impulse, mono, kFrames, b, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        const float peak = peak_of(buses.l, kFrames);
        if (b > 0 && b < first) gap = std::fmax(gap, peak);
        if (b >= first) echo = std::fmax(echo, peak);
    }
    CHECK(gap < 1e-6f);
    CHECK(echo > 0.01f);
    CHECK(chain.slap_fresh() > 2400);    // written past the delay: the mask is skipped from here
}

// The line is let go, not cleared (InsertChain::forget_slap): a time turned longer after the tail
// reaches back into what the tail left in the line, and must hear silence there all the same.
TEST(chain_slap_a_longer_time_after_the_tail_does_not_replay_the_old_echoes) {
    ChainMix mix;
    mix.slap = 1.0f;
    mix.slap_frames = 2400.0f;
    mix.slap_feedback = 0.7f;
    static InsertChain chain;
    run_slap_impulse(mix, 4, chain);
    TrackParams p = neutral_params();
    float silence[kFrames];
    Buses buses;
    int blocks = 0;
    while (chain.tail() && blocks < 10000) {
        for (int i = 0; i < kFrames; i++) silence[i] = 0.0f;
        buses.clear();
        chain.prepare(p, mix);
        chain.process_tail(silence, kFrames, buses.out());
        blocks++;
    }
    CHECK(!chain.tail());
    chain.idle();
    // Twice the time: the read now lands in the old echoes, written before the line was let go.
    mix.slap_frames = 20000.0f;
    float mono[kFrames];
    float gap = 0.0f;
    for (int b = 0; b < 300; b++) {
        fill_signal(Signal::impulse, mono, kFrames, b, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        if (b > 0) gap = std::fmax(gap, peak_of(buses.l, kFrames));
    }
    CHECK(chain.slap_delay() > 15000.0f);   // it glided out there
    CHECK(gap < 1e-6f);
}

TEST(chain_slap_without_its_line_does_nothing) {
    InsertChain chain;
    chain.init(kRate);
    ChainMix mix;
    mix.slap = 1.0f;
    mix.slap_frames = 2400.0f;
    chain.prepare(neutral_params(), mix);
    CHECK(!chain.slap_on());
}

TEST(chain_level_zero_is_silent) {
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    p.set(kSnb, 127);

    ChainMix mix;
    mix.level = 0.0f;
    Buses out;
    run_chain(p, mix, Signal::dc, 1.0f, 4, out);

    CHECK_EQ(peak_of(out.l, kFrames), 0.0f);
    CHECK_EQ(peak_of(out.r, kFrames), 0.0f);
    CHECK_EQ(peak_of(out.a, kFrames), 0.0f);   // the sends are post-fader, so they go too
    CHECK_EQ(peak_of(out.b, kFrames), 0.0f);
}

TEST(chain_sends_are_post_fader) {
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    p.set(kSnb, 64);

    ChainMix full;
    Buses loud;
    run_chain(p, full, Signal::dc, 1.0f, 2, loud);
    CHECK_NEAR(loud.a[kFrames - 1], 1.0f, 1e-5);
    CHECK_NEAR(loud.b[kFrames - 1], 64.0f / 127.0f, 1e-5);

    ChainMix half;
    half.level = 0.5f;
    Buses quiet;
    run_chain(p, half, Signal::dc, 1.0f, 2, quiet);
    CHECK_NEAR(quiet.a[kFrames - 1], 0.5f, 1e-5);
}

// --- the duck --------------------------------------------------------------------------------

TEST(duck_envelope_attacks_holds_and_releases) {
    Duck duck;
    duck.init(kRate);
    duck.set(0.002f, 0.010f, 0.020f);   // 96, 480 and 960 samples

    float curve[kFrames];
    CHECK(!duck.render(curve, kFrames));    // idle renders nothing at all
    CHECK(!duck.active());

    duck.trigger(0);
    CHECK(duck.active());
    CHECK(duck.render(curve, kFrames));
    CHECK(curve[0] < curve[kFrames - 1]);   // rising
    CHECK(curve[0] >= 0.0f);

    // Fully ducked a couple of blocks in, and still held.
    for (int b = 0; b < 4; b++) duck.render(curve, kFrames);
    CHECK_NEAR(duck.amount(), 1.0f, 1e-6);

    // Open again well after hold plus release (1536 samples, 24 blocks).
    for (int b = 0; b < 40; b++) duck.render(curve, kFrames);
    CHECK_EQ(duck.amount(), 0.0f);
    CHECK(!duck.active());
    CHECK(!duck.render(curve, kFrames));    // and idle again, so it costs nothing again
}

TEST(chain_duck_attenuates_after_a_trigger_and_recovers) {
    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);

    ChainMix mix;
    mix.duck = 1.0f;

    Duck duck;
    duck.init(kRate);
    duck.set(0.002f, 0.010f, 0.020f);

    InsertChain chain;
    chain.init(kRate);

    float curve[kFrames], mono[kFrames];
    Buses buses;

    // One block before the trigger: the duck is idle, so the chain sees no curve at all.
    bool active = duck.render(curve, kFrames);
    CHECK(!active);
    fill_dc(mono, kFrames, 1.0f);
    buses.clear();
    chain.prepare(p, mix);
    chain.process(mono, kFrames, buses.out(nullptr));
    chain.prepare(p, mix);   // a second block, so the gain ramp has arrived
    fill_dc(mono, kFrames, 1.0f);
    buses.clear();
    chain.process(mono, kFrames, buses.out(nullptr));
    const float open = peak_of(buses.l, kFrames);
    CHECK_NEAR(open, 1.0f, 1e-5);

    // Trigger, then measure a block once the attack is over.
    duck.trigger(0);
    float ducked = 1.0f;
    for (int b = 0; b < 4; b++) {
        active = duck.render(curve, kFrames);
        CHECK(active);
        fill_dc(mono, kFrames, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out(curve));
        ducked = peak_of(buses.l, kFrames);
    }
    CHECK(ducked < 0.1f);

    // And it comes back.
    for (int b = 0; b < 40; b++) {
        const float *feed = duck.render(curve, kFrames) ? curve : nullptr;
        fill_dc(mono, kFrames, 1.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out(feed));
    }
    CHECK_NEAR(peak_of(buses.l, kFrames), 1.0f, 1e-5);
}

TEST(chain_duck_depth_zero_is_bypassed) {
    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);

    ChainMix mix;
    mix.duck = 0.0f;

    float curve[kFrames];
    for (int i = 0; i < kFrames; i++) curve[i] = 1.0f;     // fully ducked, and ignored

    Buses out;
    run_chain(p, mix, Signal::dc, 1.0f, 2, out, curve);
    CHECK_NEAR(peak_of(out.l, kFrames), 1.0f, 1e-5);
}

TEST(chain_a_bounce_tap_is_the_track_before_the_duck_and_changes_nothing_heard) {
    // RESAMPLE from one track (2026-11-23): the tap is the chain's block after drive, filter and
    // lo-fi and before the duck, the fader and the pan. A fully ducked track still taps at full
    // level, and the bus gets exactly what it would without a tap.
    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);
    ChainMix mix;
    mix.duck = 1.0f;
    float curve[kFrames];
    for (int i = 0; i < kFrames; i++) curve[i] = 1.0f;      // fully ducked

    InsertChain plain, tapped;
    plain.init(kRate);
    tapped.init(kRate);
    Buses a, b;
    float tap[kFrames];
    for (int block = 0; block < 3; block++) {
        float m1[kFrames], m2[kFrames];
        fill_sine(m1, kFrames, block * kFrames, 440.0f, 0.5f);
        fill_sine(m2, kFrames, block * kFrames, 440.0f, 0.5f);
        a.clear();
        b.clear();
        for (float &x : tap) x = 9.0f;
        plain.prepare(p, mix);
        tapped.prepare(p, mix);
        plain.process(m1, kFrames, a.out(curve));
        ChainOut o = b.out(curve);
        o.tap = tap;
        tapped.process(m2, kFrames, o);
        float want[kFrames];
        fill_sine(want, kFrames, block * kFrames, 440.0f, 0.5f);
        for (int i = 0; i < kFrames; i++) {
            CHECK_EQ(a.l[i], b.l[i]);                       // nothing heard changes
            CHECK_EQ(tap[i], want[i]);                      // neutral chain: the input, unducked
        }
    }
    CHECK(peak_of(a.l, kFrames) < 0.01f);                   // and the bus really was ducked
}

// --- the master ------------------------------------------------------------------------------

TEST(master_limiter_keeps_an_overdriven_mix_inside_full_scale) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends = silent_sends();
    MasterSettings master;
    master.limit = 0.8f;

    TrackParams p = neutral_params();
    ChainMix mix;

    float mono[kFrames], out[2 * kFrames];
    for (int b = 0; b < 8; b++) {
        mixer.prepare(sends, master);
        mixer.begin_block(kFrames);
        for (int t = 0; t < Mixer::kTracks; t++) {
            mixer.chain(t).prepare(p, mix);
            fill_sine(mono, kFrames, b * kFrames, 220.0f, 4.0f);   // eight loud tracks
            float *scratch = mixer.scratch();
            for (int i = 0; i < kFrames; i++) scratch[i] = mono[i];
            mixer.add_track(t, scratch);
        }
        mixer.finish_block(out, kFrames);
        for (int i = 0; i < 2 * kFrames; i++) {
            CHECK(is_finite(out[i]));
            CHECK(absolute(out[i]) <= 1.0f);
        }
    }
    CHECK(peak_of(out, 2 * kFrames) > 0.5f);   // it limited rather than muted
}

TEST(master_dj_filter_is_flat_at_the_centre) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();

    TrackParams p = neutral_params();
    p.set(kPan, kPanLeft);
    ChainMix mix;

    float mono[kFrames], expected[kFrames], out[2 * kFrames];
    for (int b = 0; b < 2; b++) {
        fill_sine(mono, kFrames, 0, 440.0f, 0.5f);
        for (int i = 0; i < kFrames; i++) expected[i] = mono[i];
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    // Flat means bypassed: the DJ filter, the compressor, the gain ramp and the limiter are all
    // skipped, so the interleaved output carries the track untouched.
    for (int i = 0; i < kFrames; i++) {
        CHECK_EQ(out[2 * i], expected[i]);
        CHECK_EQ(out[2 * i + 1], 0.0f);
    }
}

TEST(master_dj_filter_attenuates_at_both_extremes) {
    SendSettings sends = silent_sends();
    TrackParams p = neutral_params();
    ChainMix mix;

    float mono[kFrames], out[2 * kFrames];

    // Hard left on the knob: a low-pass, so a near-Nyquist mix disappears.
    {
        Mixer mixer;
        mixer.init(kRate);
        MasterSettings master = transparent_master();
        float flat_peak = 0.0f, filtered_peak = 0.0f;
        for (int b = 0; b < 8; b++) {
            fill_nyquist(mono, kFrames, b * kFrames, 0.5f);
            mixer_block(mixer, sends, master, p, mix, mono, out);
        }
        flat_peak = peak_of(out, 2 * kFrames);
        master.dj = -1.0f;
        for (int b = 0; b < 8; b++) {
            fill_nyquist(mono, kFrames, b * kFrames, 0.5f);
            mixer_block(mixer, sends, master, p, mix, mono, out);
        }
        filtered_peak = peak_of(out, 2 * kFrames);
        CHECK(flat_peak > 0.3f);
        CHECK(filtered_peak < 0.05f * flat_peak);
    }

    // Hard right: a high-pass, so DC disappears.
    {
        Mixer mixer;
        mixer.init(kRate);
        MasterSettings master = transparent_master();
        master.dj = 1.0f;
        for (int b = 0; b < 24; b++) {
            fill_dc(mono, kFrames, 0.5f);
            mixer_block(mixer, sends, master, p, mix, mono, out);
        }
        CHECK(peak_of(out, 2 * kFrames) < 0.02f);
    }
}

TEST(master_output_level_zero_is_silent) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();
    master.level = 0.0f;

    TrackParams p = neutral_params();
    ChainMix mix;
    float mono[kFrames], out[2 * kFrames];
    for (int b = 0; b < 4; b++) {
        fill_dc(mono, kFrames, 1.0f);
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    CHECK_NEAR(peak_of(out, 2 * kFrames), 0.0f, 1e-6);
}

TEST(mixer_output_is_interleaved_left_right) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();

    TrackParams p = neutral_params();
    p.set(kPan, kPanRight);        // everything in the right channel
    ChainMix mix;

    float mono[kFrames], out[2 * kFrames];
    for (int b = 0; b < 2; b++) {
        fill_dc(mono, kFrames, 0.5f);
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    for (int i = 0; i < kFrames; i++) {
        CHECK_EQ(out[2 * i], 0.0f);          // even samples are L
        CHECK(out[2 * i + 1] > 0.4f);        // odd samples are R
    }
}

// --- the sends -------------------------------------------------------------------------------

TEST(mixer_delay_repeats_at_about_the_set_time) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends;
    sends.delay_seconds = 0.05f;        // 2400 samples
    sends.delay_feedback = 0.3f;
    sends.delay_tone = 1.0f;
    sends.delay_ping_pong = false;
    sends.delay_level = 1.0f;
    sends.delay_to_reverb = 0.0f;
    sends.reverb_level = 0.0f;
    MasterSettings master = transparent_master();

    TrackParams p = neutral_params();
    p.set(kSna, 127);
    ChainMix mix;

    settle_delay(mixer, sends, master, p, mix);
    const int captured = capture_impulse(mixer, sends, master, p, mix, 120);

    int at = -1;
    float best = 0.0f;
    for (int i = 600; i < captured; i++) {
        const float a = absolute(g_capture[i]);
        if (a > best) {
            best = a;
            at = i;
        }
    }
    CHECK(best > 0.1f);               // there is a repeat
    CHECK(at > 2200 && at < 2600);    // at roughly the time that was asked for
}

namespace {

// One block through the mixer: track 0 fed `mono` when `feed`, otherwise not rendered at all --
// which is what the engine does with a track that has gone idle. Returns the block's peak.
float tail_block(Mixer &mixer, const SendSettings &sends, const MasterSettings &master,
                 const TrackParams &p, bool feed, float impulse) {
    static float mono[kFrames], out[2 * kFrames];
    ChainMix mix;
    mixer.prepare(sends, master);
    mixer.begin_block(kFrames);
    if (feed) {
        for (int i = 0; i < kFrames; i++) mono[i] = i == 0 ? impulse : 0.0f;
        mixer.chain(0).prepare(p, mix);
        mixer.add_track(0, mono);
    }
    mixer.finish_block(out, kFrames);
    float peak = 0.0f;
    for (int i = 0; i < 2 * kFrames; i++) peak = absolute(out[i]) > peak ? absolute(out[i]) : peak;
    return peak;
}

}  // namespace

TEST(mixer_a_long_delay_tail_is_not_cut_off_and_a_finished_one_leaves_nothing_to_replay) {
    // The tail gate stopped the delay after at most 8 s: at feedback 0.95 on a 1 s delay the
    // echoes were still plainly audible, and stopped dead. The frozen line then replayed the next
    // time the send was fed. The gate now holds until the tail is 60 dB down.
    static Mixer mixer;
    mixer.init(kRate);
    SendSettings sends;
    sends.delay_seconds = 1.0f;
    sends.delay_feedback = 0.95f;
    sends.delay_tone = 1.0f;
    sends.delay_ping_pong = false;
    sends.delay_level = 1.0f;
    sends.delay_to_reverb = 0.0f;
    sends.reverb_level = 0.0f;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    p.set(kSnb, 0);

    const int per_second = int(kRate) / kFrames;
    tail_block(mixer, sends, master, p, true, 1.0f);
    float first = 0.0f, at_ten = 0.0f;
    for (int b = 1; b < per_second * 11; b++) {
        const float peak = tail_block(mixer, sends, master, p, false, 0.0f);
        if (b < per_second * 2) first = peak > first ? peak : first;
        if (b >= per_second * 10) at_ten = peak > at_ten ? peak : at_ten;
    }
    CHECK(first > 0.01f);
    // Measured 0.91 and 0.15: the tone filter softens each pass, so the peak falls faster than
    // 0.95 per repeat, but -15 dB is still plainly audible. The old gate gave exactly 0 here.
    CHECK(at_ten > 0.05f * first);

    // A short, light delay, run out, then fed silence: nothing audible comes back.
    static Mixer quick;
    quick.init(kRate);
    sends.delay_seconds = 0.2f;
    sends.delay_feedback = 0.5f;
    tail_block(quick, sends, master, p, true, 1.0f);
    float echo = 0.0f;
    for (int b = 1; b < per_second * 4; b++) {
        const float peak = tail_block(quick, sends, master, p, false, 0.0f);
        echo = peak > echo ? peak : echo;
    }
    float replay = 0.0f;
    for (int b = 0; b < per_second; b++) {
        const float peak = tail_block(quick, sends, master, p, true, 0.0f);
        replay = peak > replay ? peak : replay;
    }
    CHECK(echo > 0.01f);
    CHECK(replay < 0.002f * echo);
}

TEST(mixer_reverb_produces_a_decaying_tail) {
    Mixer mixer;
    mixer.init(kRate);

    SendSettings sends;
    sends.delay_level = 0.0f;
    sends.delay_to_reverb = 0.0f;
    sends.reverb_decay_s = 0.3f;
    sends.reverb_damping = 0.3f;
    sends.reverb_level = 1.0f;
    MasterSettings master = transparent_master();

    TrackParams p = neutral_params();
    p.set(kSnb, 127);              // send B only: the delay is never fed
    ChainMix mix;

    const int captured = capture_impulse(mixer, sends, master, p, mix, 150);
    CHECK_EQ(captured, 150 * kFrames);

    // The network's output comes off its delay lines, the shortest of which is 1123 samples, so
    // the tail starts there rather than at the dry hit.
    const float early = energy_of(g_capture + 1200, 1024);
    const float late = energy_of(g_capture + 8000, 1024);
    CHECK(early > 0.0f);
    CHECK(late > 0.0f);                 // a tail, not a gate
    CHECK(late < 0.25f * early);        // and it decays
}

// Send C, the chorus: idle until a track sends to it, then wide (left and right differ), and
// stopped again a few blocks after the feed ends.
TEST(mixer_chorus_runs_only_while_fed_and_comes_back_wide) {
    SendSettings sends = silent_sends();
    sends.chorus_depth = 1.0f;
    sends.chorus_rate_hz = 2.0f;
    sends.chorus_level = 1.0f;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    float out[2 * kFrames];
    float mono[kFrames];

    // No send: the chorus never runs, and the output is the dry track alone, bit for bit.
    static Mixer dry;
    dry.init(kRate);
    ChainMix none;
    float dry_peak = 0.0f;
    for (int b = 0; b < 40; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        mixer_block(dry, sends, master, p, none, mono, out);
        CHECK(!dry.chorus_running());
        for (int i = 0; i < kFrames; i++) {
            CHECK_EQ(out[2 * i], out[2 * i + 1]);       // centred and nothing else: L == R
            dry_peak = absolute(out[2 * i]) > dry_peak ? absolute(out[2 * i]) : dry_peak;
        }
    }
    CHECK(dry_peak > 0.1f);

    // Half the track to the chorus: it runs, and the two sides read their lines a quarter turn
    // apart, so the output is no longer the same on both.
    static Mixer wet;
    wet.init(kRate);
    ChainMix half;
    half.chorus = 0.5f;
    float differ = 0.0f;
    for (int b = 0; b < 200; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        mixer_block(wet, sends, master, p, half, mono, out);
        CHECK(wet.chorus_running());
        for (int i = 0; i < kFrames; i++) {
            CHECK(is_finite(out[2 * i]) && is_finite(out[2 * i + 1]));
            const float d = absolute(out[2 * i] - out[2 * i + 1]);
            differ = d > differ ? d : differ;
        }
    }
    CHECK(differ > 0.01f);

    // Its feed gone, it rings out its 13 ms and stops; what it then adds is nothing.
    ChainMix off;
    for (int b = 0; b < 20; b++) mixer_block(wet, sends, master, p, off, nullptr, out);
    CHECK(!wet.chorus_running());
    for (int i = 0; i < 2 * kFrames; i++) CHECK_EQ(out[i], 0.0f);
}

// STEMS and USB's Out 1-8 (Mixer::set_stems): with the stem planes on, the mix is what it is with
// them off, a track that added to its stem is in stems_sounding(), its plane holds its sound, and
// with set_stem_frames the same block interleaved (strata_stem_join).
TEST(mixer_stems_leave_the_mix_as_it_is) {
    SendSettings sends = silent_sends();
    sends.chorus_depth = 1.0f;
    sends.chorus_rate_hz = 2.0f;
    sends.chorus_level = 1.0f;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    ChainMix mix;
    mix.chorus = 0.3f;
    static Mixer plain;
    static Mixer stems;
    plain.init(kRate);
    stems.init(kRate);
    stems.set_stems(true);
    stems.set_stem_returns(false);
    stems.set_stem_frames(true);
    CHECK_EQ(int(stems.stems_sounding()), 0);
    float a[2 * kFrames], b[2 * kFrames], mono[kFrames];
    float worst = 0.0f, stem_peak = 0.0f;
    for (int n = 0; n < 60; n++) {
        fill_signal(Signal::sine, mono, kFrames, n, 0.5f);
        mixer_block(plain, sends, master, p, mix, mono, a);
        mixer_block(stems, sends, master, p, mix, mono, b);
        CHECK_EQ(int(stems.stems_sounding()), 1);
        for (int i = 0; i < 2 * kFrames; i++) worst = absolute(a[i] - b[i]) > worst ? absolute(a[i] - b[i]) : worst;
        for (int i = 0; i < kFrames; i++) {
            stem_peak = absolute(stems.stem(0, 0)[i]) > stem_peak ? absolute(stems.stem(0, 0)[i]) : stem_peak;
            CHECK_EQ(stems.stem_frames(0)[2 * i], stems.stem(0, 0)[i]);
            CHECK_EQ(stems.stem_frames(0)[2 * i + 1], stems.stem(0, 1)[i]);
        }
    }
    CHECK(worst < 1e-6f);
    CHECK(stem_peak > 0.1f);
    CHECK_EQ(int(plain.stems_sounding()), 0);
    stems.set_stems(false);
    CHECK_EQ(int(stems.stems_sounding()), 0);
}

// C>R: the chorus feeds the reverb, which then runs on a track that sends to neither A nor B.
TEST(mixer_chorus_can_feed_the_reverb) {
    SendSettings sends = silent_sends();
    sends.chorus_level = 0.0f;           // the chorus is not heard directly
    sends.chorus_to_reverb = 1.0f;
    sends.reverb_level = 1.0f;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    ChainMix mix;
    mix.chorus = 1.0f;
    static Mixer mixer;
    mixer.init(kRate);
    float out[2 * kFrames];
    float mono[kFrames];
    for (int b = 0; b < 20; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, 0.5f);
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    CHECK(mixer.chorus_running());
    CHECK(mixer.reverb_running());
}

// RDK: the reverb's return rides the kit's duck. A tail ringing with nothing new going in is
// pulled down while the duck is down by about RDK, and is left alone at RDK 0 and once the duck
// has let go.
namespace {
float reverb_tail_energy(float rdk, int from_block, int blocks) {
    SendSettings sends = silent_sends();
    sends.reverb_level = 1.0f;
    sends.reverb_decay_s = 4.0f;
    sends.reverb_duck = rdk;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    p.set(kSnb, 127);
    ChainMix mix;
    static Mixer mixer;
    mixer.init(kRate);
    mixer.set_duck(0.001f, 0.1f, 0.05f);
    static float out[2 * kFrames];
    float mono[kFrames];
    float sum = 0.0f;
    for (int b = 0; b < 60; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, b < 20 ? 0.5f : 0.0f);
        if (b == 30) mixer.trigger_duck(0);     // well into the tail; held for 100 ms
        mixer_block(mixer, sends, master, p, mix, mono, out);
        if (b >= from_block && b < from_block + blocks) sum += energy_of(out, 2 * kFrames);
    }
    return sum;
}
}  // namespace

TEST(mixer_reverb_duck_pulls_the_return_down_while_the_duck_is_down) {
    // Blocks 32-36 sit inside the duck's 100 ms hold.
    const float open = reverb_tail_energy(0.0f, 32, 4);
    const float half = reverb_tail_energy(0.5f, 32, 4);
    const float full = reverb_tail_energy(1.0f, 32, 4);
    CHECK(open > 0.0f);
    CHECK_NEAR(half / open, 0.25f, 0.05f);      // 1 - 0.5: a quarter of the energy
    CHECK(full < 1e-4f * open);
    // Before the duck fires, RDK changes nothing at all.
    CHECK_EQ(reverb_tail_energy(1.0f, 22, 6), reverb_tail_energy(0.0f, 22, 6));
}

// RDK with the reverb idle: the duck running must not mix in what the shared wet buffer last
// held (here the frozen delay's block, which then played twice and buzzed at the duck's rate).
// With the reverb never running, RDK changes nothing at all.
namespace {
float idle_reverb_duck_energy(float rdk) {
    SendSettings sends = silent_sends();
    sends.delay_seconds = 0.1f;
    sends.delay_feedback = 0.5f;
    sends.delay_level = 1.0f;
    sends.delay_to_reverb = 0.0f;
    sends.reverb_level = 1.0f;
    sends.reverb_duck = rdk;
    const MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    p.set(kSnb, 0);
    ChainMix mix;
    static Mixer mixer;
    mixer.init(kRate);
    mixer.set_duck(0.001f, 0.1f, 0.05f);
    static float out[2 * kFrames];
    float mono[kFrames];
    float sum = 0.0f;
    for (int b = 0; b < 120; b++) {
        fill_signal(Signal::sine, mono, kFrames, b, b < 40 ? 0.5f : 0.0f);
        if (b == 60) mixer.freeze_delay(true);
        if (b >= 60 && b % 8 == 0) mixer.trigger_duck(0);
        mixer_block(mixer, sends, master, p, mix, mono, out);
        if (b >= 60) sum += energy_of(out, 2 * kFrames);
    }
    mixer.freeze_delay(false);
    return sum;
}
}  // namespace

TEST(mixer_reverb_duck_adds_nothing_while_the_reverb_is_idle) {
    const float open = idle_reverb_duck_energy(0.0f);
    CHECK(open > 0.0f);
    CHECK_EQ(idle_reverb_duck_energy(0.5f), open);
    CHECK_EQ(idle_reverb_duck_energy(1.0f), open);
}

// PSH: gain into the limiter. Unity at 0 (bit-exact with no push), louder and denser above it,
// and never past the ceiling.
TEST(mixer_push_drives_the_limiter_without_passing_the_ceiling) {
    const SendSettings sends = silent_sends();
    MasterSettings master;
    master.compressor = 0.0f;
    TrackParams p = neutral_params();
    ChainMix mix;
    static float out[2 * kFrames];
    float mono[kFrames];
    float rms[3] = {}, peak[3] = {};
    const float pushes[3] = {1.0f, 2.0f, 4.0f};
    for (int k = 0; k < 3; k++) {
        master.push = pushes[k];
        static Mixer mixer;
        mixer.init(kRate);
        for (int b = 0; b < 40; b++) {
            fill_signal(Signal::sine, mono, kFrames, b, 0.6f);
            mixer_block(mixer, sends, master, p, mix, mono, out);
            if (b >= 20) {
                rms[k] += energy_of(out, 2 * kFrames);
                peak[k] = peak_of(out, 2 * kFrames) > peak[k] ? peak_of(out, 2 * kFrames) : peak[k];
            }
        }
    }
    CHECK(rms[1] > 1.5f * rms[0]);
    CHECK(rms[2] > rms[1]);
    for (float pk : peak) CHECK(pk <= 1.0f);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::push), 0), 1.0f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::push), 127), 4.0f, 1e-3);
}

// --- the techno shaping (2026-11-29): CLP, MNO and the return's rumble stage RDR RLP ----------
namespace {
// One track's sine at `hz` and `level`, panned by `pan` (0 hard left), through `blocks` blocks;
// the left and right energy of the last `measure` of them.
struct StereoEnergy {
    float left = 0.0f, right = 0.0f, peak = 0.0f;
};
StereoEnergy shaped(const SendSettings &sends, const MasterSettings &master, float hz, float level,
                    uint8_t pan, int feed_blocks, int blocks, int measure) {
    TrackParams p = neutral_params();
    p.set(kPan, pan);
    if (sends.reverb_level > 0.0f) p.set(kSnb, 127);
    ChainMix mix;
    static Mixer mixer;
    mixer.init(kRate);
    static float out[2 * kFrames];
    float mono[kFrames];
    StereoEnergy e;
    for (int b = 0; b < blocks; b++) {
        if (b < feed_blocks) fill_sine(mono, kFrames, b * kFrames, hz, level);
        else for (float &x : mono) x = 0.0f;
        mixer_block(mixer, sends, master, p, mix, mono, out);
        if (b >= blocks - measure) {
            for (int i = 0; i < kFrames; i++) {
                e.left += out[2 * i] * out[2 * i];
                e.right += out[2 * i + 1] * out[2 * i + 1];
                const float a = absolute(out[2 * i]) > absolute(out[2 * i + 1]) ? absolute(out[2 * i])
                                                                                 : absolute(out[2 * i + 1]);
                e.peak = a > e.peak ? a : e.peak;
            }
        }
    }
    return e;
}
}  // namespace

// CLP drives the mix into a curve whose ceiling is full scale (2026-12-09): a quiet signal comes
// out louder by the drive, a loud one is rounded under full scale with a lower crest factor. The
// CLP before it brought the drive back down after the curve, so its ceiling fell to -12 dB at the
// top and the limiter after it had nothing left to do (the engine review of 2026-12-09).
TEST(mixer_clip_drives_into_a_full_scale_ceiling) {
    const SendSettings sends = silent_sends();
    MasterSettings off = transparent_master();
    off.limit = 0.98f;   // the limiter out of the way
    MasterSettings on = off;
    on.clip = 4.0f;    // CLP at the top, +12 dB of drive
    // Quiet (-40 dB): 16 times the energy, the curve nearly a line down there.
    const StereoEnergy q_off = shaped(sends, off, 100.0f, 0.01f, kPanCentre, 40, 40, 20);
    const StereoEnergy q_on = shaped(sends, on, 100.0f, 0.01f, kPanCentre, 40, 40, 20);
    CHECK_NEAR(q_on.left / q_off.left, 16.0f, 0.5f);
    // Loud (-6 dB, driven to +6 dB): the peaks stay under full scale and the crest falls.
    const StereoEnergy l_off = shaped(sends, off, 100.0f, 0.5f, kPanCentre, 40, 40, 20);
    const StereoEnergy l_on = shaped(sends, on, 100.0f, 0.5f, kPanCentre, 40, 40, 20);
    CHECK(l_on.peak <= 1.0f);
    CHECK(l_on.peak > 0.95f);
    const float crest_off = l_off.peak * l_off.peak * float(20 * kFrames) / l_off.left;
    const float crest_on = l_on.peak * l_on.peak * float(20 * kFrames) / l_on.left;
    std::printf("    CLP top: quiet x%.2f, loud peak %.3f, crest %.2f against %.2f\n",
                double(q_on.left / q_off.left), double(l_on.peak), double(crest_on), double(crest_off));
    CHECK(crest_on < 0.85f * crest_off);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::clip), 0), 1.0f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::clip), 127), 4.0f, 1e-3);
}

TEST(mixer_mono_low_folds_the_lows_to_the_middle_and_leaves_the_highs_wide) {
    const SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();
    master.mono_low_hz = 120.0f;
    // A 50 Hz sine panned hard left comes out of both sides nearly alike.
    const StereoEnergy low = shaped(sends, master, 50.0f, 0.3f, 0, 60, 60, 20);
    CHECK(low.right > 0.7f * low.left);
    // A 2 kHz one stays on the left.
    const StereoEnergy high = shaped(sends, master, 2000.0f, 0.3f, 0, 60, 60, 20);
    CHECK(high.right < 0.01f * high.left);
    // And off, the low one stays left too.
    master.mono_low_hz = 0.0f;
    const StereoEnergy wide = shaped(sends, master, 50.0f, 0.3f, 0, 60, 60, 20);
    CHECK(wide.right < 0.01f * wide.left);
    CHECK_EQ(master_value_from_byte(uint8_t(MasterField::mono_low), 0), 0.0f);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::mono_low), 1), 40.0f, 0.1f);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::mono_low), 127), 200.0f, 1.0f);
}

namespace {
// Track 0 as a drum track (`member`) or not, its sine at `hz` through the drum bus as `master`
// sets it; the sum of both sides' energy and the peak over the last 100 of 400 blocks (0.53 s,
// so OTT's 100 ms rise has settled).
StereoEnergy drum_bus_run(const MasterSettings &master, bool member, float hz, float level) {
    TrackParams p = neutral_params();
    ChainMix mix;
    static Mixer mixer;
    mixer.init(kRate);
    static float out[2 * kFrames];
    float mono[kFrames];
    StereoEnergy e;
    for (int b = 0; b < 400; b++) {
        fill_sine(mono, kFrames, b * kFrames, hz, level);
        mixer.set_drum_bus(member ? 1 : 0, 55.0f);
        mixer_block(mixer, silent_sends(), master, p, mix, mono, out);
        if (b >= 300) {
            for (int i = 0; i < kFrames; i++) {
                e.left += out[2 * i] * out[2 * i] + out[2 * i + 1] * out[2 * i + 1];
                const float a = absolute(out[2 * i]);
                e.peak = a > e.peak ? a : e.peak;
            }
        }
    }
    return e;
}
}  // namespace

TEST(mixer_drum_bus_off_is_no_bus_and_leaves_other_tracks_alone) {
    const MasterSettings off = transparent_master();
    MasterSettings on = off;
    on.drum_drive = 1.0f;
    on.drum_boom = 1.0f;
    on.drum_glue = 1.0f;
    // All three at 0: a drum track sounds exactly as it does with no bus.
    const StereoEnergy plain = drum_bus_run(off, false, 100.0f, 0.4f);
    const StereoEnergy member = drum_bus_run(off, true, 100.0f, 0.4f);
    CHECK_EQ(member.left, plain.left);
    // Turned up, a track that is not a drum is untouched by it.
    const StereoEnergy other = drum_bus_run(on, false, 100.0f, 0.4f);
    CHECK_EQ(other.left, plain.left);
    // And a drum track is changed.
    const StereoEnergy driven = drum_bus_run(on, true, 100.0f, 0.4f);
    CHECK(driven.left != plain.left);
}

TEST(mixer_drum_bus_glue_brings_a_loud_bus_down) {
    const MasterSettings off = transparent_master();
    MasterSettings glue = off;
    glue.drum_glue = 1.0f;
    const StereoEnergy plain = drum_bus_run(off, true, 100.0f, 0.5f);
    const StereoEnergy glued = drum_bus_run(glue, true, 100.0f, 0.5f);
    CHECK(glued.peak < 0.6f * plain.peak);       // -6 dB over -18 dB at 4:1 takes about 7 dB
    // A quiet bus, under the threshold, passes as it was, but for the bus's 27 Hz high-pass
    // (0.1 dB at 100 Hz).
    const StereoEnergy quiet = drum_bus_run(off, true, 100.0f, 0.05f);
    const StereoEnergy quiet_glued = drum_bus_run(glue, true, 100.0f, 0.05f);
    CHECK_NEAR(quiet_glued.left / quiet.left, 1.0f, 0.04f);
}

TEST(mixer_drum_bus_boom_rings_at_the_kick_note) {
    const MasterSettings off = transparent_master();
    MasterSettings boom = off;
    boom.drum_boom = 1.0f;
    // At the kick's note (55 Hz here) the boom adds; an octave and more away it adds far less.
    const float at = drum_bus_run(boom, true, 55.0f, 0.2f).left / drum_bus_run(off, true, 55.0f, 0.2f).left;
    const float away = drum_bus_run(boom, true, 220.0f, 0.2f).left / drum_bus_run(off, true, 220.0f, 0.2f).left;
    CHECK(at > 1.5f);
    CHECK(away < 1.15f);
}

TEST(mixer_drum_bus_ott_lifts_a_quiet_low_end_and_leaves_a_loud_one) {
    const MasterSettings off = transparent_master();
    MasterSettings ott = off;
    ott.drum_low = 1.0f;
    // A quiet 50 Hz (-32 dB): lifted, by up to +12 dB.
    const float quiet = drum_bus_run(ott, true, 50.0f, 0.025f).left / drum_bus_run(off, true, 50.0f, 0.025f).left;
    CHECK(quiet > 4.0f);          // more than +6 dB of energy
    CHECK(quiet < 17.0f);         // and not past the +12 dB ceiling
    // A loud one, over the target, is left alone, but for the bus's 27 Hz high-pass (about
    // -0.2 dB at 50 Hz).
    const float loud = drum_bus_run(ott, true, 50.0f, 0.4f).left / drum_bus_run(off, true, 50.0f, 0.4f).left;
    CHECK_NEAR(loud, 0.95f, 0.05f);
    // And a quiet 2 kHz tone is above the band: not lifted.
    const float high = drum_bus_run(ott, true, 2000.0f, 0.025f).left / drum_bus_run(off, true, 2000.0f, 0.025f).left;
    CHECK_NEAR(high, 1.0f, 0.1f);
}

TEST(mixer_return_rumble_stage_makes_the_reverb_a_mono_low_growl) {
    SendSettings sends = silent_sends();
    sends.reverb_level = 1.0f;
    sends.reverb_decay_s = 3.0f;
    const MasterSettings master = transparent_master();
    // The tail of a 1 kHz tone panned left, measured after the dry tone has stopped.
    const StereoEnergy plain = shaped(sends, master, 1000.0f, 0.3f, 0, 20, 50, 20);
    CHECK(plain.left > 0.0f);
    // RLP at 80 Hz: most of a 1 kHz tail is gone, and what is left is mono.
    sends.reverb_low_pass_hz = 80.0f;
    const StereoEnergy dark = shaped(sends, master, 1000.0f, 0.3f, 0, 20, 50, 20);
    CHECK(dark.left + dark.right < 0.05f * (plain.left + plain.right));
    CHECK_NEAR(dark.left, dark.right, 1e-6f * (plain.left + plain.right) + 1e-3f * dark.left);
    // RDR alone: the return is mono, and driven it is not quieter than it was.
    sends.reverb_low_pass_hz = 0.0f;
    sends.reverb_drive = 8.0f;
    const StereoEnergy driven = shaped(sends, master, 1000.0f, 0.3f, 0, 20, 50, 20);
    CHECK_NEAR(driven.left, driven.right, 1e-3f * driven.left);
    CHECK(driven.left + driven.right > 0.5f * (plain.left + plain.right));
    // Both off is the return exactly as before.
    sends.reverb_drive = 1.0f;
    const StereoEnergy again = shaped(sends, master, 1000.0f, 0.3f, 0, 20, 50, 20);
    CHECK_EQ(again.left, plain.left);
    CHECK_EQ(again.right, plain.right);
    CHECK_EQ(send_value_from_byte(uint8_t(SendField::reverb_low_pass), 0, 0.5f), 0.0f);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_low_pass), 1, 0.5f), 250.0f, 0.5f);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_low_pass), 127, 0.5f), 60.0f, 0.5f);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_drive), 127, 0.5f), 16.0f, 0.02f);
}

TEST(mixer_delay_can_feed_the_reverb) {
    SendSettings sends;
    sends.delay_seconds = 0.03f;       // 1440 samples
    sends.delay_feedback = 0.0f;
    sends.delay_ping_pong = false;
    sends.delay_level = 0.0f;          // the delay is not heard directly at all
    sends.delay_to_reverb = 1.0f;
    sends.reverb_decay_s = 0.5f;
    sends.reverb_level = 1.0f;
    MasterSettings master = transparent_master();

    TrackParams p = neutral_params();
    p.set(kSna, 127);                  // send A only
    p.set(kSnb, 0);
    ChainMix mix;

    float with_feed = 0.0f, without_feed = 0.0f;
    {
        Mixer mixer;
        mixer.init(kRate);
        settle_delay(mixer, sends, master, p, mix);
        const int captured = capture_impulse(mixer, sends, master, p, mix, 60);
        with_feed = energy_of(g_capture + 1600, captured - 1600);
    }
    {
        SendSettings no_feed = sends;
        no_feed.delay_to_reverb = 0.0f;
        Mixer mixer;
        mixer.init(kRate);
        settle_delay(mixer, no_feed, master, p, mix);
        const int captured = capture_impulse(mixer, no_feed, master, p, mix, 60);
        without_feed = energy_of(g_capture + 1600, captured - 1600);
    }
    // The only route from the track to the output after the echo time is delay -> reverb.
    CHECK(with_feed > 1e-6f);
    CHECK_EQ(without_feed, 0.0f);
}

// --- extremes --------------------------------------------------------------------------------

TEST(chain_stays_finite_at_parameter_extremes) {
    const uint8_t extremes[2] = {0, 127};
    for (int which = 0; which < 2; which++) {
        TrackParams p = params_all(extremes[which]);

        ChainMix mix;
        mix.level = which ? 4.0f : 1.0f;
        mix.duck = which ? 1.0f : 0.0f;

        float curve[kFrames];
        for (int i = 0; i < kFrames; i++) curve[i] = 1.0f;

        InsertChain chain;
        chain.init(kRate);
        ed::Random random(0x1234567u);

        float mono[kFrames];
        Buses buses;
        for (int b = 0; b < 60; b++) {
            fill_noise(mono, kFrames, random, 4.0f);
            buses.clear();
            chain.prepare(p, mix);
            chain.process(mono, kFrames, buses.out(curve));
            for (int i = 0; i < kFrames; i++) {
                CHECK(is_finite(buses.l[i]));
                CHECK(is_finite(buses.r[i]));
                CHECK(is_finite(buses.a[i]));
                CHECK(is_finite(buses.b[i]));
            }
        }
    }
}

TEST(mixer_stays_finite_and_bounded_at_parameter_extremes) {
    const uint8_t extremes[2] = {0, 127};
    for (int which = 0; which < 2; which++) {
        Mixer mixer;
        mixer.init(kRate);

        SendSettings sends;
        sends.delay_seconds = which ? 4.0f : 0.0f;     // both out of range, so both get clamped
        sends.delay_feedback = which ? 2.0f : -1.0f;
        sends.delay_tone = float(which);
        sends.delay_ping_pong = which != 0;
        sends.delay_level = which ? 4.0f : 0.0f;
        sends.delay_to_reverb = float(which);
        sends.reverb_decay_s = which ? 30.0f : 0.0f;
        sends.reverb_damping = float(which);
        sends.reverb_high_pass_hz = which ? 4000.0f : 0.0f;
        sends.reverb_level = which ? 4.0f : 0.0f;

        MasterSettings master;
        master.dj = which ? 1.0f : -1.0f;
        master.compressor = float(which);
        master.limit = which ? 0.98f : 0.0f;
        master.level = 1.0f;

        TrackParams p = params_all(extremes[which]);
        ChainMix mix;
        mix.level = which ? 4.0f : 1.0f;
        mix.duck = float(which);

        ed::Random random(0x89ABCDEu);
        float out[2 * kFrames];
        for (int b = 0; b < 120; b++) {
            if (b % 7 == 0) mixer.trigger_duck(uint32_t(b % kFrames));
            mixer.prepare(sends, master);
            mixer.begin_block(kFrames);
            for (int t = 0; t < Mixer::kTracks; t++) {
                mixer.chain(t).prepare(p, mix);
                float *scratch = mixer.scratch();
                fill_noise(scratch, kFrames, random, 4.0f);
                mixer.add_track(t, scratch);
            }
            mixer.finish_block(out, kFrames);
            for (int i = 0; i < 2 * kFrames; i++) {
                CHECK(is_finite(out[i]));
                CHECK(absolute(out[i]) <= 1.0f);   // the limiter's promise, whatever happens
            }
        }
    }
}

TEST(chain_parameter_names_cover_its_eight_slots) {
    const int owned[8] = {kDrv, kCut, kRes, kMod, kLof, kPan, kSna, kSnb};
    for (int i = 0; i < 8; i++) {
        const char *name = InsertChain::param_name(owned[i]);
        CHECK(name[0] != '-');
        CHECK(name[0] != 0 && name[1] != 0 && name[2] != 0 && name[3] == 0);
    }
    // The machine's own pages stay the machine's.
    for (int i = 0; i < 4; i++) {
        CHECK_EQ(InsertChain::param_name(page_first(Page::src) + i)[0], '-');
        CHECK_EQ(InsertChain::param_name(page_first(Page::amp) + i)[0], '-');
    }
}

// --- the duck's trigger is deferred, not dropped --------------------------------------------

TEST(duck_carries_a_trigger_aimed_past_the_end_of_the_block) {
    // `Duck::render` used to clear `pending_` unconditionally and then look for the frame inside
    // the block. For a frame past the block's end the equality never fired, so the trigger was
    // LOST rather than deferred -- and the only caller hands it `StepEvent::frame`, whose later
    // ratchet hits sit thousands of frames into the step. A kick roll on the duck-source track
    // pumped once and then not at all.
    //
    // dsp/chain.hpp's contract states no precondition on the frame, so the code must not have
    // one. app/engine.cpp defers those events itself now; this is the other half of it.
    Duck duck;
    duck.init(kRate);
    duck.set(0.003f, 0.040f, 0.120f);

    // Frame 2769: where a 2-hit ratchet's second hit lands at 130 BPM, and 43 blocks away.
    duck.trigger(2769);

    float curve[kFrames];
    float reached = 0.0f;
    int fired_block = -1;
    for (int b = 0; b < 80; b++) {
        for (int i = 0; i < kFrames; i++) curve[i] = 0.0f;
        const bool active = duck.render(curve, kFrames);
        float peak = 0.0f;
        for (int i = 0; i < kFrames; i++) {
            if (curve[i] > peak) peak = curve[i];
        }
        if (peak > 0.01f && fired_block < 0) fired_block = b;
        if (peak > reached) reached = peak;
        (void)active;
    }
    CHECK(fired_block >= 0);                 // it fired at all, which it did not before
    CHECK_EQ(fired_block, 2769 / kFrames);      // in the block its frame falls in
    CHECK(reached > 0.9f);                   // and ducked fully

    // And one frame past the block end is the boundary that used to swallow it silently.
    Duck edge;
    edge.init(kRate);
    edge.set(0.003f, 0.040f, 0.120f);
    edge.trigger(uint32_t(kFrames));
    for (int i = 0; i < kFrames; i++) curve[i] = 0.0f;
    edge.render(curve, kFrames);
    float first = 0.0f;
    for (int i = 0; i < kFrames; i++) {
        if (curve[i] > first) first = curve[i];
    }
    CHECK_EQ(first, 0.0f);                   // nothing in the block before it
    for (int i = 0; i < kFrames; i++) curve[i] = 0.0f;
    CHECK(edge.render(curve, kFrames));
    CHECK(curve[0] > 0.0f);                  // and it fires on frame 0 of the next
}

// --- the encoder domain: bytes in, physical values out ----------------------------------------
//
// Every send and master field is a BYTE under the encoder and in PROJECT.BIN (core/project.hpp
// says why), and a float only once it reaches the mixer. dsp/buses.cpp is the only place that
// knows what a byte means, so this is where the mapping is pinned.

TEST(buses_a_division_byte_round_trips_to_its_index) {
    // The byte a division is stored as has to read back as THAT division. The bands are 12.8
    // bytes wide -- 128 does not divide by ten -- and rounding the band down to twelve put the
    // top division's byte in the band below it, so `delay_division_byte(9)` came back as 8.
    for (int i = 0; i < kDelayDivisions; i++) {
        CHECK_EQ(delay_division_index(delay_division_byte(i)), i);
    }

    // Out of range is clamped at both ends rather than reading off the table.
    CHECK_EQ(delay_division_index(delay_division_byte(-5)), 0);
    CHECK_EQ(delay_division_index(delay_division_byte(99)), kDelayDivisions - 1);

    // And every byte an encoder can produce names a division, with the two ends where they
    // belong -- a byte is 0-127 and nothing may read past the table.
    CHECK_EQ(delay_division_index(0), 0);
    CHECK_EQ(delay_division_index(127), kDelayDivisions - 1);
    CHECK_EQ(delay_division_index(255), kDelayDivisions - 1);
    for (int b = 0; b <= 255; b++) {
        const int index = delay_division_index(uint8_t(b));
        CHECK(index >= 0 && index < kDelayDivisions);
    }

    // The names are four characters at most: the screen's slot is that wide.
    for (int i = 0; i < kDelayDivisions; i++) {
        const char *name = delay_division_name(delay_division_byte(i));
        int length = 0;
        while (name[length] != 0) length++;
        CHECK(length >= 3 && length <= 5);
    }
    CHECK_EQ(delay_division_name(delay_division_byte(2)), "1/16");
    CHECK_EQ(delay_division_name(delay_division_byte(5)), "1/8D");
}

TEST(buses_a_division_is_a_time_only_once_the_tempo_is_known) {
    // docs/SPEC.md makes send A tempo-synced, so the file stores a division and dsp/ turns it
    // into seconds with the beat length the app hands it. At 120 BPM a beat is half a second.
    const float beat = 0.5f;
    CHECK_NEAR(delay_division_seconds(delay_division_byte(6), beat), 0.5f, 1e-6);   // 1/4
    CHECK_NEAR(delay_division_seconds(delay_division_byte(4), beat), 0.25f, 1e-6);  // 1/8
    CHECK_NEAR(delay_division_seconds(delay_division_byte(5), beat), 0.375f, 1e-6); // 1/8D
    CHECK_NEAR(delay_division_seconds(delay_division_byte(9), beat), 2.0f, 1e-6);   // a bar

    // The divisions are in order, shortest first, so turning the encoder up lengthens the delay.
    for (int i = 1; i < kDelayDivisions; i++) {
        CHECK(delay_division_seconds(delay_division_byte(i), beat) >
              delay_division_seconds(delay_division_byte(i - 1), beat));
    }

    // Halving the tempo doubles every division, and the triplet is a third of its straight
    // neighbour two places up -- which is what makes it a triplet rather than a nearby number.
    CHECK_NEAR(delay_division_seconds(delay_division_byte(6), 1.0f), 1.0f, 1e-6);
    CHECK_NEAR(delay_division_seconds(delay_division_byte(3), beat),
               delay_division_seconds(delay_division_byte(6), beat) / 3.0f, 1e-6);
}

TEST(buses_a_byte_maps_onto_each_field_s_own_range) {
    // The ends, which are the values that matter: a level knob at the top has to be unity gain
    // and not 0.992 of it, and a feedback at the top has to be the 0.95 the field allows and
    // not 1.0, which is a delay that never stops growing.
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::delay_level), 127, 0.5f), 1.0f, 1e-6);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::delay_level), 0, 0.5f), 0.0f, 1e-6);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::delay_feedback), 127, 0.5f), 0.95f, 1e-6);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_level), 127, 0.5f), 1.0f, 1e-6);

    // The ping-pong is a switch, so the upper half of the travel is on.
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::delay_ping_pong), 63, 0.5f), 0.0f, 1e-6);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::delay_ping_pong), 64, 0.5f), 1.0f, 1e-6);

    // The two EXPONENTIAL fields, where equal encoder steps are equal musical steps: a reverb
    // decay linear in seconds spends four fifths of its travel in cathedrals.
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_decay_s), 0, 0.5f), 0.2f, 1e-5);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_decay_s), 127, 0.5f), 30.0f, 0.01);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_high_pass_hz), 0, 0.5f), 20.0f,
               1e-4);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_high_pass_hz), 127, 0.5f), 2000.0f,
               1.0);
    // Equal steps, equal ratios: the middle of the travel is the geometric mean of the ends,
    // sqrt(0.2 * 30) = 2.449 s -- 2.498 here because byte 64 of 127 is a hair past halfway.
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_decay_s), 64, 0.5f), 2.498f, 0.01);
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::reverb_decay_s), 32, 0.5f) *
                   send_value_from_byte(uint8_t(SendField::reverb_decay_s), 96, 0.5f),
               send_value_from_byte(uint8_t(SendField::reverb_decay_s), 64, 0.5f) *
                   send_value_from_byte(uint8_t(SendField::reverb_decay_s), 64, 0.5f),
               0.01);

    // An index this build does not have reads 0 rather than off the end.
    CHECK_NEAR(send_value_from_byte(uint8_t(SendField::count), 127, 0.5f), 0.0f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::count), 127), 0.0f, 1e-6);

    // The master's one SIGNED field: 64 is exactly the DJ filter's flat, bypassed centre, which
    // has to be reachable by value and not merely nearly.
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::dj), 64), 0.0f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::dj), 0), -1.0f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::dj), 127), 1.0f, 1e-6);
    // The limiter's threshold does not reach 0, because a threshold of zero is a limiter that
    // removes everything, and it stops where `resolve_master` stops so the field reads back
    // what the limiter is actually doing.
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::limit), 0), 0.1f, 1e-6);
    CHECK_NEAR(master_value_from_byte(uint8_t(MasterField::limit), 127), 0.98f, 1e-6);
}

TEST(buses_the_default_bytes_give_the_documented_defaults) {
    // `ProjectSettings`'s fourteen bytes are the source of truth, and dsp/buses.hpp's float
    // defaults are what they are meant to mean. They have to agree, or a fresh project would
    // not sound like the one the header documents.
    const ProjectSettings defaults;
    SendSettings sends;
    MasterSettings master;
    sends_from_bytes(sends, defaults.sends, 60.0f / 130.0f);
    master_from_bytes(master, defaults.master);

    const SendSettings documented;
    const MasterSettings documented_master;
    CHECK_NEAR(sends.delay_feedback, documented.delay_feedback, 0.01);
    CHECK_NEAR(sends.delay_tone, documented.delay_tone, 0.01);
    CHECK(sends.delay_ping_pong == documented.delay_ping_pong);
    CHECK_NEAR(sends.delay_level, documented.delay_level, 0.01);
    CHECK_NEAR(sends.delay_to_reverb, documented.delay_to_reverb, 0.01);
    CHECK_NEAR(sends.reverb_decay_s, documented.reverb_decay_s, 0.05);
    CHECK_NEAR(sends.reverb_damping, documented.reverb_damping, 0.01);
    CHECK_NEAR(sends.reverb_high_pass_hz, documented.reverb_high_pass_hz, 5.0);
    CHECK_NEAR(sends.reverb_level, documented.reverb_level, 0.01);
    CHECK_NEAR(master.dj, documented_master.dj, 1e-6);
    CHECK_NEAR(master.compressor, documented_master.compressor, 0.01);
    CHECK_NEAR(master.limit, documented_master.limit, 0.01);
    CHECK_NEAR(master.level, documented_master.level, 0.01);

    // The delay's default is a DIVISION, so it is a time only at a tempo: dotted 1/8, which at
    // 130 BPM is 0.346 s -- near the 0.375 the struct documents and, unlike it, on the grid.
    CHECK_EQ(delay_division_index(defaults.sends[0]), 5);
    CHECK_NEAR(sends.delay_seconds, 0.75f * 60.0f / 130.0f, 1e-5);
}

TEST(buses_a_step_moves_a_byte_in_its_field_s_own_units) {
    // A knob: two counts per click, clamped at both ends.
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_feedback), 60, +4)), 64);
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_feedback), 60, -70)), 0);
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_feedback), 60, +120)), 127);
    CHECK_EQ(int(send_field_click(uint8_t(SendField::delay_feedback))), 2);

    // The delay's time: one DIVISION per unit, holding at both ends.
    const uint8_t at_4 = delay_division_byte(4);
    CHECK_EQ(delay_division_index(send_byte_step(uint8_t(SendField::delay_seconds), at_4, +1)), 5);
    CHECK_EQ(delay_division_index(send_byte_step(uint8_t(SendField::delay_seconds), at_4, -1)), 3);
    CHECK_EQ(delay_division_index(send_byte_step(uint8_t(SendField::delay_seconds), at_4, +99)),
             kDelayDivisions - 1);
    CHECK_EQ(delay_division_index(send_byte_step(uint8_t(SendField::delay_seconds), at_4, -99)), 0);
    CHECK_EQ(int(send_field_click(uint8_t(SendField::delay_seconds))), 1);

    // The switch: only the sign is read, and zero leaves it alone.
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_ping_pong), 0, +1)), 127);
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_ping_pong), 127, -1)), 0);
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::delay_ping_pong), 99, 0)), 99);

    // A field this build does not have is left where it was rather than written past the array.
    CHECK_EQ(int(send_byte_step(uint8_t(SendField::count), 40, +10)), 40);
    CHECK_EQ(int(master_byte_step(uint8_t(MasterField::count), 40, +10)), 40);
    CHECK_EQ(int(master_byte_step(uint8_t(MasterField::level), 40, +10)), 50);
}

TEST(buses_the_field_names_fit_the_screen) {
    // Three characters, which is what a MIXER slot and a notice have room for.
    for (uint8_t f = 0; f < uint8_t(SendField::count); f++) {
        const char *name = send_field_name(f);
        int length = 0;
        while (name[length] != 0) length++;
        CHECK(length >= 2 && length <= 3);
    }
    for (uint8_t f = 0; f < uint8_t(MasterField::count); f++) {
        const char *name = master_field_name(f);
        int length = 0;
        while (name[length] != 0) length++;
        CHECK(length >= 2 && length <= 3);
    }
    // And an index past the end says so rather than reading off the table.
    CHECK_EQ(send_field_name(uint8_t(SendField::count)), "---");
    CHECK_EQ(master_field_name(uint8_t(MasterField::count)), "---");
}

// --- gaps a mutation run found (docs/MUTATION.md) -------------------------------------------

TEST(buses_every_field_setter_stores_what_it_is_given_and_clamps_the_rest) {
    // sends_from_bytes on the default bytes lands on the defaults, so a setter that dropped its
    // value still passed: each field is set here to something that is NOT its default.
    struct Case {
        SendField field;
        float inside, low, high;   // a value in range, and the two ends of the range
    };
    const Case cases[] = {
        // Up to the LONG delay's 12 s; the classic delay clamps to its own 2 s as it resolves.
        {SendField::delay_seconds, 1.25f, 0.001f, Mixer::kMaxLongDelaySeconds},
        {SendField::delay_feedback, 0.7f, 0.0f, 0.95f},
        {SendField::delay_tone, 0.2f, 0.0f, 1.0f},
        {SendField::delay_level, 0.3f, 0.0f, 1.0f},
        {SendField::delay_to_reverb, 0.6f, 0.0f, 1.0f},
        {SendField::reverb_decay_s, 7.5f, 0.2f, 30.0f},
        {SendField::reverb_damping, 0.9f, 0.0f, 1.0f},
        {SendField::reverb_high_pass_hz, 650.0f, 20.0f, 2000.0f},
        {SendField::reverb_level, 0.15f, 0.0f, 1.0f},
        {SendField::delay_multiplier, 3.0f, 1.0f, 8.0f},
        {SendField::delay_wow, 0.3f, 0.0f, 1.0f},
        {SendField::delay_diffusion, 0.8f, 0.0f, 1.0f},
        {SendField::delay_low_cut_hz, 300.0f, 20.0f, 1000.0f},
        {SendField::reverb_size, 0.7f, HallReverb::kMinSize, HallReverb::kMaxSize},
        {SendField::reverb_mod, 0.9f, 0.0f, 1.0f},
        {SendField::reverb_shimmer, 0.25f, 0.0f, 1.0f},
    };
    for (const Case &c : cases) {
        SendSettings s;
        const uint8_t f = uint8_t(c.field);
        CHECK(send_field_set(s, f, c.inside));
        CHECK_NEAR(send_field_get(s, f), c.inside, 1e-6);
        CHECK(send_field_set(s, f, c.low - 5.0f));
        CHECK_NEAR(send_field_get(s, f), c.low, 1e-6);
        CHECK(send_field_set(s, f, c.high + 50.0f));
        CHECK_NEAR(send_field_get(s, f), c.high, 1e-6);
    }
    // The switch: on from exactly half, and it reports that it took the value.
    SendSettings s;
    CHECK(send_field_set(s, uint8_t(SendField::delay_ping_pong), 0.0f));
    CHECK(!s.delay_ping_pong);
    CHECK(send_field_set(s, uint8_t(SendField::delay_ping_pong), 0.5f));
    CHECK(s.delay_ping_pong);
    CHECK(!send_field_set(s, uint8_t(SendField::count), 0.5f));
    CHECK_EQ(int(send_field_click(uint8_t(SendField::delay_ping_pong))), 1);

    MasterSettings m;
    CHECK(master_field_set(m, uint8_t(MasterField::dj), -0.4f));
    CHECK_NEAR(m.dj, -0.4f, 1e-6);
    CHECK(master_field_set(m, uint8_t(MasterField::dj), -3.0f));
    CHECK_NEAR(m.dj, -1.0f, 1e-6);
    CHECK(master_field_set(m, uint8_t(MasterField::compressor), 0.65f));
    CHECK_NEAR(m.compressor, 0.65f, 1e-6);
    CHECK(master_field_set(m, uint8_t(MasterField::limit), 0.02f));
    CHECK_NEAR(m.limit, 0.1f, 1e-6);
    CHECK(master_field_set(m, uint8_t(MasterField::level), 0.45f));
    CHECK_NEAR(m.level, 0.45f, 1e-6);
    CHECK(!master_field_set(m, uint8_t(MasterField::count), 0.5f));
}

TEST(buses_bytes_reach_every_field) {
    // The same gap from the file's side: bytes that are not the defaults must arrive in every
    // field, not only in the ones whose default happens to differ.
    uint8_t bytes[kSendFields];
    for (int f = 0; f < kSendFields; f++) bytes[f] = 100;
    SendSettings s;
    sends_from_bytes(s, bytes, 0.5f);
    for (uint8_t f = 0; f < uint8_t(SendField::count); f++) {
        CHECK_NEAR(send_field_get(s, f), send_value_from_byte(f, 100, 0.5f), 1e-5);
    }
    uint8_t master_bytes[kMasterFields] = {20, 90, 30, 70};
    MasterSettings m;
    master_from_bytes(m, master_bytes);
    for (uint8_t f = 0; f < uint8_t(MasterField::count); f++) {
        CHECK_NEAR(master_field_get(m, f), master_value_from_byte(f, master_bytes[f]), 1e-6);
    }
}

TEST(buses_a_division_out_of_range_is_stored_as_the_end_division_s_own_byte) {
    // The byte itself, not only the division it reads back as: a byte past 127 is clamped by
    // the reader, so a writer that let index 10 through still read back as division 9.
    CHECK_EQ(int(delay_division_byte(0)), 6);
    CHECK_EQ(int(delay_division_byte(9)), 121);
    CHECK_EQ(int(delay_division_byte(-1)), 6);
    CHECK_EQ(int(delay_division_byte(10)), 121);
    CHECK_EQ(int(delay_division_byte(99)), 121);
}

TEST(mixer_a_fresh_mixer_already_runs_the_default_settings) {
    // init() resolves the defaults itself, so a mixer that is handed exactly the defaults (the
    // memo sees nothing new) still has a delay and an output level, not zeros.
    static Mixer mixer;
    mixer.init(kRate);
    const SendSettings sends;
    const MasterSettings master;
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    ChainMix mix;
    float mono[kFrames], out[2 * kFrames];
    fill_dc(mono, kFrames, 0.5f);
    for (int b = 0; b < 4; b++) mixer_block(mixer, sends, master, p, mix, mono, out);
    CHECK(peak_of(out, 2 * kFrames) > 0.05f);       // the dry signal, at the output level
    float echo = 0.0f;
    const int blocks = int(0.6f * kRate) / kFrames;
    for (int b = 1; b < blocks; b++) {
        const float peak = tail_block(mixer, sends, master, p, false, 0.0f);
        echo = peak > echo ? peak : echo;
    }
    CHECK(echo > 0.05f);
}

namespace {

int blocks_running(Mixer &mixer, const SendSettings &sends, const TrackParams &p, bool delay) {
    const MasterSettings master = transparent_master();
    tail_block(mixer, sends, master, p, true, 0.5f);
    int blocks = 1;
    while (delay ? mixer.delay_running() : mixer.reverb_running()) {
        tail_block(mixer, sends, master, p, false, 0.0f);
        blocks++;
        if (blocks > 100000) break;
    }
    return blocks;
}

}  // namespace

TEST(mixer_each_send_runs_exactly_as_long_as_its_tail_takes_to_fall_60_db) {
    // The tail gate is what stops a send costing CPU after the last hit, and what stops it
    // freezing an echo that is still audible. Pinned to the block: at 48 kHz in 64-frame blocks
    // there are 750 blocks a second.
    //
    // Delay: 0.2 s at feedback 0.5 is 9.97 repeats to -60 dB, so (0.2 * 10.97 + 0.05) s =
    // 2.243 s = 1682.4 blocks, plus one: 1683, the first counting the block that fed it.
    static Mixer mixer;
    mixer.init(kRate);
    SendSettings sends = silent_sends();
    sends.delay_seconds = 0.2f;
    sends.delay_feedback = 0.5f;
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    CHECK_EQ(blocks_running(mixer, sends, p, true), 1683);

    // Reverb: its decay is the RT60, plus 20% and 0.2 s for the pre-delay and the diffusion:
    // 0.4321 s gives 0.71852 s = 538.9 blocks, plus one: 539.
    static Mixer reverb;
    reverb.init(kRate);
    SendSettings wet = silent_sends();
    wet.reverb_decay_s = 0.4321f;
    TrackParams q = neutral_params();
    q.set(kSnb, 127);
    CHECK_EQ(blocks_running(reverb, wet, q, false), 539);
}

TEST(mixer_the_output_level_scales_and_ramps_in_both_directions) {
    // Level 0.5 halves a block, and a move from 0.5 back to 1 ramps up within the next block
    // rather than staying at 0.5 (the ramp's skip test is only for unity at both ends).
    static Mixer mixer;
    mixer.init(kRate);
    const SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    ChainMix mix;
    float mono[kFrames], out[2 * kFrames];
    fill_dc(mono, kFrames, 0.4f);

    mixer_block(mixer, sends, master, p, mix, mono, out);
    const float unity = out[2 * (kFrames - 1)];
    CHECK(unity > 0.1f);

    master.level = 0.5f;
    mixer_block(mixer, sends, master, p, mix, mono, out);   // the ramp down
    mixer_block(mixer, sends, master, p, mix, mono, out);
    CHECK_NEAR(out[0], 0.5f * unity, 1e-4);
    CHECK_NEAR(out[2 * (kFrames - 1)], 0.5f * unity, 1e-4);

    master.level = 1.0f;
    mixer_block(mixer, sends, master, p, mix, mono, out);   // the ramp up
    CHECK(out[2 * (kFrames - 1)] > 0.95f * unity);
    CHECK(out[0] < 0.6f * unity);
    mixer_block(mixer, sends, master, p, mix, mono, out);
    CHECK_NEAR(out[0], unity, 1e-5);
}

TEST(master_dj_filter_turns_from_high_pass_to_low_pass) {
    // The filter's response is chosen by the sign each time the knob moves, so going from the
    // high-pass side straight to the low-pass side must give a low-pass, not a high-pass at a
    // low-pass cutoff.
    static Mixer mixer;
    mixer.init(kRate);
    const SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    ChainMix mix;
    float mono[kFrames], out[2 * kFrames];
    master.dj = 1.0f;
    for (int b = 0; b < 8; b++) {
        fill_dc(mono, kFrames, 0.5f);
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    master.dj = -1.0f;
    for (int b = 0; b < 48; b++) {
        fill_dc(mono, kFrames, 0.5f);
        mixer_block(mixer, sends, master, p, mix, mono, out);
    }
    CHECK(peak_of(out, 2 * kFrames) > 0.2f);   // DC passes a low-pass
}

TEST(mixer_a_one_frame_block_is_cleared_mixed_and_mastered) {
    // A block of one frame is still a block: the bus is cleared first, a track is mixed into
    // it, and the master level applies.
    static Mixer mixer;
    mixer.init(kRate);
    const SendSettings sends = silent_sends();
    MasterSettings master = transparent_master();
    TrackParams p = neutral_params();
    ChainMix mix;
    float mono[kFrames], out[2 * kFrames];
    fill_dc(mono, kFrames, 0.4f);
    for (int b = 0; b < 4; b++) mixer_block(mixer, sends, master, p, mix, mono, out);
    const float unity = out[2 * (kFrames - 1)];
    CHECK(unity > 0.1f);

    // Nothing rendered: the frame is silent, not what the bus held last block.
    mixer.prepare(sends, master);
    mixer.begin_block(1);
    mixer.finish_block(out, 1);
    CHECK_NEAR(out[0], 0.0f, 1e-9);

    // One track, at level 0.5 once the ramp has run.
    master.level = 0.5f;
    for (int b = 0; b < 3; b++) {
        mixer.prepare(sends, master);
        mixer.chain(0).prepare(p, mix);
        mixer.begin_block(1);
        float *one = mixer.scratch();
        one[0] = 0.4f;
        mixer.add_track(0, one);
        mixer.finish_block(out, 1);
    }
    CHECK_NEAR(out[0], 0.5f * unity, 1e-4);
}

TEST(duck_init_sets_the_default_shape) {
    // init() gives the duck its documented 4 ms attack without a set(): 192 frames to full.
    Duck duck;
    duck.init(kRate);
    float curve[kFrames];
    duck.trigger(0);
    CHECK(duck.render(curve, kFrames));
    CHECK_NEAR(curve[kFrames - 1], float(kFrames) / 192.0f, 1e-3);
}

TEST(duck_reset_drops_the_envelope_and_a_pending_trigger) {
    Duck duck;
    duck.init(kRate);
    duck.set(0.004f, 0.05f, 0.14f);
    float curve[kFrames];
    duck.trigger(0);
    CHECK(duck.render(curve, kFrames));
    CHECK(curve[kFrames - 1] > 0.2f);

    // Mid-attack: reset is idle at once, with nothing carried.
    duck.reset();
    CHECK(!duck.render(curve, kFrames));

    // A trigger aimed past this block is dropped by a reset too.
    duck.trigger(uint32_t(kFrames + 10));
    duck.reset();
    CHECK(!duck.render(curve, kFrames));
    CHECK(!duck.render(curve, kFrames));

    // And the next attack starts from zero, not from where the last one was.
    duck.trigger(0);
    duck.render(curve, kFrames);
    CHECK_NEAR(curve[0], 1.0f / 192.0f, 1e-4);
}

TEST(chain_clear_state_forgets_the_filter_and_reset_ramps_up_from_silence) {
    // A resonant 24 dB low-pass rings after a loud block. clear_state() (the engine's, when a
    // track's machine changes) leaves nothing ringing into the next block.
    TrackParams p = neutral_params();
    p.set(kMod, kModLp24);
    p.set(kCut, 40);
    p.set(kRes, 120);
    ChainMix mix;
    InsertChain chain;
    chain.init(kRate);
    Buses buses;
    float mono[kFrames];
    for (int b = 0; b < 4; b++) {
        fill_nyquist(mono, kFrames, 0, 0.0f);
        fill_dc(mono, kFrames, b == 3 ? 0.9f : 0.0f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
    }
    CHECK(peak_of(buses.l, kFrames) > 0.0f);
    chain.clear_state();
    fill_dc(mono, kFrames, 0.0f);
    buses.clear();
    chain.process(mono, kFrames, buses.out());
    CHECK_EQ(peak_of(buses.l, kFrames), 0.0f);
    CHECK_EQ(peak_of(buses.r, kFrames), 0.0f);

    // The lo-fi's hold: after clear_state() the first sample is taken afresh, not a held one.
    TrackParams lofi = neutral_params();
    lofi.set(kLof, 127);
    InsertChain crush;
    crush.init(kRate);
    crush.prepare(lofi, mix);
    fill_dc(mono, kFrames, 0.5f);
    buses.clear();
    crush.process(mono, kFrames, buses.out());
    crush.clear_state();
    fill_dc(mono, kFrames, -0.5f);
    buses.clear();
    crush.process(mono, kFrames, buses.out());
    CHECK(buses.l[kFrames - 1] < 0.0f);
    CHECK(buses.l[1] <= 0.0f);

    // reset() puts both gains back to zero, so the next block fades in on both sides.
    InsertChain fade;
    fade.init(kRate);
    fade.prepare(neutral_params(), mix);
    fill_dc(mono, kFrames, 0.5f);
    for (int b = 0; b < 2; b++) {
        buses.clear();
        fade.process(mono, kFrames, buses.out());
    }
    fade.reset();
    fade.prepare(neutral_params(), mix);
    fill_dc(mono, kFrames, 0.5f);
    buses.clear();
    fade.process(mono, kFrames, buses.out());
    CHECK(absolute(buses.l[0]) < 0.02f);
    CHECK(absolute(buses.r[0]) < 0.02f);
    CHECK(buses.r[kFrames - 1] > 0.3f);
}

TEST(chain_pan_between_centre_and_hard_right_is_both_channels) {
    // 96 is half way to the right: constant power at an eighth of a turn plus a sixteenth.
    TrackParams p = neutral_params();
    p.set(kPan, 96);
    ChainMix mix;
    Buses out;
    run_chain(p, mix, Signal::dc, 0.5f, 2, out);
    const float turns = 0.125f * (1.0f + 32.0f / 63.0f);
    CHECK_NEAR(out.l[kFrames - 1], 0.5f * ed::cos_turns(turns), 1e-4);
    CHECK_NEAR(out.r[kFrames - 1], 0.5f * ed::sin_turns(turns), 1e-4);
}

TEST(chain_a_track_faded_to_zero_still_ramps_down_on_one_side) {
    // A hard-panned track has one gain at zero already; turning its level to 0 must still run
    // the block that fades the other side out, rather than calling the track silent and leaving
    // that gain where it was.
    for (int side = 0; side < 2; side++) {
        TrackParams p = neutral_params();
        p.set(kPan, side == 0 ? kPanLeft : kPanRight);
        ChainMix mix;
        InsertChain chain;
        chain.init(kRate);
        Buses buses;
        float mono[kFrames];
        for (int b = 0; b < 2; b++) {
            fill_dc(mono, kFrames, 0.5f);
            buses.clear();
            chain.prepare(p, mix);
            chain.process(mono, kFrames, buses.out());
        }
        mix.level = 0.0f;
        fill_dc(mono, kFrames, 0.5f);
        buses.clear();
        chain.prepare(p, mix);
        chain.process(mono, kFrames, buses.out());
        const float *bus = side == 0 ? buses.l : buses.r;
        CHECK(bus[0] > 0.4f);
        CHECK(bus[kFrames - 1] < 0.02f);
        CHECK(chain.silent());
    }
}

TEST(chain_a_send_with_no_bus_attached_is_skipped) {
    // Both sends up, but the caller passes no send buses: the dry mix still arrives, and nothing
    // is written through a null pointer.
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    p.set(kSnb, 127);
    ChainMix mix;
    InsertChain chain;
    chain.init(kRate);
    Buses buses;
    ChainOut out = buses.out();
    out.send_a = nullptr;
    out.send_b = nullptr;
    float mono[kFrames];
    fill_dc(mono, kFrames, 0.5f);
    chain.prepare(p, mix);
    chain.process(mono, kFrames, out);
    CHECK(peak_of(buses.l, kFrames) > 0.1f);
}

TEST(chain_a_one_frame_block_is_processed) {
    TrackParams p = neutral_params();
    p.set(kSna, 127);
    ChainMix mix;
    InsertChain chain;
    chain.init(kRate);
    Buses buses;
    float mono[kFrames];
    fill_dc(mono, kFrames, 0.5f);
    chain.prepare(p, mix);
    chain.process(mono, kFrames, buses.out());
    buses.clear();
    mono[0] = 0.5f;
    chain.process(mono, 1, buses.out());
    CHECK_NEAR(buses.l[0], 0.5f * 0.7071f, 0.002);
    CHECK(buses.a[0] > 0.1f);
    CHECK_EQ(buses.l[1], 0.0f);
}

// --- TON: the one knob a VA or WAVE track's chain has (D8) ----------------------------------

TEST(chain_sat_drives_a_synth_track) {
    // SAT (slot 6) is the chain's drive on a track with a voice filter (D8): 0 is a true bypass,
    // and up it bends a sine into harmonics, as DRV does on every other track, but gives most of
    // the gain back (kSatMakeup), so the track keeps about its level. Slot 4, which is DRV
    // elsewhere, is FDE there and never drives.
    TrackParams p = neutral_params();
    p.set(4, 127);
    p.set(5, kToneFlat);
    p.set(6, 0);
    ChainMix mix;
    Buses off, sat, plain;
    run_chain(p, mix, Signal::sine, 0.2f, 4, off, nullptr, true);
    run_chain(neutral_params(), mix, Signal::sine, 0.2f, 4, plain);
    CHECK_NEAR(peak_of(off.l, kFrames), peak_of(plain.l, kFrames), 1e-6f);
    p.set(6, 100);
    run_chain(p, mix, Signal::sine, 0.2f, 4, sat, nullptr, true);
    // What is not the sine: the residual after the best-fitting copy of the clean signal. The
    // first block is left out, where the DC blocker settles.
    const int from = kFrames / 4;
    float cross = 0.0f, clean = 0.0f, total = 0.0f;
    for (int i = from; i < kFrames; i++) {
        cross += sat.l[i] * off.l[i];
        clean += off.l[i] * off.l[i];
        total += sat.l[i] * sat.l[i];
    }
    const float fit = cross / clean;
    float residual = 0.0f;
    for (int i = from; i < kFrames; i++) {
        const float r = sat.l[i] - fit * off.l[i];
        residual += r * r;
    }
    std::printf("    SAT 100: residual %.1f dB, level %.1f dB\n", 10.0 * __builtin_log10(double(residual / total)),
                10.0 * __builtin_log10(double(total / clean)));
    CHECK(residual > 0.01f * total);                 // harmonics: more than -20 dB of them
    // And within about 4 dB of the level: this sine is hot (-14 dB), deep in the clip, where the
    // biased curve's lower positive side costs a dB or two; a synth at its usual -25 dB into the
    // chain keeps its level within half a dB.
    CHECK(total > 0.4f * clean && total < 2.5f * clean);
}

TEST(chain_ton_is_flat_at_64_a_low_pass_below_and_a_high_pass_above) {
    // On a synth track the chain's filter is slot 5 alone. The insert's own bytes are set to
    // things that would be loud if read -- drive up, a closed band-pass -- to show they are not.
    // Slot 6 is SAT there, the chain's drive, and 0 is off (chain_sat_drives_a_synth_track).
    TrackParams p = neutral_params();
    p.set(4, 127);              // DRV, ignored: FDE, the machine's
    p.set(6, 0);                // SAT off
    p.set(7, kModBp24);         // MOD, ignored: ACC on the monos, the machine's
    p.set(5, kToneFlat);

    InsertChain chain;
    chain.init(kRate);
    ChainMix mix;
    chain.prepare(p, mix, true);
    CHECK(chain.mode() == FilterMode::off);           // flat costs nothing

    // Flat passes both ends untouched, as the plain chain with everything off does.
    Buses flat, plain;
    run_chain(p, mix, Signal::nyquist, 0.5f, 4, flat, nullptr, true);
    run_chain(neutral_params(), mix, Signal::nyquist, 0.5f, 4, plain);
    CHECK_NEAR(peak_of(flat.l, kFrames), peak_of(plain.l, kFrames), 1e-6f);

    // Below 64 a low-pass: 0 is 250 Hz, which takes Nyquist out.
    p.set(5, 0);
    chain.prepare(p, mix, true);
    CHECK(chain.mode() == FilterMode::lp12);
    CHECK_NEAR(chain.cutoff_hz(), 250.0f, 1.0f);
    Buses dark;
    run_chain(p, mix, Signal::nyquist, 0.5f, 4, dark, nullptr, true);
    CHECK(peak_of(dark.l, kFrames) < 0.05f * peak_of(plain.l, kFrames));

    // Above 64 a high-pass: 127 is 1.5 kHz, which takes DC out.
    p.set(5, 127);
    chain.prepare(p, mix, true);
    CHECK(chain.mode() == FilterMode::hp12);
    CHECK_NEAR(chain.cutoff_hz(), 1500.0f, 2.0f);
    Buses thin;
    run_chain(p, mix, Signal::dc, 0.5f, 20, thin, nullptr, true);
    CHECK(peak_of(thin.l, kFrames) < 0.01f);

    // Monotonic either side: one count further is further.
    p.set(5, 40);
    chain.prepare(p, mix, true);
    const float lp40 = chain.cutoff_hz();
    p.set(5, 41);
    chain.prepare(p, mix, true);
    CHECK(chain.cutoff_hz() > lp40);
    p.set(5, 63);
    chain.prepare(p, mix, true);
    CHECK(chain.cutoff_hz() < 18000.0f && chain.cutoff_hz() > 16000.0f);

    // And the old CUT a migrated kit kept is the same cutoff, within a count: TON 42 for CUT 100.
    TrackParams old = neutral_params();
    old.set(kMod, kModLp12);
    old.set(kCut, 100);
    chain.prepare(old, mix);
    const float before = chain.cutoff_hz();
    p.set(5, kit_tone_from_insert(100, kModLp12));
    chain.prepare(p, mix, true);
    const float ratio = chain.cutoff_hz() / before;
    CHECK(ratio > 0.93f && ratio < 1.07f);
}
