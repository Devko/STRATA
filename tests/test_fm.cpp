// The FM machine's voice (dsp/fm.cpp) and its operator loop (dsp/fmloops.ti.c).
#include "check.hpp"

#include "fm.hpp"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace strata;

namespace {

constexpr float kRate = 48000.0f;

TrackParams fm_params() {
    TrackParams p{};
    p.set(0, 0);      // ALG 1
    p.set(1, 16);     // RAT 1
    p.set(2, 0);      // IDX 0
    p.set(3, 0);      // FBK 0
    p.set(8, 80);     // DEC
    p.set(9, 0);      // IEN 0: a static index
    p.set(10, 0);     // VEL 0
    p.set(11, 127);   // LVL
    return p;
}

// Renders `frames` of one voice at `note`, in control slices as a machine would.
void render(FmVoice &v, const FmSettings &s, float *out, int frames) {
    float env[FmVoice::kControl];
    for (int i = 0; i < frames; i += FmVoice::kControl) {
        const int n = frames - i < FmVoice::kControl ? frames - i : FmVoice::kControl;
        v.run(s, out + i, n, env);
    }
}

double harmonic(const float *x, int n, double hz) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < n; i++) {
        const double w = 2.0 * M_PI * hz * i / kRate;
        re += x[i] * std::cos(w);
        im += x[i] * std::sin(w);
    }
    return 2.0 * std::sqrt(re * re + im * im) / n;
}

}  // namespace

TEST(fm_knob_zones_cover_the_byte) {
    CHECK_EQ(fm_algorithm(0), 0);
    CHECK_EQ(fm_algorithm(127), kFmAlgorithms - 1);
    for (int v = 1; v < 128; v++) CHECK(fm_algorithm(uint8_t(v)) - fm_algorithm(uint8_t(v - 1)) <= 1);
    CHECK(fm_ratio(0) == 0.5f);
    CHECK(fm_ratio(127) == 14.0f);
    CHECK(fm_fine(64) == 0.0f);
    CHECK(fm_carrier_ratio(0) == 1.0f);
    CHECK(fm_detune_cents(0) == 0.0f);
    CHECK(fm_detune_cents(127) > 24.0f);
}

TEST(fm_with_no_index_is_a_sine_at_the_note) {
    TrackParams p = fm_params();
    p.set(kAsrFirst + 1, 127);   // SUS: a steady level, so the decay does not smear the spectrum
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(69.0f, 1.0f);
    v.gate_on();
    static float out[4800];
    render(v, s, out, 4800);
    const float *tail = out + 2400;   // past the attack
    const double fund = harmonic(tail, 2400, 440.0);
    CHECK(fund > 0.2);
    CHECK(harmonic(tail, 2400, 880.0) < fund * 1e-3);
    CHECK(harmonic(tail, 2400, 1320.0) < fund * 1e-3);
}

TEST(fm_index_brings_in_the_sidebands) {
    TrackParams p = fm_params();
    p.set(2, 70);   // IDX
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(57.0f, 1.0f);   // 220 Hz, modulator at 1:1
    v.gate_on();
    static float out[4800];
    render(v, s, out, 4800);
    const float *tail = out + 2400;
    const double fund = harmonic(tail, 2400, 220.0);
    CHECK(harmonic(tail, 2400, 440.0) > fund * 0.1);
    CHECK(harmonic(tail, 2400, 660.0) > fund * 0.02);
}

TEST(fm_index_envelope_mellows_the_note_as_it_rings) {
    TrackParams p = fm_params();
    p.set(2, 90);
    p.set(9, 127);   // IEN: the whole index follows its envelope
    p.set(8, 110);   // a long amplitude decay, so the level barely moves meanwhile
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(57.0f, 1.0f);
    v.gate_on();
    static float out[48000];
    render(v, s, out, 48000);
    auto brightness = [&](int at) {
        const double f = harmonic(out + at, 2400, 220.0);
        return harmonic(out + at, 2400, 660.0) / (f > 1e-9 ? f : 1e-9);
    };
    CHECK(brightness(1200) > 4.0 * brightness(40000));
}

TEST(fm_two_pair_algorithm_detunes_the_second_pair) {
    TrackParams p = fm_params();
    p.set(0, 4 * 16);   // ALG 5
    const FmSettings s0 = FmSettings::make(p, kRate, 1.0f / kRate);
    CHECK(s0.ratio[2] == s0.ratio[0]);
    constexpr int det = kAsrFirst + kAsrParams;   // the OSC page's first byte, DET
    if constexpr (det < kTrackParams) {
        p.v[det] = 127;
        const FmSettings s1 = FmSettings::make(p, kRate, 1.0f / kRate);
        CHECK(s1.ratio[2] > s1.ratio[0] * 1.01f);
        CHECK(s1.ratio[3] > s1.ratio[1] * 1.01f);
    }
}

TEST(fm_one_shot_note_ends_and_frees_the_voice) {
    TrackParams p = fm_params();
    p.set(8, 20);   // short
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(60.0f, 1.0f);
    v.gate_on();
    CHECK(v.sounding());
    static float out[48000];
    render(v, s, out, 48000);
    CHECK(!v.sounding());
}

TEST(fm_choke_fades_to_silence_in_its_frames) {
    const TrackParams p = fm_params();
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(60.0f, 1.0f);
    v.gate_on();
    static float out[2048];
    render(v, s, out, 1024);
    v.choke();
    CHECK(v.choking());
    render(v, s, out + 1024, 1024);
    CHECK(!v.sounding());
    for (int i = 1024 + FmVoice::kChokeFrames; i < 2048; i++) CHECK(out[i] == 0.0f);
    // and the fade is a fade: no sample jumps by more than the note's own slope allows
    for (int i = 1025; i < 1024 + FmVoice::kChokeFrames; i++) CHECK(std::fabs(out[i] - out[i - 1]) < 0.1f);
}

// The choke, sample by sample against the same voice unchoked: a straight line from full level
// to nothing over kChokeFrames. A choke on a silent voice is nothing, a second one does not
// restart the fade, and a new note on a choking voice cancels it.
TEST(fm_choke_is_a_straight_fade_and_a_new_note_cancels_it) {
    TrackParams p = fm_params();
    p.set(2, 60);                                       // some index: not a pure sine
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    static FmVoice a, b;
    static float oa[2048], ob[2048];
    FmVoice *both[2] = {&a, &b};
    for (FmVoice *v : both) {
        v->reset();
        v->set_note(57.0f, 1.0f);
        v->gate_on();
    }
    for (float &x : oa) x = 0.0f;
    for (float &x : ob) x = 0.0f;
    render(a, s, oa, 1024);
    render(b, s, ob, 1024);
    a.choke();
    render(a, s, oa + 1024, 32);
    a.choke();                                          // again, halfway: no restart
    render(a, s, oa + 1056, 64);
    render(b, s, ob + 1024, 96);
    int wrong = 0;
    for (int k = 0; k < 96; k++) {
        const float gain = k < FmVoice::kChokeFrames ? 1.0f - float(k) / FmVoice::kChokeFrames : 0.0f;
        wrong += std::fabs(oa[1024 + k] - ob[1024 + k] * gain) > 1e-6f ? 1 : 0;
    }
    CHECK_EQ(wrong, 0);
    CHECK(!a.choking());

    FmVoice quiet;
    quiet.reset();
    quiet.choke();
    CHECK(!quiet.choking());

    // b chokes, and halfway through takes a new note: it plays on at full level.
    b.choke();
    render(b, s, ob, 32);
    b.set_note(60.0f, 1.0f);
    b.gate_on();
    CHECK(!b.choking());
    for (float &x : ob) x = 0.0f;
    render(b, s, ob, 1024);
    CHECK(b.sounding());
    float peak = 0.0f;
    for (int i = 512; i < 1024; i++) peak = std::fabs(ob[i]) > peak ? std::fabs(ob[i]) : peak;
    CHECK(peak > 0.05f);
    // And a later choke fades from full level again, not from where the cancelled one stopped:
    // against a copy of b left unchoked.
    static FmVoice twin;
    twin = b;
    static float ot[64];
    for (float &x : ob) x = 0.0f;
    for (float &x : ot) x = 0.0f;
    b.choke();
    render(b, s, ob, 64);
    render(twin, s, ot, 64);
    wrong = 0;
    for (int k = 0; k < 64; k++) {
        const float gain = 1.0f - float(k) / FmVoice::kChokeFrames;
        wrong += std::fabs(ob[k] - ot[k] * gain) > 1e-6f ? 1 : 0;
    }
    CHECK_EQ(wrong, 0);
}

// A voice that has rung out and takes a high note sounds exactly as a fresh voice does: the band
// cap is cached per note, so a new note must recompute it rather than keep the last note's.
TEST(fm_a_reused_voice_caps_its_new_note_as_a_fresh_one_does) {
    TrackParams p = fm_params();
    p.set(2, 127);                                      // full index: the cap binds up high
    p.set(8, 0);                                        // the shortest DEC: rings out quickly
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    static FmVoice used, fresh;
    static float ou[4096], of[4096];
    used.reset();
    used.set_note(36.0f, 1.0f);
    used.gate_on();
    render(used, s, ou, 4096);
    CHECK(!used.sounding());
    fresh.reset();
    for (FmVoice *v : {&used, &fresh}) {
        v->set_note(108.0f, 1.0f);
        v->gate_on();
    }
    for (float &x : ou) x = 0.0f;
    for (float &x : of) x = 0.0f;
    render(used, s, ou, 1024);
    render(fresh, s, of, 1024);
    int wrong = 0;
    for (int i = 0; i < 1024; i++) wrong += ou[i] == of[i] ? 0 : 1;
    CHECK_EQ(wrong, 0);
    CHECK(used.last_index(2) < 0.5f * 2.0f);            // and the cap did bind
}

TEST(fm_high_notes_at_full_index_stay_bounded) {
    TrackParams p = fm_params();
    p.set(1, 127);   // RAT 14
    p.set(2, 127);
    p.set(3, 127);
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(108.0f, 1.0f);
    v.gate_on();
    static float out[4800];
    render(v, s, out, 4800);
    for (float x : out) CHECK(std::isfinite(x) && std::fabs(x) <= 0.51f);
    CHECK(v.last_index(2) <= 0.01f);   // capped: a 14:1 modulator on C8 is far past Nyquist
}

// --- the band limit for the whole chain (fm_index_cap) --------------------------------------

TEST(fm_index_cap_leaves_low_notes_and_additive_alone) {
    const float low[4] = {65.4f / kRate, 65.4f / kRate, 65.4f / kRate, 65.4f / kRate};
    // A pair (ALG 5) at IDX 127 on C2 is far inside the band: no cap. (The four-deep stack is
    // not: its bands multiply, so even C2 is capped a little.)
    CHECK(fm_index_cap(4, low, 0.0f, 1.0f) == 2.0f);
    CHECK(fm_index_cap(0, low, 0.0f, 1.0f) < 2.0f);
    // ALG 8 has no links, so no index can fold anything.
    const float high[4] = {0.2f, 0.2f, 0.2f, 0.2f};
    CHECK(fm_index_cap(7, high, 0.0f, 1.0f) == 2.0f);
    // A carrier already past the limit takes no index at all.
    const float past[4] = {1.2f, 0.01f, 0.01f, 0.01f};
    CHECK(fm_index_cap(0, past, 0.0f, 1.0f) == 0.0f);
}

TEST(fm_index_cap_sees_the_stack_a_pair_cap_misses) {
    // Middle C, every ratio 1. A pair (ALG 5) may take more index than the four-deep stack
    // (ALG 1), whose bands multiply; the old cap treated both as a pair.
    const float f = 261.63f / kRate;
    const float c4[4] = {f, f, f, f};
    const float stack = fm_index_cap(0, c4, 0.0f, 1.0f);
    const float pair = fm_index_cap(4, c4, 0.0f, 1.0f);
    CHECK(stack < pair);
    CHECK(stack > 0.1f);   // still a bright FM, not a sine
    // And it falls with the note.
    const float c5[4] = {2 * f, 2 * f, 2 * f, 2 * f};
    CHECK(fm_index_cap(0, c5, 0.0f, 1.0f) < stack);
    // Feedback widens op 4, so it lowers the cap of a stack it feeds.
    CHECK(fm_index_cap(0, c4, 0.2f, 1.0f) < stack);
}

namespace {

// The eight algorithms as the manual draws them, written out again here: which operator
// modulates which (from > to), and which are carriers.
struct Links {
    bool m12, m13, m14, m23, m24, m34;
    bool c2, c3, c4;            // operator 1 is always a carrier
};
constexpr Links kDrawn[8] = {
    {true, false, false, true, false, true, false, false, false},     // 1: 4 > 3 > 2 > 1
    {true, false, false, true, true, false, false, false, false},     // 2: (3 + 4) > 2 > 1
    {true, false, true, true, false, false, false, false, false},     // 3: 3 > 2 > 1, 4 > 1
    {true, true, false, false, false, true, false, false, false},     // 4: 4 > 3 > 1, 2 > 1
    {true, false, false, false, false, true, false, true, false},     // 5: 2 > 1, 4 > 3
    {false, false, true, false, true, true, true, true, false},       // 6: 4 > 1, 2, 3
    {false, false, false, false, false, true, true, true, false},     // 7: 4 > 3; 1, 2 plain
    {false, false, false, false, false, false, true, true, true},     // 8: four sines
};

// Carson's band of the highest carrier at index `turns`, with op 4's feedback.
double drawn_band(const Links &a, const float f[4], float feedback, double turns) {
    const double fb = 6.2831853 * feedback;
    const double b4 = f[3] * (1.0 + fb + (fb < 1.0 ? fb : 1.0));
    const double rad = 6.2831853 * turns;
    const double q = rad + (rad < 1.0 ? rad : 1.0);
    const double b3 = f[2] + (a.m34 ? q * b4 : 0.0);
    const double b2 = f[1] + (a.m23 ? q * b3 : 0.0) + (a.m24 ? q * b4 : 0.0);
    const double b1 = f[0] + (a.m12 ? q * b2 : 0.0) + (a.m13 ? q * b3 : 0.0) + (a.m14 ? q * b4 : 0.0);
    double top = b1;
    if (a.c2 && b2 > top) top = b2;
    if (a.c3 && b3 > top) top = b3;
    if (a.c4 && b4 > top) top = b4;
    return top;
}

}  // namespace

// The cap is the largest index (to the bisection's 2/65536) whose band stays under the limit,
// for every algorithm, over a grid of operator frequencies and feedbacks; no index at all
// when a modulator would be past 0.45 of the rate; the full 2 when even that fits.
TEST(fm_index_cap_is_the_largest_index_under_the_limit_for_every_algorithm) {
    const float freqs[] = {0.0004f, 0.003f, 0.011f, 0.04f, 0.13f, 0.3f, 0.449f, 0.45f, 0.6f};
    const float feedbacks[] = {0.0f, 0.1f, 0.4f};
    const double step = 2.0 / 65536.0;
    int wrong = 0, capped = 0, refused = 0;
    for (int alg = 0; alg < 8; alg++) {
        const Links &a = kDrawn[alg];
        for (int i = 0; i < 9; i++) {
            for (int j = 0; j < 9; j++) {
                for (int k = 0; k < 9; k++) {
                    for (float fb : feedbacks) {
                        const float f[4] = {freqs[(i + k) % 9] * 0.5f, freqs[i], freqs[j], freqs[k]};
                        const float cap = fm_index_cap(alg, f, fb, 1.0f);
                        const bool mod2 = a.m12, mod3 = a.m13 || a.m23, mod4 = a.m14 || a.m24 || a.m34;
                        if ((mod2 && f[1] >= 0.45f) || (mod3 && f[2] >= 0.45f) ||
                            (mod4 && f[3] >= 0.45f)) {
                            wrong += cap == 0.0f ? 0 : 1;
                            refused++;
                        } else if (drawn_band(a, f, fb, 2.0) <= 1.0) {
                            wrong += cap == 2.0f ? 0 : 1;
                        } else if (drawn_band(a, f, fb, 0.0) >= 1.0) {
                            wrong += cap == 0.0f ? 0 : 1;
                        } else {
                            capped++;
                            const bool fits = drawn_band(a, f, fb, cap) <= 1.0 + 1e-6;
                            const bool most = drawn_band(a, f, fb, cap + 2.0 * step) > 1.0 - 1e-6;
                            if (!(fits && most)) {
                                if (wrong == 0) {
                                    std::printf("    alg %d f %g %g %g %g fb %g: cap %g\n", alg + 1,
                                                double(f[0]), double(f[1]), double(f[2]),
                                                double(f[3]), double(fb), double(cap));
                                }
                                wrong++;
                            }
                        }
                    }
                }
            }
        }
        // Out of range: a negative algorithm is the first, and the count wraps.
        const float f[4] = {0.01f, 0.02f, 0.03f, 0.04f};
        wrong += fm_index_cap(alg + 8, f, 0.1f, 1.0f) == fm_index_cap(alg, f, 0.1f, 1.0f) ? 0 : 1;
    }
    const float f[4] = {0.01f, 0.02f, 0.03f, 0.04f};
    CHECK(fm_index_cap(-3, f, 0.1f, 1.0f) == fm_index_cap(0, f, 0.1f, 1.0f));
    CHECK_EQ(wrong, 0);
    CHECK(capped > 200);
    CHECK(refused > 100);
}

TEST(fm_stack_at_high_index_does_not_fold_tones_under_5k) {
    // ALG 1 at IDX 90 on A4, held: before the chain-wide cap a folded tone stood 9 dB under the
    // loudest harmonic. A4 is 44 cycles in 4,800 frames, so every harmonic lands on a bin of a
    // 4,800-point DFT (10 Hz apart) and anything on another bin under 5 kHz is a fold.
    TrackParams p = fm_params();
    p.set(1, 20);    // RAT 1
    p.set(2, 90);
    p.set(kAsrFirst + 1, 127);   // SUS: hold
    p.set(kOscFirst + 1, 64);    // FIN 0 (a zeroed byte is -0.5)
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(69.0f, 1.0f);
    v.gate_on();
    static float out[9600];
    render(v, s, out, 9600);
    const float *x = out + 4800;
    double harm = 0.0, fold = 0.0;
    for (int bin = 1; bin <= 500; bin++) {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < 4800; i++) {
            const double w = 2.0 * M_PI * bin * i / 4800.0;
            re += x[i] * std::cos(w);
            im += x[i] * std::sin(w);
        }
        const double e = re * re + im * im;
        if (bin % 44 == 0) harm = e > harm ? e : harm;
        else fold = e > fold ? e : fold;
    }
    CHECK(harm > 0.0);
    CHECK(10.0 * std::log10(fold / harm) < -40.0);
}

namespace {

// The share of a signal's power at exactly half the sample rate: the +1 -1 +1 -1 component.
double nyquist_share(const float *x, int n) {
    double alt = 0.0, power = 0.0;
    for (int i = 0; i < n; i++) {
        alt += (i & 1) ? -double(x[i]) : double(x[i]);
        power += double(x[i]) * double(x[i]);
    }
    return power > 0.0 ? alt * alt / (double(n) * power) : 0.0;
}

double rms(const float *x, int n) {
    double sum = 0.0;
    for (int i = 0; i < n; i++) sum += double(x[i]) * double(x[i]);
    return std::sqrt(sum / n);
}

}  // namespace

TEST(fm_full_feedback_does_not_ring_at_half_the_sample_rate) {
    // With one sample of feedback, operator 4 above FBK 108 settled into a tone at 24 kHz: a
    // quarter to a third of its power at FBK 127, at every pitch. The mean of its last two
    // samples has a zero there (fmloops.h). ALG 8 is the additive one, so operator 4 is heard
    // as it is, and at IDX 0 nothing else adds harmonics.
    for (int note : {36, 60, 84}) {
        TrackParams p = fm_params();
        p.set(0, 127);    // ALG 8: four carriers
        p.set(3, 127);    // FBK
        p.set(8, 127);    // DEC: it rings through the window
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        FmVoice v;
        v.reset();
        v.set_note(float(note), 1.0f);
        v.gate_on();
        static float out[9600];
        for (float &x : out) x = 0.0f;
        render(v, s, out, 9600);
        CHECK(rms(out + 4800, 4800) > 0.01);
        CHECK(nyquist_share(out + 4800, 4800) < 1e-4);
    }
}

TEST(fm_feedback_still_bends_the_sine_towards_a_saw) {
    // What FBK is for is untouched under the top of its range: harmonics on operator 4.
    TrackParams p = fm_params();
    p.set(0, 127);
    p.set(1, 16);         // RAT 1, so operator 4 is at the note
    p.set(3, 60);
    p.set(8, 127);
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(57.0f, 1.0f);
    v.gate_on();
    static float out[9600];
    for (float &x : out) x = 0.0f;
    render(v, s, out, 9600);
    const float *tail = out + 4800;
    CHECK(harmonic(tail, 4800, 440.0) > 0.02 * harmonic(tail, 4800, 220.0));   // of four carriers
    CHECK(harmonic(tail, 4800, 660.0) > 0.005 * harmonic(tail, 4800, 220.0));
}

TEST(fm_velocity_and_accent_reach_the_level) {
    // VEL at 0, so the timbre is the same at every velocity and only the level can differ. It
    // used to differ by nothing: velocity went to the index alone.
    const TrackParams p = fm_params();
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    static float out[4][4800];
    const float velocity[4] = {40.0f / 127.0f, 100.0f / 127.0f, 1.0f, 100.0f / 127.0f};
    for (int k = 0; k < 4; k++) {
        FmVoice v;
        v.reset();
        v.set_note(60.0f, velocity[k], k == 3);
        v.gate_on();
        for (float &x : out[k]) x = 0.0f;
        render(v, s, out[k], 4800);
    }
    const double soft = rms(out[0], 4800), ref = rms(out[1], 4800), hard = rms(out[2], 4800);
    CHECK_NEAR(float(soft / ref), 0.578f, 0.01f);      // 4.8 dB down
    CHECK_NEAR(float(hard / ref), 1.190f, 0.01f);      // 1.5 dB up
    CHECK_NEAR(float(rms(out[3], 4800) / ref), 1.40f, 0.01f);   // the accent, as on the VA

    // Velocity 100 is the level it always was: LVL 127 is a sine of amplitude 0.25.
    float peak = 0.0f;
    for (int i = 0; i < 480; i++) peak = std::fabs(out[1][i]) > peak ? std::fabs(out[1][i]) : peak;
    CHECK(peak <= 0.25f);
    CHECK(peak > 0.2f);
}

TEST(fm_accent_lifts_the_index_by_acc_and_only_on_an_accent) {
    // ACC, the OPS page's second slot: at 0 an accent is the plain note 1.4 times as loud,
    // sample for sample; turned up, the accented note has up to twice the index, so more of it is
    // in the sidebands. A note without an accent does not hear the knob.
    TrackParams p = fm_params();
    p.set(1, 16);     // RAT 1
    p.set(2, 20);     // IDX: a mild tone, far under the cap at middle C
    static float out[5][4800];
    const int acc[5] = {0, 0, 127, 127, 64};
    const bool accent[5] = {false, true, false, true, true};
    for (int k = 0; k < 5; k++) {
        p.set(kScnFirst + 1, uint8_t(acc[k]));
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        CHECK_NEAR(s.accent_index, float(acc[k]) / 127.0f, 1e-6f);
        FmVoice v;
        v.reset();
        v.set_note(60.0f, 100.0f / 127.0f, accent[k]);
        v.gate_on();
        for (float &x : out[k]) x = 0.0f;
        render(v, s, out[k], 4800);
    }
    for (int i = 0; i < 4800; i++) {
        CHECK_NEAR(out[1][i], 1.40f * out[0][i], 1e-5f);    // ACC 0: louder, the same tone
        CHECK(out[2][i] == out[0][i]);                      // no accent: the knob is not heard
    }
    // How much of the note is not its fundamental.
    const double f = 261.6256;
    const auto bright = [&](const float *x) {
        const double all = rms(x, 4800), first = harmonic(x, 4800, f) / std::sqrt(2.0);
        return std::sqrt(all * all > first * first ? all * all - first * first : 0.0) / all;
    };
    CHECK(bright(out[4]) > 1.3 * bright(out[1]));           // half way: brighter
    CHECK(bright(out[3]) > 1.2 * bright(out[4]));           // all the way: brighter again
    // And no louder for it than an accent is: the lift is the tone's, within a dB.
    CHECK_NEAR(float(rms(out[3], 4800) / rms(out[1], 4800)), 1.0f, 0.12f);
}

TEST(fm_accent_to_the_index_stops_at_the_fold_over_cap) {
    // Where IDX is already at the cap (a high note, a wide ratio), an accent with ACC at the
    // top is the capped note and louder: the lift comes before the cap, not after it.
    TrackParams p = fm_params();
    p.set(1, 64);     // a wide ratio
    p.set(2, 127);    // IDX at the top
    static float out[2][2400];
    for (int k = 0; k < 2; k++) {
        p.set(kScnFirst + 1, k == 0 ? 0 : 127);
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        FmVoice v;
        v.reset();
        v.set_note(96.0f, 100.0f / 127.0f, true);
        v.gate_on();
        for (float &x : out[k]) x = 0.0f;
        render(v, s, out[k], 2400);
    }
    for (int i = 0; i < 2400; i++) CHECK(out[1][i] == out[0][i]);
}

// --- WAV: the modulator pair's wave --------------------------------------------------------

TEST(fm_wave_numbers_names_and_tables) {
    CHECK_EQ(fm_wave(0), 0);
    CHECK_EQ(fm_wave(3), 3);
    CHECK_EQ(fm_wave(9), kFmWaves - 1);          // past the last reads as the last
    CHECK_EQ(fm_wave(127), kFmWaves - 1);
    const char *const names[kFmWaves] = {"SIN", "SIN2", "HALF", "DBL"};
    for (int w = 0; w < kFmWaves; w++) CHECK_EQ(fm_wave_name(w), names[w]);
    CHECK(fm_wave_table(0) == fm_sine_table());
    CHECK(fm_wave_band(0) == 1.0f);
    for (int w = 0; w < kFmWaves; w++) {
        const float *t = fm_wave_table(w);
        double sum = 0.0;
        float top = 0.0f;
        for (int i = 0; i < STRATA_FM_SINE_SIZE; i++) {
            sum += t[i];
            top = std::fabs(t[i]) > top ? std::fabs(t[i]) : top;
        }
        // No DC (an operator played straight out would thump), bounded, and the guard point
        // closes the turn.
        CHECK(std::fabs(sum / STRATA_FM_SINE_SIZE) < 1e-3);
        CHECK(top <= 1.001f && top > 0.6f);
        CHECK(t[STRATA_FM_SINE_SIZE] == t[0]);
        if (w > 0) CHECK(fm_wave_band(w) > 1.0f);
    }
}

TEST(fm_wave_gives_the_modulators_their_harmonics) {
    // ALG 8, four plain operators at 220 Hz: 1 and 3 are always sines, 2 and 4 take the wave, so
    // what WAV adds is the wave's own spectrum. SIN2 is odd (a third harmonic, no second), HALF
    // even (a second, no third), DBL has both.
    static float out[kFmWaves][9600];
    for (int w = 0; w < kFmWaves; w++) {
        TrackParams p = fm_params();
        p.set(0, 127);                  // ALG 8
        p.set(kOscFirst + 1, 64);       // FIN at its centre: the modulator pair at 1 too
        p.set(kAsrFirst + 1, 127);      // SUS
        p.set(kScnFirst, uint8_t(w));
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        CHECK_EQ(s.wave, w);
        FmVoice v;
        v.reset();
        v.set_note(57.0f, 100.0f / 127.0f);
        v.gate_on();
        for (float &x : out[w]) x = 0.0f;
        render(v, s, out[w], 9600);
        CHECK_EQ(v.wave(), w);
    }
    const auto h = [&](int w, int n) { return harmonic(out[w] + 4800, 4800, 220.0 * n); };
    CHECK(h(0, 2) < 1e-3 * h(0, 1) && h(0, 3) < 1e-3 * h(0, 1));
    CHECK(h(1, 3) > 0.05 * h(1, 1) && h(1, 2) < 0.01 * h(1, 1));
    CHECK(h(2, 2) > 0.1 * h(2, 1) && h(2, 3) < 0.01 * h(2, 1));
    CHECK(h(3, 2) > 0.2 * h(3, 1) && h(3, 3) > 0.1 * h(3, 1));
    // No DC from any of them.
    for (int w = 0; w < kFmWaves; w++) {
        double mean = 0.0;
        for (int i = 4800; i < 9600; i++) mean += out[w][i];
        CHECK(std::fabs(mean / 4800.0) < 2e-3);
    }
}

TEST(fm_wave_changes_a_modulated_tone_and_the_sine_is_untouched) {
    // A 1:1 pair with some index: every wave is a different tone, at a level near the sine's.
    static float out[kFmWaves][4800];
    for (int w = 0; w < kFmWaves; w++) {
        TrackParams p = fm_params();
        p.set(0, 72);                   // ALG 5, two pairs
        p.set(2, 60);
        p.set(kAsrFirst + 1, 127);
        p.set(kAsrFirst + 3, 127);
        p.set(kScnFirst, uint8_t(w));
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        FmVoice v;
        v.reset();
        v.set_note(48.0f, 100.0f / 127.0f);
        v.gate_on();
        for (float &x : out[w]) x = 0.0f;
        render(v, s, out[w], 4800);
    }
    for (int w = 1; w < kFmWaves; w++) {
        double diff = 0.0;
        for (int i = 0; i < 4800; i++) diff += std::fabs(double(out[w][i]) - out[0][i]);
        CHECK(diff / 4800.0 > 0.01);
        CHECK(rms(out[w], 4800) > 0.7 * rms(out[0], 4800));
        CHECK(rms(out[w], 4800) < 1.4 * rms(out[0], 4800));
    }
}

TEST(fm_wave_falls_back_to_the_sine_where_its_harmonics_would_fold) {
    // RAT 14 on C7: the modulator is at 29 kHz, clamped, and a wave's harmonics would be far past
    // half the rate. The note reads the sine; a low note of the same patch reads the wave.
    TrackParams p = fm_params();
    p.set(1, 127);                      // RAT 14
    p.set(2, 60);
    p.set(kScnFirst, 3);                // DBL
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    static float out[960];
    for (int pass = 0; pass < 2; pass++) {
        FmVoice v;
        v.reset();
        v.set_note(pass == 0 ? 96.0f : 36.0f, 1.0f);
        v.gate_on();
        for (float &x : out) x = 0.0f;
        render(v, s, out, 960);
        CHECK_EQ(v.wave(), pass == 0 ? 0 : 3);
    }
    // And the knob is heard on a ringing note: the wave follows it at the next slice.
    FmVoice v;
    v.reset();
    v.set_note(48.0f, 1.0f);
    v.gate_on();
    render(v, s, out, 64);
    CHECK_EQ(v.wave(), 3);
    p.set(kScnFirst, 1);
    const FmSettings turned = FmSettings::make(p, kRate, 1.0f / kRate);
    render(v, turned, out, 64);
    CHECK_EQ(v.wave(), 1);
}

TEST(fm_index_cap_counts_the_waves_harmonics) {
    // The stack on a middle note: the cap binds, and binds sooner when the modulators are three
    // or six times as wide before any modulation.
    const float f[4] = {0.01f, 0.01f, 0.01f, 0.01f};
    const float sine = fm_index_cap(0, f, 0.0f, 1.0f);
    const float sin2 = fm_index_cap(0, f, 0.0f, 1.0f, fm_wave_band(1));
    const float dbl = fm_index_cap(0, f, 0.0f, 1.0f, fm_wave_band(3));
    CHECK(sine < 2.0f);
    CHECK(sin2 < sine);
    CHECK(dbl < sin2);
    CHECK(dbl > 0.0f);
    // The default is the sine's.
    CHECK(fm_index_cap(0, f, 0.0f, 1.0f, 1.0f) == sine);
}

TEST(fm_a_note_re_struck_while_it_sounds_does_not_step_its_index) {
    // A pad with an attack, held, re-struck in place (a repeated note, a common tone held across
    // two chords: the machine retriggers a sounding voice of the same note). The amplitude
    // carries on from its level; the index used to restart from nothing with no ramp, a step in
    // the modulation under a sounding carrier: a click, as loud as the note itself on a bright
    // held pad (engine review 2026-12-09). No sample-to-sample step around the re-strike may be
    // more than half again the largest in the 100 ms before it.
    TrackParams p = fm_params();
    p.set(0, 5 * 16);            // ALG 6: one modulator under three carriers
    p.set(1, 24);                // RAT 1
    p.set(2, 100);               // IDX
    p.set(9, 110);               // IEN
    p.set(kOscFirst + 1, 64);    // FIN 0
    p.set(kAsrFirst + 0, 90);    // ATK: a swell
    p.set(kAsrFirst + 1, 127);   // SUS: held
    p.set(kAsrFirst + 3, 127);   // FSU: the index held too
    const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
    FmVoice v;
    v.reset();
    v.set_note(53.0f, 100.0f / 127.0f);
    v.gate_on();
    static float out[96000];
    for (float &x : out) x = 0.0f;
    render(v, s, out, 48000);
    CHECK(v.sounding());
    v.set_note(53.0f, 100.0f / 127.0f);
    v.gate_on();
    render(v, s, out + 48000, 48000);
    float before = 0.0f, at = 0.0f;
    for (int i = 48000 - 4800; i < 48000 - 16; i++) {
        const float d = std::fabs(out[i] - out[i - 1]);
        before = d > before ? d : before;
    }
    for (int i = 48000 - 16; i < 48000 + 480; i++) {
        const float d = std::fabs(out[i] - out[i - 1]);
        at = d > at ? d : at;
    }
    CHECK(before > 0.0f);
    CHECK(at < 1.5f * before);
}

TEST(fm_a_level_change_under_a_sounding_note_ramps_across_a_slice) {
    // LVL moved between two slices of a held note (a knob turn, a scene, or the track LFO, which
    // moves the byte once a block): the voice's level must ramp there across the next slice, as
    // the VA voice's gain does, not step. A step under a sounding note is a click, and the LFO's
    // run of them a zipper at the block rate (-37 to -47 dB under a tremolo; engine review
    // 2026-12-09).
    TrackParams p = fm_params();
    p.set(8, 127);                       // DEC long: the envelope all but still over the test
    p.set(kAsrFirst + 1, 127);           // SUS: held
    const FmSettings loud = FmSettings::make(p, kRate, 1.0f / kRate);
    p.set(11, 40);
    const FmSettings quiet = FmSettings::make(p, kRate, 1.0f / kRate);
    const int n = FmVoice::kControl;
    static float a[4 * FmVoice::kControl], b[4 * FmVoice::kControl];
    float env[FmVoice::kControl];
    // `a` holds LVL 127 throughout; `b` drops to 40 after two slices.
    FmVoice va, vb;
    for (FmVoice *v : {&va, &vb}) {
        v->reset();
        v->set_note(57.0f, 100.0f / 127.0f);
        v->gate_on();
    }
    for (float &x : a) x = 0.0f;
    for (float &x : b) x = 0.0f;
    for (int k = 0; k < 4; k++) {
        va.run(loud, a + k * n, n, env);
        vb.run(k < 2 ? loud : quiet, b + k * n, n, env);
    }
    for (int i = 0; i < 2 * n; i++) CHECK(a[i] == b[i]);   // the same note until the turn
    const float drop = quiet.out_gain / loud.out_gain;      // about 0.1
    // The first sample after the turn is still near the old level, the slice's last at the new.
    const int first = 2 * n, last = 3 * n - 1;
    CHECK(std::fabs(a[first]) > 1e-3f && std::fabs(a[last]) > 1e-3f);
    CHECK(b[first] / a[first] > 1.0f - 0.15f * (1.0f - drop));
    CHECK_NEAR(b[last] / a[last], drop, 1e-3f);
    // And it stays there.
    for (int i = 3 * n; i < 4 * n; i++) {
        if (std::fabs(a[i]) > 1e-3f) CHECK_NEAR(b[i] / a[i], drop, 1e-3f);
    }
}

TEST(fm_detune_spreads_either_side_of_the_note_on_the_algorithms_with_two_carrier_halves) {
    // DET pulls operators 3 and 4 sharp. On the two pairs (5), and on 6 to 8 where operator 3
    // or 4 is a carrier beside 1 or 2, the ear hears the beating mix at its mean, so a voice
    // that only pulls one side sharp sits sharp of the note: 12.5 cents at DET 127 on the
    // pairs, enough to beat against an in-tune bass (engine review 2026-12-09). The note's
    // power-weighted mean frequency is the note, within a cent, on every algorithm.
    constexpr int det = kAsrFirst + kAsrParams;   // the OSC page's first byte, DET
    for (int alg = 0; alg < kFmAlgorithms; alg++) {
      for (uint8_t rat : {uint8_t(16), uint8_t(40)}) {   // RAT 1, and 2: off the note
        TrackParams p = fm_params();
        p.set(0, uint8_t(alg * 16 + 8));
        p.set(8, 127);                  // DEC long
        p.set(kAsrFirst + 1, 127);      // SUS: held
        p.v[det] = 127;
        p.v[det + 1] = 64;              // FIN 0
        p.set(1, rat);                  // RAT 1: on 6 to 8 operators 2 and 4 sound at the note too
        const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
        FmVoice v;
        v.reset();
        v.set_note(69.0f, 100.0f / 127.0f);
        v.gate_on();
        static float out[96000];
        for (float &x : out) x = 0.0f;
        render(v, s, out, 96000);
        // Power over 420-460 Hz in quarter-hertz bins, from 0.5 s on (past the attack).
        double sum = 0.0, weighted = 0.0;
        for (int k = 0; k <= 160; k++) {
            const double hz = 420.0 + 0.25 * k;
            const double a = harmonic(out + 24000, 72000, hz);
            sum += a * a;
            weighted += a * a * hz;
        }
        const double cents = 1200.0 * std::log2(weighted / sum / 440.0);
        if (std::fabs(cents) >= 1.0) std::printf("    alg %d rat %d: %.2f cents\n", alg + 1, rat, cents);
        CHECK(std::fabs(cents) < 1.0);
      }
    }
}

TEST(fm_every_algorithm_at_full_index_keeps_its_folds_under_5k_down) {
    // The cap held the stack (ALG 1) to its claim, but the limit it was measured on let a plain
    // pair fold tones 2-8 dB under the loudest harmonic below 5 kHz at RAT 3-14 and full IDX,
    // and the branched chains 19-24 dB (engine review 2026-12-09). On A3, A4 and A5 at IDX
    // 127, RAT 1, 3 and 7, every modulating algorithm's strongest fold under 5 kHz is 35 dB or
    // more under its loudest harmonic. 4,800 frames: every harmonic of A3-A5 lands on a bin.
    static float out[9600];
    for (int alg = 0; alg < 7; alg++) {
        for (uint8_t rat : {uint8_t(20), uint8_t(56), uint8_t(100)}) {   // RAT 1, 3, 7
            for (int note : {57, 69, 81}) {
                TrackParams p = fm_params();
                p.set(0, uint8_t(alg * 16 + 8));
                p.set(1, rat);
                p.set(2, 127);
                p.set(kAsrFirst + 1, 127);   // SUS: hold
                p.set(kOscFirst + 1, 64);    // FIN 0
                const FmSettings s = FmSettings::make(p, kRate, 1.0f / kRate);
                FmVoice v;
                v.reset();
                v.set_note(float(note), 1.0f);
                v.gate_on();
                for (float &x : out) x = 0.0f;
                render(v, s, out, 9600);
                const float *x = out + 4800;
                const int step = note == 57 ? 22 : note == 69 ? 44 : 88;   // the note's bins
                double harm = 0.0, fold = 0.0;
                for (int bin = 1; bin <= 500; bin++) {
                    double re = 0.0, im = 0.0;
                    for (int i = 0; i < 4800; i++) {
                        const double w = 2.0 * M_PI * bin * i / 4800.0;
                        re += x[i] * std::cos(w);
                        im += x[i] * std::sin(w);
                    }
                    const double e = re * re + im * im;
                    if (bin % step == 0) harm = e > harm ? e : harm;
                    else fold = e > fold ? e : fold;
                }
                const double db = 10.0 * std::log10(fold / harm + 1e-30);
                if (db >= -45.0) std::printf("    alg %d rat %d note %d: fold %.1f dB\n", alg + 1, rat, note, db);
                CHECK(db < -35.0);
            }
        }
    }
}

TEST(fm_rt4_and_dc4_at_0_are_the_machine_as_it_was_and_up_give_op4_its_own_ratio_and_decay) {
    // The engine review of 2026-12-09. The two-pair algorithm with operator 4 at 14:1 and its
    // index falling fast: a tine over the body pair. At 0 both knobs leave every byte of the
    // output as it was (the golden renders, which play them at 0, pin that).
    TrackParams p = fm_params();
    p.set(0, 4 * 16);            // ALG 5
    p.set(1, 24);                // RAT 1
    p.set(2, 95);                // IDX
    p.set(8, 110);               // DEC: a long ring
    p.set(9, 127);               // IEN: the index falls away
    p.set(kOscFirst + 1, 64);    // FIN 0
    const FmSettings s0 = FmSettings::make(p, kRate, 1.0f / kRate);
    CHECK(s0.ratio[3] == s0.ratio[1]);
    CHECK(s0.index_b == 1.0f);
    p.set(kScnFirst + 2, 127);   // RT4 14
    p.set(kScnFirst + 3, 64);    // DC4: about a sixth of the shared index decay
    const FmSettings s1 = FmSettings::make(p, kRate, 1.0f / kRate);
    CHECK(s1.ratio[3] == 14.0f);
    CHECK_NEAR(s1.index_b, 1.0f / 14.0f, 1e-6f);   // the same deviation as operator 2's
    FmVoice v;
    v.reset();
    v.set_note(60.0f, 1.0f);
    v.gate_on();
    static float out[48000];
    for (float &x : out) x = 0.0f;
    render(v, s1, out, 48000);
    // The tine's sidebands (13 and 15 times the note) strike, then fall long before the body's.
    const double f0 = 261.6256;
    const double tine_early = harmonic(out, 2400, 13.0 * f0);
    const double tine_late = harmonic(out + 14400, 4800, 13.0 * f0);
    const double body_late = harmonic(out + 14400, 4800, 2.0 * f0);
    CHECK(tine_early > 0.002);
    CHECK(tine_late < 0.01 * tine_early);
    CHECK(body_late > 10.0 * tine_late);
}
