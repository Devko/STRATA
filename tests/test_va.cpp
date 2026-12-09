// VA MONO: the bass voice in dsp/va.cpp.
//
// These test measurable properties rather than sample values -- that a note sounds and dies,
// that the pitch follows the note and the tuning, that each filter mode filters, that glide
// slews and slide does not retrigger, that an accent changes more than the volume -- because a
// test that pins a property is what survives a later tidy-up, while a test that pins a sample
// only pins the compiler.
#include "project.hpp"
#include "check.hpp"

#include <cstring>
#include <initializer_list>

#include <enaga/abi.h>

#include "va.hpp"
#include "valoops.h"

using namespace strata;

namespace {

constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kBlk = int(ENAGA_BLOCK_FRAMES);
constexpr int kCapture = ENAGA_SAMPLE_RATE * 2;        // 2 s: longer than the longest DEC tail

// The eight parameters this machine owns. dsp/va.cpp documents each mapping.
constexpr int kTun = 0, kMod = 1, kCut = 2, kRes = 3;
constexpr int kDec = 8, kEnv = 9, kGld = 10, kLvl = 11;

// MOD values inside each of the four zones (the zones are deliberately unequal: see va.cpp).
constexpr uint8_t kLp24 = 10, kLp12 = 70, kBp12 = 100, kHp12 = 120;

// Static, because two seconds of audio does not belong on a stack frame.
float g_a[kCapture];
float g_b[kCapture];

void clear(float *x, int n) {
    for (int i = 0; i < n; i++) x[i] = 0.0f;
}

void fill(float *x, int n, float value) {
    for (int i = 0; i < n; i++) x[i] = value;
}

TrackParams uniform(uint8_t value) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, value);
    return p;
}

// A usable starting patch: a long note, a wide open static low-pass, no glide, full level. Each
// test moves only the knobs it is about.
TrackParams patch() {
    TrackParams p = uniform(64);
    p.set(kTun, 64);      // no transposition
    p.set(kMod, kLp12);
    p.set(kCut, 127);     // wide open
    p.set(kRes, 0);
    p.set(kDec, 127);     // 2.4 s: it sustains through any window below
    p.set(kEnv, 0);       // a static filter, so the waveform does not move while measured
    p.set(kGld, 0);
    p.set(kLvl, 127);
    // The OSC page as an older kit loads it: a saw over the triangle sub an octave down. The
    // pitch tests below measure the SUB's period, which is the note's an octave down.
    p.set(kOscFirst + 2, 102);
    // SAT and ACC (slots 6 and 7, D8) off, as every kit holds them unless turned.
    p.set(kSlotSat, 0);
    p.set(kSlotSweep, 0);
    return p;
}

Trig hit(uint8_t note = 60, uint8_t velocity = 100, bool accent = false, bool slide = false,
         uint32_t frame = 0) {
    Trig t;
    t.note = note;
    t.velocity = velocity;
    t.accent = accent;
    t.slide = slide;
    t.frame = frame;
    return t;
}

// Render `blocks` blocks of 64 frames into out, re-reading the parameters every block exactly as
// audio() does. The buffer is the caller's to clear.
int render(Machine &m, const TrackParams &p, float *out, int blocks) {
    for (int b = 0; b < blocks; b++) {
        m.prepare(p);
        m.render_add(out + b * kBlk, kBlk);
    }
    return blocks * kBlk;
}

int blocks_for(float seconds) {
    return int(seconds * kRate) / kBlk;
}

float peak(const float *x, int n) {
    float best = 0.0f;
    for (int i = 0; i < n; i++) {
        const float a = x[i] < 0.0f ? -x[i] : x[i];
        if (a > best) best = a;
    }
    return best;
}

float energy(const float *x, int n) {
    float sum = 0.0f;
    for (int i = 0; i < n; i++) sum += x[i] * x[i];
    return sum;
}

// NaN fails x == x and an infinity fails the bounds, so this needs no <cmath>.
bool finite_within(const float *x, int n, float bound) {
    for (int i = 0; i < n; i++) {
        if (!(x[i] == x[i])) return false;
        if (!(x[i] > -bound && x[i] < bound)) return false;
    }
    return true;
}

// A proxy for brightness: scale-free, so it compares two signals of different levels directly.
int sign_changes(const float *x, int n) {
    int count = 0;
    for (int i = 1; i < n; i++) {
        if ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) count++;
    }
    return count;
}

// How nearly the signal repeats itself after `lag` samples: the normalised autocorrelation at
// one lag, 1 for an exact repeat and 0 for none. Unlike a zero-crossing count this does not
// care how rich the waveform is, which is what makes it the right way to pin a pitch here --
// the voice is a saw, a synced pulse and a sub triangle at once. No sqrt in the host either:
// the geometric mean goes through exp2(0.5 * log2(x)), as docs/ENAGA_API.md prescribes.
float periodicity(const float *x, int n, int lag) {
    if (lag <= 0 || lag >= n) return 0.0f;
    double num = 0.0, ea = 0.0, eb = 0.0;
    for (int i = 0; i + lag < n; i++) {
        num += double(x[i]) * double(x[i + lag]);
        ea += double(x[i]) * double(x[i]);
        eb += double(x[i + lag]) * double(x[i + lag]);
    }
    const double product = ea * eb;
    if (product <= 1e-24) return 0.0f;
    const float root = enaga::dsp::exp2(0.5f * enaga::dsp::log2(float(product)));
    return float(num) * enaga::dsp::reciprocal(root);
}

// The composite period of this voice at a given note, in samples. OSC 1 runs at the note and
// the sub an octave below it, so the waveform as a whole repeats at the SUB's rate -- half the
// note's frequency -- whatever the filter is doing to the harmonics above.
int period_of(int note) {
    const float hz = 440.0f * enaga::dsp::semitones(float(note) - 69.0f);
    return int(2.0f * kRate * enaga::dsp::reciprocal(hz) + 0.5f);
}

}  // namespace

// --- silence, sounding, dying ---------------------------------------------------------------

TEST(va_is_silent_and_inactive_before_any_trigger) {
    VaMono va;
    va.init(kRate);
    CHECK(!va.active());

    const TrackParams p = patch();
    clear(g_a, 8 * kBlk);
    render(va, p, g_a, 8);
    CHECK_EQ(peak(g_a, 8 * kBlk), 0.0f);
    CHECK(!va.active());
}

TEST(va_trigger_sounds_and_sets_active) {
    VaMono va;
    va.init(kRate);
    const TrackParams p = patch();
    va.prepare(p);
    va.trigger(hit());
    CHECK(va.active());        // true before the first render, or the engine would skip it

    clear(g_a, 16 * kBlk);
    render(va, p, g_a, 16);
    CHECK(peak(g_a, 16 * kBlk) > 0.05f);
    CHECK(va.active());
    CHECK(finite_within(g_a, 16 * kBlk, 4.0f));
}

TEST(va_note_decays_to_silence_and_goes_inactive) {
    VaMono va;
    va.init(kRate);
    TrackParams p = patch();
    p.set(kDec, 0);            // the shortest decay: 15 ms
    va.prepare(p);
    va.trigger(hit());

    clear(g_a, blocks_for(0.5f) * kBlk);
    const int n = render(va, p, g_a, blocks_for(0.5f));
    CHECK(peak(g_a, 2 * kBlk) > 0.05f);                 // it did sound
    CHECK(peak(g_a + n - 4 * kBlk, 4 * kBlk) < 1e-4f);  // and then it did not
    CHECK(!va.active());
}

TEST(va_trigger_frame_is_sample_accurate) {
    VaMono va;
    va.init(kRate);
    const TrackParams p = patch();
    va.prepare(p);
    va.trigger(hit(60, 100, false, false, 40));

    clear(g_a, 4 * kBlk);
    render(va, p, g_a, 4);
    CHECK_EQ(peak(g_a, 40), 0.0f);                 // nothing before the trig's frame
    CHECK(peak(g_a + 40, 4 * kBlk - 40) > 0.01f);  // and something after it
}

// --- pitch ----------------------------------------------------------------------------------

TEST(va_pitch_tracks_the_note) {
    const TrackParams p = patch();
    const int blocks = blocks_for(0.4f);
    const int from = int(0.05f * kRate);        // past the attack
    const int window = int(0.25f * kRate);

    VaMono low, high;
    low.init(kRate);
    high.init(kRate);
    low.prepare(p);
    high.prepare(p);
    low.trigger(hit(60));
    high.trigger(hit(72));

    clear(g_a, blocks * kBlk);
    clear(g_b, blocks * kBlk);
    render(low, p, g_a, blocks);
    render(high, p, g_b, blocks);

    const int lag60 = period_of(60);            // 367 samples: 130.81 Hz, note 60's sub
    const int lag72 = period_of(72);            // 183: an octave up, so half of it
    CHECK_EQ(lag60, 367);
    CHECK_EQ(lag72, 183);

    // Note 60 repeats at its own period and note 72 at half of it: the frequency doubled. The
    // absolute figure is pinned too, since lag60 is derived from 440 Hz and note 60.
    CHECK(periodicity(g_a + from, window, lag60) > 0.85f);
    CHECK(periodicity(g_b + from, window, lag72) > 0.85f);
    CHECK(periodicity(g_a + from, window, lag72) < 0.7f);    // note 60 does not repeat there
    CHECK(periodicity(g_a + from, window, 275) < 0.7f);      // nor at a wrong period between
    CHECK(periodicity(g_b + from, window, 137) < 0.7f);
}

TEST(va_pitch_follows_the_tuning_knob) {
    TrackParams flat = patch();
    TrackParams up = patch();
    TrackParams down = patch();
    up.set(kTun, 96);        // (96 - 64) * 24/64 = +12 semitones exactly
    down.set(kTun, 32);      // and -12

    const int blocks = blocks_for(0.4f);
    const int from = int(0.05f * kRate);
    const int window = int(0.25f * kRate);
    const int lag48 = period_of(48), lag60 = period_of(60), lag72 = period_of(72);

    VaMono a, b, c;
    a.init(kRate);
    b.init(kRate);
    c.init(kRate);
    a.prepare(flat);
    b.prepare(up);
    c.prepare(down);
    a.trigger(hit(60));
    b.trigger(hit(60));
    c.trigger(hit(60));

    // The same note on all three, so any pitch difference is the knob's doing.
    clear(g_a, blocks * kBlk);
    render(a, flat, g_a, blocks);
    CHECK_NEAR(a.pitch(), 60.0f, 0.01f);
    CHECK(periodicity(g_a + from, window, lag60) > 0.85f);
    CHECK(periodicity(g_a + from, window, lag72) < 0.7f);

    clear(g_a, blocks * kBlk);
    render(b, up, g_a, blocks);
    CHECK_NEAR(b.pitch(), 72.0f, 0.01f);        // TUN 96 is exactly +12 semitones
    CHECK(periodicity(g_a + from, window, lag72) > 0.85f);

    clear(g_a, blocks * kBlk);
    render(c, down, g_a, blocks);
    CHECK_NEAR(c.pitch(), 48.0f, 0.01f);        // and TUN 32 exactly -12
    CHECK(periodicity(g_a + from, window, lag48) > 0.85f);
    CHECK(periodicity(g_a + from, window, lag60) < 0.7f);
}

// --- the LFO on TUN as a float (Machine::set_pitch_mod, dsp/lfo.hpp) -----------------------

TEST(va_a_pitch_mod_moves_a_held_note_and_zero_is_bit_exact) {
    const TrackParams p = patch();
    const int blocks = blocks_for(0.4f);
    const int from = int(0.05f * kRate);
    const int window = int(0.25f * kRate);

    // Untouched, and handed 0 every block: the same bits, the guarantee every kit leans on.
    VaMono a, b;
    a.init(kRate);
    b.init(kRate);
    a.prepare(p);
    b.prepare(p);
    a.trigger(hit(60));
    b.trigger(hit(60));
    clear(g_a, blocks * kBlk);
    clear(g_b, blocks * kBlk);
    for (int k = 0; k < blocks; k++) {
        a.prepare(p);
        a.render_add(g_a + k * kBlk, kBlk);
        b.set_pitch_mod(0.0f);
        b.prepare(p);
        b.render_add(g_b + k * kBlk, kBlk);
    }
    CHECK(std::memcmp(g_a, g_b, sizeof(float) * size_t(blocks * kBlk)) == 0);

    // +12 semitones on a note already sounding: it plays an octave up, and the glide's own pitch
    // (what a slide or GLD moves) is untouched. It survives prepare, as the engine calls it.
    VaMono c;
    c.init(kRate);
    c.prepare(p);
    c.trigger(hit(60));
    clear(g_a, blocks * kBlk);
    render(c, p, g_a, blocks);
    CHECK(periodicity(g_a + from, window, period_of(72)) < 0.7f);   // the note, not its octave
    c.set_pitch_mod(12.0f);
    clear(g_a, blocks * kBlk);
    render(c, p, g_a, blocks);
    CHECK_NEAR(c.pitch(), 60.0f, 0.01f);
    CHECK(periodicity(g_a + from, window, period_of(72)) > 0.85f);

    // A fraction of a semitone is a fraction: what TUN's byte, 0.375 semitones a count, cannot be.
    c.set_pitch_mod(0.1f);
    clear(g_a, blocks * kBlk);
    render(c, p, g_a, blocks);
    CHECK(periodicity(g_a + from, window, period_of(60)) > 0.85f);
    CHECK_EQ(c.settings().pitch_mod, 0.1f);
}

// --- the voice filter -----------------------------------------------------------------------

TEST(va_each_filter_mode_filters) {
    // ENV at 0 throughout, so the envelope is not quietly opening the filter under the test.
    TrackParams open = patch();
    open.set(kMod, kLp12);
    open.set(kCut, 127);

    TrackParams lp24 = open, lp12 = open, bp12 = open, hp12 = open;
    lp24.set(kMod, kLp24);
    lp24.set(kCut, 0);          // 35 Hz, far below note 72's 523 Hz
    lp12.set(kMod, kLp12);
    lp12.set(kCut, 0);
    bp12.set(kMod, kBp12);
    bp12.set(kCut, 0);          // the note sits far above the band
    hp12.set(kMod, kHp12);
    hp12.set(kCut, 127);        // 12 kHz, far above the note

    const int blocks = blocks_for(0.3f);
    const int n = blocks * kBlk;

    const TrackParams sets[5] = {open, lp24, lp12, bp12, hp12};
    float e[5] = {};
    for (int i = 0; i < 5; i++) {
        VaMono va;
        va.init(kRate);
        va.prepare(sets[i]);
        va.trigger(hit(72));
        clear(g_a, n);
        render(va, sets[i], g_a, blocks);
        CHECK(finite_within(g_a, n, 4.0f));
        e[i] = energy(g_a, n);
    }

    CHECK(e[0] > 1.0f);              // the open reference actually has signal in it
    CHECK(e[1] < 0.05f * e[0]);      // LP24 closed
    CHECK(e[2] < 0.25f * e[0]);      // LP12 closed
    CHECK(e[3] < 0.25f * e[0]);      // BP12, note far above the band
    CHECK(e[4] < 0.20f * e[0]);      // HP12 open, note far below the corner
    CHECK(e[1] < 0.5f * e[2]);       // and 24 dB attenuates more than 12 dB
}

TEST(va_lp24_attenuates_more_than_lp12) {
    // The same cutoff, two slopes: the only difference is the number of poles.
    TrackParams a = patch(), b = patch();
    a.set(kMod, kLp24);
    a.set(kCut, 20);
    b.set(kMod, kLp12);
    b.set(kCut, 20);

    const int blocks = blocks_for(0.25f);
    const int n = blocks * kBlk;

    VaMono four, two;
    four.init(kRate);
    two.init(kRate);
    four.prepare(a);
    two.prepare(b);
    four.trigger(hit(72));
    two.trigger(hit(72));

    clear(g_a, n);
    clear(g_b, n);
    render(four, a, g_a, blocks);
    render(two, b, g_b, blocks);

    CHECK(energy(g_b, n) > 0.0f);
    CHECK(energy(g_a, n) < 0.4f * energy(g_b, n));
    CHECK(sign_changes(g_a, n) < sign_changes(g_b, n));   // and it is duller, not just quieter
}

TEST(va_resonance_raises_the_response_near_cutoff) {
    // CUT 44 puts the base cutoff on note 60's fundamental; the accessor pins that rather than
    // leaving the test to guess at the knob curve.
    TrackParams flat = patch(), squelchy = patch();
    flat.set(kMod, kLp12);
    flat.set(kCut, 44);
    flat.set(kRes, 0);
    squelchy = flat;
    squelchy.set(kRes, 127);

    VaMono a, b;
    a.init(kRate);
    b.init(kRate);
    a.prepare(flat);
    b.prepare(squelchy);
    CHECK_NEAR(a.base_cutoff_hz(), 261.6f, 20.0f);
    CHECK_NEAR(b.base_cutoff_hz(), 261.6f, 20.0f);

    const int blocks = blocks_for(0.25f);
    const int n = blocks * kBlk;
    a.trigger(hit(60));
    b.trigger(hit(60));
    clear(g_a, n);
    clear(g_b, n);
    render(a, flat, g_a, blocks);
    render(b, squelchy, g_b, blocks);

    CHECK(energy(g_a, n) > 0.0f);
    CHECK(energy(g_b, n) > 1.5f * energy(g_a, n));
    CHECK(finite_within(g_b, n, 4.0f));            // squelchy, not self-destructing
    CHECK(peak(g_b, n) < 1.5f);
}

TEST(va_full_resonance_is_finite_in_every_mode) {
    const uint8_t modes[4] = {kLp24, kLp12, kBp12, kHp12};
    for (int i = 0; i < 4; i++) {
        TrackParams p = patch();
        p.set(kMod, modes[i]);
        p.set(kRes, 127);
        p.set(kCut, 40);
        p.set(kEnv, 100);        // and sweeping across the cutoff while it rings

        VaMono va;
        va.init(kRate);
        va.prepare(p);
        va.trigger(hit(60, 127, true));
        const int blocks = blocks_for(0.4f);
        clear(g_a, blocks * kBlk);
        render(va, p, g_a, blocks);
        CHECK(finite_within(g_a, blocks * kBlk, 4.0f));
    }
}

TEST(va_cutoff_knob_spans_its_range) {
    VaMono va;
    va.init(kRate);
    TrackParams p = patch();

    p.set(kCut, 0);
    va.prepare(p);
    const float low = va.base_cutoff_hz();
    p.set(kCut, 64);
    va.prepare(p);
    const float mid = va.base_cutoff_hz();
    p.set(kCut, 127);
    va.prepare(p);
    const float high = va.base_cutoff_hz();

    CHECK_NEAR(low, 35.0f, 1.0f);
    CHECK(mid > 400.0f && mid < 1000.0f);     // usable in the middle, not bunched at one end
    CHECK(high > 10000.0f);
    CHECK(low < mid && mid < high);
}

TEST(va_mode_zones_are_weighted_so_the_default_is_a_low_pass) {
    CHECK(VaMono::mode_from(0) == VaMono::Mode::lp24);
    CHECK(VaMono::mode_from(63) == VaMono::Mode::lp24);
    CHECK(VaMono::mode_from(64) == VaMono::Mode::lp12);   // the default kit's untouched knob
    CHECK(VaMono::mode_from(95) == VaMono::Mode::lp12);
    CHECK(VaMono::mode_from(96) == VaMono::Mode::bp12);
    CHECK(VaMono::mode_from(111) == VaMono::Mode::bp12);
    CHECK(VaMono::mode_from(112) == VaMono::Mode::hp12);
    CHECK(VaMono::mode_from(127) == VaMono::Mode::hp12);
}

// --- glide ----------------------------------------------------------------------------------

TEST(va_glide_starts_at_the_old_note_and_arrives_at_the_new_one) {
    TrackParams p = patch();
    p.set(kGld, 110);        // about 260 ms
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    CHECK(va.glide_seconds() > 0.15f);

    clear(g_a, blocks_for(0.3f) * kBlk);
    va.trigger(hit(48));
    render(va, p, g_a, blocks_for(0.3f));
    CHECK_NEAR(va.pitch(), 48.0f, 0.2f);

    va.trigger(hit(72));
    clear(g_b, blocks_for(1.2f) * kBlk);
    render(va, p, g_b, 1);                 // one block: 1.33 ms into a 260 ms glide
    CHECK(va.pitch() < 50.0f);             // it starts near the note it left
    CHECK_NEAR(va.target_pitch(), 72.0f, 0.01f);

    const int rest = blocks_for(1.2f) - 1;
    render(va, p, g_b + kBlk, rest);
    CHECK_NEAR(va.pitch(), 72.0f, 0.2f);   // and arrives

    // The same thing heard rather than read: a second into the note the waveform repeats at
    // the new note's period, and 30 ms in -- with the glide still climbing -- it does not.
    const int lag72 = period_of(72);
    CHECK(periodicity(g_b + int(1.0f * kRate), int(0.2f * kRate), lag72) > 0.85f);
    CHECK(periodicity(g_b, int(0.03f * kRate), lag72) < 0.7f);
}

TEST(va_glide_at_zero_arrives_immediately) {
    TrackParams p = patch();
    p.set(kGld, 0);
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    CHECK_EQ(va.glide_seconds(), 0.0f);

    clear(g_a, blocks_for(0.2f) * kBlk);
    va.trigger(hit(48));
    render(va, p, g_a, blocks_for(0.2f));
    CHECK_NEAR(va.pitch(), 48.0f, 0.01f);

    va.trigger(hit(72));
    clear(g_b, blocks_for(0.4f) * kBlk);
    render(va, p, g_b, 1);
    CHECK_NEAR(va.pitch(), 72.0f, 0.01f);      // there on the first control step

    render(va, p, g_b + kBlk, blocks_for(0.4f) - 1);
    // There is no slew to hear either: the new note's period is already there 3 ms in, where
    // the glide test above still measures nothing of the kind.
    const int lag72 = period_of(72);
    CHECK(periodicity(g_b + 2 * kBlk, int(0.05f * kRate), lag72) > 0.85f);
    CHECK(periodicity(g_b + int(0.25f * kRate), int(0.1f * kRate), lag72) > 0.85f);
}

// --- slide ----------------------------------------------------------------------------------

TEST(va_slide_does_not_restart_the_amplitude_envelope) {
    TrackParams p = patch();
    p.set(kDec, 90);        // about 0.55 s, so there is a decay to interrupt
    p.set(kGld, 0);         // a slide still slews: it has a floor of its own

    const int first = blocks_for(0.15f);
    const int second = blocks_for(0.1f);
    const int window = int(0.015f * kRate);

    float before[2] = {}, after[2] = {}, level_before[2] = {}, level_after[2] = {};
    for (int slid = 0; slid < 2; slid++) {
        VaMono va;
        va.init(kRate);
        va.prepare(p);
        va.trigger(hit(60));
        clear(g_a, first * kBlk);
        const int n = render(va, p, g_a, first);
        before[slid] = peak(g_a + n - window, window);
        level_before[slid] = va.amp_level();

        va.trigger(hit(62, 100, false, slid != 0));
        clear(g_b, second * kBlk);
        render(va, p, g_b, second);
        // Measured a little after the trig, so the 2.5 ms attack has had time to land.
        after[slid] = peak(g_b + int(0.006f * kRate), window);
        level_after[slid] = va.amp_level();
    }

    CHECK(before[0] > 0.01f);
    CHECK(before[1] > 0.01f);
    CHECK(after[0] > 1.5f * before[0]);     // not slid: the envelope restarted, so it is loud
    CHECK(after[1] < before[1]);            // slid: it carried on decaying
    CHECK(level_after[0] > level_before[0]);
    CHECK(level_after[1] < level_before[1]);
}

TEST(va_slide_still_sounds_when_nothing_is_playing) {
    // A slide has nothing to slide from if the voice is silent, so it has to start normally.
    TrackParams p = patch();
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(60, 100, false, true));
    const int blocks = blocks_for(0.2f);
    clear(g_a, blocks * kBlk);
    render(va, p, g_a, blocks);
    CHECK(peak(g_a, blocks * kBlk) > 0.05f);
}

TEST(va_slide_slews_the_pitch_even_with_glide_at_zero) {
    TrackParams p = patch();
    p.set(kGld, 0);
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(48));
    clear(g_a, blocks_for(0.2f) * kBlk);
    render(va, p, g_a, blocks_for(0.2f));

    va.trigger(hit(72, 100, false, true));
    clear(g_b, blocks_for(0.4f) * kBlk);
    render(va, p, g_b, 1);
    CHECK(va.pitch() < 60.0f);             // a slide is a slide even when GLD says 0
    render(va, p, g_b + kBlk, blocks_for(0.4f) - 1);
    CHECK_NEAR(va.pitch(), 72.0f, 0.2f);
}

// --- accent ---------------------------------------------------------------------------------

TEST(va_accent_changes_more_than_volume) {
    TrackParams p = patch();
    p.set(kMod, kLp24);
    p.set(kCut, 30);         // closed enough that opening it is audible
    p.set(kRes, 60);
    p.set(kEnv, 70);
    p.set(kDec, 70);

    const int blocks = blocks_for(0.3f);
    const int n = blocks * kBlk;

    VaMono plain, accented;
    plain.init(kRate);
    accented.init(kRate);
    plain.prepare(p);
    accented.prepare(p);
    plain.trigger(hit(60, 100, false));
    accented.trigger(hit(60, 100, true));
    clear(g_a, n);
    clear(g_b, n);
    render(plain, p, g_a, blocks);
    render(accented, p, g_b, blocks);

    const float pa = peak(g_a, n);
    const float pb = peak(g_b, n);
    CHECK(pa > 0.01f);
    CHECK(pb > pa);                  // louder, which is the least of what it does

    // Scale the plain note up to the accented note's peak: whatever is left is not volume.
    const float scale = pb / pa;
    for (int i = 0; i < n; i++) g_a[i] *= scale;
    CHECK_NEAR(peak(g_a, n), pb, 1e-4f);

    // Spectral content: the accent opens the filter and lifts the synced oscillator and the
    // noise, so the accented note is brighter at the same peak.
    CHECK(sign_changes(g_b, n) > sign_changes(g_a, n) * 6 / 5);

    // Attack shape: its envelope is sharper and its sweep shorter, so the energy sits further
    // forward in the note even after the levels are matched.
    const int head = int(0.03f * kRate);
    const float share_plain = energy(g_a, head) / energy(g_a, n);
    const float share_accent = energy(g_b, head) / energy(g_b, n);
    CHECK(share_accent > share_plain);
}

TEST(va_accent_does_not_chirp_on_an_acid_patch) {
    // The ACID sound: closed, resonant, the envelope wide. An accent used to multiply the sweep
    // by 1.5 and add 10 semitones on top, taking the cutoff to ~18 kHz for a few milliseconds:
    // a broadband tick. What is above ~5 kHz in the first 20 ms of an accented note must stay
    // more than 23 dB under its peak (uncapped it was 20.5 dB under, capped it is 26.6).
    TrackParams p = patch();
    p.set(kMod, kLp24);
    p.set(kCut, 26);
    p.set(kRes, 100);
    p.set(kEnv, 100);
    p.set(kDec, 44);
    p.set(kOscFirst + 2, 0);     // a raw saw, no sub
    p.set(kOscFirst + 3, 48);    // ACID's drive
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(36, 100, true));
    const int blocks = blocks_for(0.1f);
    clear(g_a, blocks * kBlk);
    render(va, p, g_a, blocks);
    // A two-pole high-pass near 6 kHz: x less a one-pole low-pass, twice.
    const float a = 0.55f;
    float lp1 = 0.0f, lp2 = 0.0f, hf = 0.0f;
    const int head = int(0.02f * kRate);
    for (int i = 0; i < head; i++) {
        lp1 += a * (g_a[i] - lp1);
        const float h1 = g_a[i] - lp1;
        lp2 += a * (h1 - lp2);
        const float h2 = h1 - lp2;
        const float m = h2 < 0.0f ? -h2 : h2;
        hf = m > hf ? m : hf;
    }
    CHECK(peak(g_a, blocks * kBlk) > 0.05f);
    CHECK(hf < 0.07f * peak(g_a, blocks * kBlk));    // it was 0.094 uncapped, now 0.047
}

// --- ACC, the accent sweep -------------------------------------------------------------------

namespace {

// ACID's line: closed, resonant, the envelope wide, a raw saw with its drive.
TrackParams acid_line(uint8_t acc) {
    TrackParams p = patch();
    p.set(kMod, kLp24);
    p.set(kCut, 26);
    p.set(kRes, 100);
    p.set(kEnv, 100);
    p.set(kDec, 44);
    p.set(kOscFirst + 2, 0);
    p.set(kOscFirst + 3, 48);
    p.set(kSlotSweep, acc);
    return p;
}

// Energy above about 1.5 kHz (two one-pole high-passes) over n samples.
float bright(const float *x, int n) {
    const float a = 0.18f;
    float lp1 = 0.0f, lp2 = 0.0f, sum = 0.0f;
    for (int i = 0; i < n; i++) {
        lp1 += a * (x[i] - lp1);
        const float h1 = x[i] - lp1;
        lp2 += a * (h1 - lp2);
        const float h2 = h1 - lp2;
        sum += h2 * h2;
    }
    return sum;
}

// Four 16ths at 126 BPM (89 blocks, 5,696 frames each) into g_a; `accents` marks which are
// accented, and `peaks` gets ACC's highest charge in each.
constexpr int kSixteenthBlocks = 89;
void play_four(VaMono &va, const TrackParams &p, const bool *accents, float *peaks) {
    va.init(kRate);
    clear(g_a, 4 * kSixteenthBlocks * kBlk);
    for (int k = 0; k < 4; k++) {
        va.prepare(p);
        va.trigger(hit(36, 100, accents[k]));
        peaks[k] = 0.0f;
        for (int b = 0; b < kSixteenthBlocks; b++) {
            render(va, p, g_a + (k * kSixteenthBlocks + b) * kBlk, 1);
            if (va.sweep_charge() > peaks[k]) peaks[k] = va.sweep_charge();
        }
    }
}

}  // namespace

TEST(va_acc_0_and_plain_notes_leave_the_filter_as_it_was) {
    // ACC moves nothing until an accent charges it: plain notes at ACC 100 are the plain notes at
    // ACC 0 sample for sample, and ACC 0 never charges at all.
    static VaMono a, b;
    const bool plain[4] = {false, false, false, false};
    const bool accented[4] = {true, true, true, true};
    float pa[4], pb[4];
    play_four(a, acid_line(0), plain, pa);
    for (int i = 0; i < 4 * kSixteenthBlocks * kBlk; i++) g_b[i] = g_a[i];
    play_four(b, acid_line(100), plain, pb);
    int differ = 0;
    for (int i = 0; i < 4 * kSixteenthBlocks * kBlk; i++) differ += g_a[i] != g_b[i];
    CHECK_EQ(differ, 0);
    for (int k = 0; k < 4; k++) CHECK_EQ(pb[k], 0.0f);
    play_four(a, acid_line(0), accented, pa);
    for (int k = 0; k < 4; k++) CHECK_EQ(pa[k], 0.0f);
}

TEST(va_acc_swells_an_accent_and_a_run_of_accents_climbs) {
    // The 303's accent sweep: an accented note is brighter with ACC up, and each accent in a run
    // starts from what the last one left, so the fourth climbs past the first. Plain notes drain
    // it again.
    static VaMono a, b;
    const bool run[4] = {true, true, true, true};
    float p0[4], p1[4];
    play_four(a, acid_line(0), run, p0);
    const int n = kSixteenthBlocks * kBlk;
    float off[4];
    for (int k = 0; k < 4; k++) off[k] = bright(g_a + k * n, n);
    play_four(b, acid_line(100), run, p1);
    float on[4];
    for (int k = 0; k < 4; k++) on[k] = bright(g_a + k * n, n);
    CHECK(on[0] > 1.2f * off[0]);              // the swell
    CHECK(p1[3] > 1.4f * p1[0]);               // the climb, in the charge
    CHECK(on[3] / off[3] > on[0] / off[0]);    // and in the sound
    CHECK(p1[0] > 0.2f && p1[3] < 1.0f);

    const bool then_plain[4] = {true, true, false, false};
    float q[4];
    play_four(b, acid_line(100), then_plain, q);
    CHECK(q[3] < 0.5f * q[1]);                 // drains
}

// --- FDE and velocity to cutoff (D8, D15) ----------------------------------------------------

TEST(va_fde_0_keeps_the_old_tie_and_above_it_the_sweep_has_its_own_time) {
    TrackParams p = patch();
    p.set(kDec, 70);
    p.set(kSlotFdec, 0);
    VaSettings tied = VaSettings::make(p, kRate, 1.0f / kRate);
    CHECK_NEAR(tied.filter_decay_s, tied.decay_s * 0.55f, 1e-7f);

    // Its own time on DEC's curve: FDE 70 is DEC 70's time, whatever DEC is.
    p.set(kSlotFdec, 70);
    VaSettings own = VaSettings::make(p, kRate, 1.0f / kRate);
    CHECK_NEAR(own.filter_decay_s, own.decay_s, 1e-6f);
    p.set(kDec, 120);
    VaSettings longer = VaSettings::make(p, kRate, 1.0f / kRate);
    CHECK_NEAR(longer.filter_decay_s, own.filter_decay_s, 1e-7f);
    CHECK(longer.decay_s > own.decay_s * 4.0f);

    // Audible: a short sweep on a long note puts the brightness at the front.
    TrackParams q = patch();
    q.set(kMod, kLp24);
    q.set(kCut, 20);
    q.set(kEnv, 100);
    q.set(kDec, 110);
    const int blocks = blocks_for(0.5f);
    const int n = blocks * kBlk;
    VaMono slow, fast;
    slow.init(kRate);
    fast.init(kRate);
    TrackParams qs = q, qf = q;
    qs.set(kSlotFdec, 120);
    qf.set(kSlotFdec, 20);
    slow.prepare(qs);
    fast.prepare(qf);
    slow.trigger(hit());
    fast.trigger(hit());
    clear(g_a, n);
    clear(g_b, n);
    render(slow, qs, g_a, blocks);
    render(fast, qf, g_b, blocks);
    const int tail = n / 2;
    CHECK(sign_changes(g_a + tail, n - tail) > sign_changes(g_b + tail, n - tail) * 5 / 4);
}

TEST(va_velocity_opens_the_filter_and_100_is_the_note_it_always_was) {
    TrackParams p = patch();
    p.set(kMod, kLp24);
    p.set(kCut, 30);
    p.set(kEnv, 40);
    p.set(kDec, 70);
    const int blocks = blocks_for(0.2f);
    const int n = blocks * kBlk;

    // At 100 the offset is exactly zero (dsp/va.cpp, kVelocityRef), which is why the goldens of
    // every note at velocity 100 did not move.

    VaMono soft, loud;
    soft.init(kRate);
    loud.init(kRate);
    soft.prepare(p);
    loud.prepare(p);
    soft.trigger(hit(60, 40));
    loud.trigger(hit(60, 127));
    clear(g_a, n);
    clear(g_b, n);
    render(soft, p, g_a, blocks);
    render(loud, p, g_b, blocks);
    // The loud note is the brighter one, level aside: more of its energy is in the slope.
    const auto brightness = [n](const float *x) {
        float slope = 0.0f;
        for (int i = 1; i < n; i++) slope += (x[i] - x[i - 1]) * (x[i] - x[i - 1]);
        return slope / energy(x, n);
    };
    CHECK(brightness(g_b) > brightness(g_a) * 1.5f);
}

// --- monophony ------------------------------------------------------------------------------

TEST(va_second_trigger_steals_the_voice_instead_of_layering) {
    const TrackParams p = patch();          // DEC 127, so the first note is still going strong
    const int head = blocks_for(0.1f);
    const int tail = blocks_for(0.4f);
    const int n = (head + tail) * kBlk;

    VaMono one, two;
    one.init(kRate);
    two.init(kRate);
    one.prepare(p);
    two.prepare(p);

    one.trigger(hit(60));
    two.trigger(hit(60));
    clear(g_a, n);
    clear(g_b, n);
    render(one, p, g_a, head);
    render(two, p, g_b, head);

    // A fifth up, while the first note is loud: a polyphonic machine would now be twice as big.
    two.trigger(hit(67));
    render(one, p, g_a + head * kBlk, tail);
    render(two, p, g_b + head * kBlk, tail);

    CHECK(energy(g_a, n) > 1.0f);
    CHECK(energy(g_b, n) < 1.5f * energy(g_a, n));   // one voice, not two
    CHECK(peak(g_b, n) < 1.5f * peak(g_a, n));

    // And it really is the new note that is sounding, not the old one or a sum of the two.
    const int from = head * kBlk + int(0.2f * kRate);
    const int window = int(0.15f * kRate);
    CHECK(periodicity(g_b + from, window, period_of(67)) > 0.85f);
    CHECK(periodicity(g_b + from, window, period_of(60)) < 0.7f);
}

TEST(va_a_trigger_replaces_one_that_has_not_started_yet) {
    // Monophonic means one note, so a second trig arriving inside the same block before the
    // first has reached its frame takes its place rather than queueing behind it.
    const TrackParams p = patch();
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(60, 100, false, false, 48));
    va.trigger(hit(67, 100, false, false, 16));

    const int blocks = blocks_for(0.3f);
    clear(g_a, blocks * kBlk);
    render(va, p, g_a, blocks);
    CHECK_EQ(peak(g_a, 16), 0.0f);                   // it starts on the SECOND trig's frame
    CHECK(peak(g_a, blocks * kBlk) > 0.05f);
    CHECK_NEAR(va.target_pitch(), 67.0f, 0.01f);     // and plays the second trig's note
    const int from = int(0.1f * kRate);
    const int window = int(0.15f * kRate);
    CHECK(periodicity(g_a + from, window, period_of(67)) > 0.85f);
}

TEST(va_overlapping_triggers_at_extremes_stay_finite) {
    const uint8_t values[2] = {0, 127};
    for (int v = 0; v < 2; v++) {
        TrackParams p = uniform(values[v]);
        VaMono va;
        va.init(kRate);
        va.prepare(p);

        // Notes and velocities at both ends, accent and slide on, several hits in one block.
        va.trigger(hit(0, 1, true, false, 0));
        va.trigger(hit(127, 127, true, true, 16));
        va.trigger(hit(127, 1, false, true, 17));
        va.trigger(hit(60, 127, true, false, 63));

        const int blocks = blocks_for(0.5f);
        clear(g_a, blocks * kBlk);
        render(va, p, g_a, blocks);
        CHECK(finite_within(g_a, blocks * kBlk, 4.0f));

        va.trigger(hit(127, 127, true, true));
        va.trigger(hit(0, 127, true, false));
        clear(g_b, blocks * kBlk);
        render(va, p, g_b, blocks);
        CHECK(finite_within(g_b, blocks * kBlk, 4.0f));
    }
}

TEST(va_all_zero_parameters_are_silent_not_broken) {
    TrackParams p = uniform(0);          // LVL 0
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(60, 127, true));
    const int blocks = blocks_for(0.2f);
    clear(g_a, blocks * kBlk);
    render(va, p, g_a, blocks);
    CHECK(finite_within(g_a, blocks * kBlk, 4.0f));
    CHECK_EQ(peak(g_a, blocks * kBlk), 0.0f);
}

// --- the buffer contract --------------------------------------------------------------------

TEST(va_render_add_accumulates_and_never_clears) {
    const TrackParams p = patch();
    const int blocks = 24;
    const int n = blocks * kBlk;

    VaMono a, b;
    a.init(kRate);
    b.init(kRate);
    a.prepare(p);
    b.prepare(p);
    a.trigger(hit(60));
    b.trigger(hit(60));

    clear(g_a, n);
    fill(g_b, n, 0.25f);
    render(a, p, g_a, blocks);
    render(b, p, g_b, blocks);

    for (int i = 0; i < n; i += 37) {
        CHECK_NEAR(g_b[i] - 0.25f, g_a[i], 1e-6f);
    }
    CHECK(peak(g_a, n) > 0.05f);       // and there was something to add
}

TEST(va_kill_all_silences_at_once) {
    const TrackParams p = patch();
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(60));
    clear(g_a, blocks_for(0.1f) * kBlk);
    render(va, p, g_a, blocks_for(0.1f));
    CHECK(va.active());

    va.kill_all();
    CHECK(!va.active());
    clear(g_b, 16 * kBlk);
    render(va, p, g_b, 16);
    CHECK_EQ(peak(g_b, 16 * kBlk), 0.0f);
}

TEST(va_release_all_leaves_a_tail) {
    const TrackParams p = patch();      // DEC 127, so the note would hold for seconds

    VaMono released, killed;
    released.init(kRate);
    killed.init(kRate);
    released.prepare(p);
    killed.prepare(p);
    released.trigger(hit(60));
    killed.trigger(hit(60));
    clear(g_a, blocks_for(0.1f) * kBlk);
    clear(g_b, blocks_for(0.1f) * kBlk);
    render(released, p, g_a, blocks_for(0.1f));
    render(killed, p, g_b, blocks_for(0.1f));

    released.release_all();
    killed.kill_all();

    const int blocks = blocks_for(0.05f);
    const int n = blocks * kBlk;
    clear(g_a, n);
    clear(g_b, n);
    render(released, p, g_a, blocks);
    render(killed, p, g_b, blocks);

    CHECK(energy(g_a, n) > 0.0f);           // a tail, not a cut
    CHECK(peak(g_a, 2 * kBlk) > 0.01f);
    CHECK_EQ(peak(g_b, n), 0.0f);

    // And the tail ends: the release reaches idle, which is what frees the voice.
    render(released, p, g_a, blocks_for(0.5f));
    CHECK(!released.active());
}

// --- the parameter surface ------------------------------------------------------------------

TEST(va_parameter_names_are_three_upper_case_letters) {
    VaMono va;
    va.init(kRate);
    CHECK_EQ(va.used_params(), 8);

    const char *const expected[kParams] = {
        "TUN", "MOD", "CUT", "RES", "FDE", "TON", "SAT", "ACC",
        "DEC", "ENV", "GLD", "LVL", "---", "---", "---", "---",
    };
    for (int i = 0; i < kParams; i++) {
        const char *name = va.param_name(i);
        CHECK_EQ(int(std::strlen(name)), 3);
        CHECK(std::strcmp(name, expected[i]) == 0);
        for (int c = 0; c < 3; c++) {
            const char ch = name[c];
            CHECK(ch == '-' || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'));
        }
    }
    CHECK(std::strcmp(va.param_name(-1), "---") == 0);
    CHECK(std::strcmp(va.param_name(kParams), "---") == 0);
}

TEST(va_decay_knob_spans_its_range) {
    VaMono va;
    va.init(kRate);
    TrackParams p = patch();

    p.set(kDec, 0);
    va.prepare(p);
    const float shortest = va.decay_seconds();
    p.set(kDec, 127);
    va.prepare(p);
    const float longest = va.decay_seconds();

    CHECK_NEAR(shortest, 0.015f, 0.002f);
    CHECK(longest > 2.0f && longest < 3.0f);
}

TEST(va_longer_decay_makes_a_longer_note) {
    TrackParams shorter = patch(), longer = patch();
    shorter.set(kDec, 20);
    longer.set(kDec, 90);

    const int blocks = blocks_for(0.6f);
    const int n = blocks * kBlk;

    VaMono a, b;
    a.init(kRate);
    b.init(kRate);
    a.prepare(shorter);
    b.prepare(longer);
    a.trigger(hit(60));
    b.trigger(hit(60));
    clear(g_a, n);
    clear(g_b, n);
    render(a, shorter, g_a, blocks);
    render(b, longer, g_b, blocks);

    CHECK(energy(g_b, n) > 2.0f * energy(g_a, n));
    CHECK(!a.active());      // the short note has finished inside the window
    CHECK(b.active());       // the long one has not
}

TEST(va_env_amount_opens_the_filter) {
    TrackParams closed = patch(), swept = patch();
    closed.set(kMod, kLp24);
    closed.set(kCut, 20);
    closed.set(kEnv, 0);
    swept = closed;
    swept.set(kEnv, 127);

    const int blocks = blocks_for(0.3f);
    const int n = blocks * kBlk;

    VaMono a, b;
    a.init(kRate);
    b.init(kRate);
    a.prepare(closed);
    b.prepare(swept);
    a.trigger(hit(60));
    b.trigger(hit(60));
    clear(g_a, n);
    clear(g_b, n);
    render(a, closed, g_a, blocks);
    render(b, swept, g_b, blocks);

    CHECK(energy(g_b, n) > 4.0f * energy(g_a, n));
    CHECK(sign_changes(g_b, n) > sign_changes(g_a, n));
    CHECK(finite_within(g_b, n, 4.0f));
}

// --- the fused output tail --------------------------------------------------------------------
//
// dsp/valoops.ti.c replaced three passes over the voice's slice -- `enaga_soft_clip_buffer`,
// `enaga_multiply` and a `mix_ramp` written out in va.cpp -- with one. docs/BUDGET.md has what
// that was worth; this is what holds it to being the SAME arithmetic, which is the claim the
// whole rest of this file's expectations rest on.
//
// Bit-for-bit, not "near": float multiplication is not associative, so a fusion that formed
// `(gain * clipped) * env` instead of `gain * (clipped * env)` would be a different signal, and
// every exact expectation in tests/test_vapoly.cpp would start drifting by one ulp at a time.

TEST(va_the_fused_tail_is_bit_exact_against_the_three_passes_it_replaced) {
    // Values that exercise every part of it: inside the soft clip's linear region, past its
    // +-1.5 clamp in both directions, exact zeros, and an envelope that is not monotone.
    constexpr int n = 16;
    const float source[n] = {0.0f,   0.25f,  -0.25f, 0.9f,  -0.9f,  1.4f,   -1.4f, 3.0f,
                             -3.0f,  1e-7f,  -1e-7f, 0.5f,  0.125f, -0.75f, 1.0f,  -1.0f};
    const float env[n] = {0.0f,  0.1f,  0.35f, 0.7f, 1.0f,  0.95f, 0.6f,  0.4f,
                          0.25f, 0.15f, 0.08f, 0.9f, 0.45f, 0.3f,  0.55f, 0.02f};

    // Three drives and three gain ramps, including a ramp that goes DOWN and one that does not
    // move at all -- the case where a slice must stay exact rather than merely close.
    const float drives[] = {1.0f, 0.37f, 2.5f};
    const float gains[] = {1.0f, 0.0f, 0.6f};
    const float steps[] = {0.0f, 0.0625f, -0.03f};

    for (int d = 0; d < 3; d++) {
        for (int r = 0; r < 3; r++) {
            // The reference: exactly what va.cpp used to do, in exactly that order, with the
            // Enaga functions themselves rather than a copy of their bodies.
            float work[n];
            float reference[n];
            for (int i = 0; i < n; i++) {
                work[i] = source[i];
                reference[i] = float(i) * 0.5f - 2.0f;   // a bus with something already in it
            }
            float scratch[n];
            for (int i = 0; i < n; i++) scratch[i] = env[i];

            enaga_soft_clip_buffer(work, n, drives[d]);
            enaga_multiply(work, scratch, n);
            float gain = gains[r];
            for (int i = 0; i < n; i++) {
                reference[i] += gain * work[i];
                gain += steps[r];
            }

            // And the fused pass, from the same inputs into the same starting bus.
            float fused[n];
            for (int i = 0; i < n; i++) fused[i] = float(i) * 0.5f - 2.0f;
            strata_va_tail(fused, source, env, n, drives[d], gains[r], steps[r]);

            for (int i = 0; i < n; i++) {
                CHECK(fused[i] == reference[i]);
            }
        }
    }
}

TEST(va_the_fused_tail_leaves_its_input_alone) {
    // The other half of the saving: `work` is read once instead of being written and read back
    // twice. A kernel that modified it in place would still sound identical for one voice and
    // would quietly corrupt the slice buffer VA POLY's six voices SHARE (dsp/vapoly.hpp) --
    // the next voice would clip and envelope the previous voice's output.
    constexpr int n = 8;
    const float source[n] = {0.3f, -0.6f, 2.0f, 0.0f, -2.0f, 0.45f, -0.1f, 1.2f};
    const float env[n] = {1.0f, 0.5f, 0.25f, 0.75f, 0.9f, 0.2f, 0.6f, 0.4f};

    float work[n];
    float envelope[n];
    for (int i = 0; i < n; i++) {
        work[i] = source[i];
        envelope[i] = env[i];
    }
    float out[n] = {};
    strata_va_tail(out, work, envelope, n, 1.8f, 0.4f, 0.01f);

    for (int i = 0; i < n; i++) {
        CHECK(work[i] == source[i]);
        CHECK(envelope[i] == env[i]);
    }

    // And a zero-length slice is a no-op rather than a read of out[-1]: `render_slot` cuts a
    // slice short at a trig's frame, and a trig on frame 0 of a block makes that cut zero wide.
    float untouched[n];
    for (int i = 0; i < n; i++) untouched[i] = out[i];
    strata_va_tail(out, work, envelope, 0, 1.0f, 1.0f, 0.0f);
    for (int i = 0; i < n; i++) CHECK(out[i] == untouched[i]);
}

// --- the shared filter-coefficient cache ------------------------------------------------------
//
// The voices of one machine share `g` and `k`, which they can because the voice's filter does
// not track the key: nothing in that derivation depends on the note (dsp/va.hpp, VaFilterCache).
// docs/BUDGET.md has what it saves; these hold it to being the SAME numbers.

TEST(va_the_filter_cache_finds_only_an_exact_match) {
    VaFilterCache cache;
    CHECK_EQ(cache.count, 0);
    CHECK_EQ(cache.find(0.5f, false, 0.0f), -1);

    cache.add(0.5f, false, 0.0f, 0.25f, 1.5f);
    cache.add(0.5f, true, 0.0f, 0.40f, 1.1f);          // the same envelope, accented: a DIFFERENT entry
    CHECK_EQ(cache.count, 2);
    CHECK_EQ(cache.find(0.5f, false, 0.0f), 0);
    CHECK_EQ(cache.find(0.5f, true, 0.0f), 1);

    // By exact equality, which is the point: a key that is one ulp away is a different filter
    // setting and must miss rather than hand back a coefficient nobody computed.
    const float nearly = 0.5f + 6e-8f;
    CHECK(nearly != 0.5f);
    CHECK_EQ(cache.find(nearly, false, 0.0f), -1);
    CHECK_EQ(cache.find(0.4999999f, false, 0.0f), -1);

    CHECK_NEAR(cache.entries[cache.find(0.5f, false, 0.0f)].g, 0.25f, 1e-9);
    CHECK_NEAR(cache.entries[cache.find(0.5f, true, 0.0f)].k, 1.1f, 1e-9);

    // A full cache stops storing rather than evicting or running off the end: a miss then costs
    // what it always cost.
    for (int i = 0; i < 20; i++) cache.add(float(i) + 10.0f, false, 0.0f, 1.0f, 1.0f);
    CHECK_EQ(cache.count, VaFilterCache::kEntries);
    CHECK_EQ(cache.find(10.0f, false, 0.0f), 2);                   // the first few did get in
    CHECK_EQ(cache.find(19.0f, false, 0.0f), -1);                  // and the rest did not

    cache.clear();
    CHECK_EQ(cache.count, 0);
    CHECK_EQ(cache.find(0.5f, false, 0.0f), -1);
}

TEST(va_a_cached_coefficient_is_bit_identical_to_a_computed_one) {
    // Three voices in the same state. The first fills the cache, the second reads it back, and
    // the third computes its own with no cache at all. Two and three must agree BIT FOR BIT --
    // not nearly -- because that is the only thing that makes the sharing safe: a hit is the
    // same number the voice would have arrived at, so the chord does not drift voice by voice.
    constexpr int n = VaVoice::kControl;
    const TrackParams p = patch();
    const VaSettings settings = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);

    VaVoice filler, cached, computed;
    VaVoice *all[3] = {&filler, &cached, &computed};
    for (int i = 0; i < 3; i++) {
        all[i]->reset();
        all[i]->seed(0x51F3A27Du);           // the SAME noise stream, so only the filter differs
        all[i]->set_pitch(60.0f);
        all[i]->set_target(60.0f);
        all[i]->set_note(100.0f / 127.0f, false, false);
        all[i]->gate_on();
    }

    VaFilterCache cache;
    float work[n];
    float env[n];
    float out_filler[n] = {};
    float out_cached[n] = {};
    float out_computed[n] = {};

    // Several slices, so the cache is exercised across more than one envelope value and the
    // voices' filter and oscillator state carries forward exactly as it does in a block.
    for (int slice = 0; slice < 6; slice++) {
        for (int i = 0; i < n; i++) {
            out_filler[i] = 0.0f;
            out_cached[i] = 0.0f;
            out_computed[i] = 0.0f;
        }
        filler.run(settings, out_filler, n, work, env, &cache);
        cached.run(settings, out_cached, n, work, env, &cache);
        computed.run(settings, out_computed, n, work, env, nullptr);

        for (int i = 0; i < n; i++) {
            CHECK(out_cached[i] == out_computed[i]);
            // And the filler, which computed the same values first, matches them too -- so this
            // is one signal three ways and not two that happen to agree.
            CHECK(out_filler[i] == out_computed[i]);
        }
    }

    // The cache really was used: six slices of one envelope path is six distinct values, and
    // eight entries is one block's worth, so the filler filled it and `cached` read it.
    CHECK(cache.count > 0);
    CHECK(cache.count <= VaFilterCache::kEntries);
}

TEST(va_cached_oscillator_increments_are_bit_identical_to_computed_ones) {
    // dsp/va.cpp computes the oscillators' dt and 1/dt only when the pitch has moved. Before
    // every slice a copy of the voice is told to forget them, so it computes them afresh; the
    // two must agree bit for bit through a held note (every step a hit) and a glide (every step
    // a miss), and through a glide that arrives and holds again.
    constexpr int n = VaVoice::kControl;
    const TrackParams p = patch();
    VaSettings settings = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);
    settings.glide_coef = 0.2f;                 // a glide that arrives within the test

    VaVoice voice;
    voice.reset();
    voice.seed(0x51F3A27Du);
    voice.set_pitch(48.0f);
    voice.set_target(48.0f);
    voice.set_note(100.0f / 127.0f, false, false);
    voice.gate_on();

    float work[n];
    float env[n];
    int compared = 0;
    float before_last = 0.0f;
    for (int slice = 0; slice < 120; slice++) {
        if (slice == 119) before_last = voice.pitch();
        if (slice == 30) voice.set_target(60.0f);   // glide up, then hold
        VaVoice fresh = voice;
        fresh.forget_increments();
        float out_cached[n] = {};
        float out_fresh[n] = {};
        voice.run(settings, out_cached, n, work, env, nullptr);
        fresh.run(settings, out_fresh, n, work, env, nullptr);
        for (int i = 0; i < n; i++) {
            CHECK(out_cached[i] == out_fresh[i]);
            compared++;
        }
    }
    CHECK_EQ(compared, 120 * n);
    // The glide settled -- a one-pole stops moving once its step is under half an ulp -- so the
    // last slices were hits, and the glide before them misses: both paths were compared.
    CHECK(voice.pitch() == before_last);
    CHECK(voice.pitch() > 59.99f);
}

TEST(va_an_accented_voice_does_not_read_an_unaccented_voices_coefficients) {
    // The accent is part of the key because it moves both the cutoff and the resonance. A cache
    // that keyed on the envelope alone would hand an accented voice the plain voice's filter --
    // audible, and exactly the kind of bug a shared cache invites.
    constexpr int n = VaVoice::kControl;
    const TrackParams p = patch();
    const VaSettings settings = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);

    VaVoice plain, accented, accented_alone;
    VaVoice *all[3] = {&plain, &accented, &accented_alone};
    for (int i = 0; i < 3; i++) {
        all[i]->reset();
        all[i]->seed(0x7A31C95Fu);
        all[i]->set_pitch(60.0f);
        all[i]->set_target(60.0f);
        all[i]->set_note(100.0f / 127.0f, i > 0, false);     // the first plain, the others accented
        all[i]->gate_on();
    }

    VaFilterCache cache;
    float work[n];
    float env[n];
    float out_plain[n] = {};
    float out_accented[n] = {};
    float out_alone[n] = {};

    plain.run(settings, out_plain, n, work, env, &cache);            // fills, unaccented
    accented.run(settings, out_accented, n, work, env, &cache);      // must MISS and compute
    accented_alone.run(settings, out_alone, n, work, env, nullptr);

    for (int i = 0; i < n; i++) CHECK(out_accented[i] == out_alone[i]);
    CHECK_EQ(cache.count, 2);                                        // two keys, not one
}

// --- release(note): KEYS mode letting a key go --------------------------------------------------

TEST(va_releasing_the_sounding_note_is_a_release_and_another_note_is_ignored) {
    const TrackParams p = patch();
    constexpr int kHeld = 12;
    const int blocks = blocks_for(1.0f);
    float *buffers[2] = {g_a, g_b};
    for (int pass = 0; pass < 2; pass++) {
        VaMono va;
        va.init(kRate);
        va.prepare(p);
        va.trigger(hit(60));
        clear(buffers[pass], blocks * kBlk);
        render(va, p, buffers[pass], kHeld);
        if (pass == 0) va.release_all(); else va.release(60);
        render(va, p, buffers[pass] + kHeld * kBlk, blocks - kHeld);
    }
    bool same = true;
    for (int i = 0; i < blocks * kBlk; i++) same = same && g_a[i] == g_b[i];
    CHECK(same);

    // A key that is not the sounding note (the voice moved on to another) changes nothing.
    for (int pass = 0; pass < 2; pass++) {
        VaMono va;
        va.init(kRate);
        va.prepare(p);
        va.trigger(hit(60));
        clear(buffers[pass], blocks * kBlk);
        render(va, p, buffers[pass], kHeld);
        if (pass == 1) va.release(55);
        render(va, p, buffers[pass] + kHeld * kBlk, blocks - kHeld);
    }
    same = true;
    for (int i = 0; i < blocks * kBlk; i++) same = same && g_a[i] == g_b[i];
    CHECK(same);
}

TEST(va_a_note_released_before_its_frame_does_not_hang) {
    // As for the sampler: a press and release inside one block is not something the key scan
    // delivers; what matters is that the voice is let go.
    TrackParams p = patch();
    VaMono va;
    va.init(kRate);
    va.prepare(p);
    va.trigger(hit(60, 100, false, false, 40));
    va.release(60);
    const int blocks = blocks_for(1.9f);
    clear(g_a, blocks * kBlk);
    const int n = render(va, p, g_a, blocks);
    CHECK(peak(g_a + n - 8 * kBlk, 8 * kBlk) < 1e-4f);
    CHECK(!va.active());
}

TEST(va_a_choked_voice_fades_out_and_stops) {
    constexpr int n = VaVoice::kControl;
    const TrackParams p = patch();
    const VaSettings settings = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);
    VaVoice voice;
    voice.reset();
    voice.set_pitch(48.0f);
    voice.set_target(48.0f);
    voice.set_note(1.0f, false, false);
    voice.gate_on();
    float work[n];
    float env[n];
    float out[n];
    // Well into the note; its level is the peak over the last 32 slices, more than a period of
    // the sub (367 samples), since one 16-sample slice can land anywhere in the waveform.
    float before = 0.0f;
    for (int slice = 0; slice < 72; slice++) {
        clear(out, n);
        voice.run(settings, out, n, work, env, nullptr);
        const float p = peak(out, n);
        if (slice >= 40 && p > before) before = p;
    }
    CHECK(voice.sounding());
    CHECK(before > 0.05f);

    voice.choke();
    CHECK(voice.choking());
    float fade[VaVoice::kChokeFrames];
    clear(fade, VaVoice::kChokeFrames);
    for (int at = 0; at < VaVoice::kChokeFrames; at += n) {
        voice.run(settings, fade + at, n, work, env, nullptr);
    }
    // Faded, not cut: the last slice is far quieter than the note, and then it is over.
    CHECK(peak(fade + VaVoice::kChokeFrames - n, n) < 0.3f * before);
    CHECK(!voice.sounding());
    CHECK(!voice.choking());

    // And a choked voice taken for a new note is a new note, not a fade.
    voice.gate_on();
    voice.run(settings, out, n, work, env, nullptr);
    voice.choke();
    voice.gate_on();
    CHECK(!voice.choking());
}

// The fused back half (dsp/valoops.ti.c, strata_va_back) against the three passes it replaced,
// with the Enaga functions themselves as the reference: every filter mode, every envelope stage,
// and slices in which the envelope changes stage (attack peaks into decay, decay settles into
// sustain or, with sustain 0, ends idle, release reaches zero and goes idle) -- the flags carried
// through the loop are the part most easily got subtly wrong. Compared with memcmp, so even a -0.0
// for a 0.0 fails. The envelope's reference is enaga_envelope_step: since Enaga 0.6.0,
// enaga_envelope_render computes a stage eight steps at a time, within about 1e-5 of the steps.
TEST(va_the_fused_back_half_is_bit_exact_against_filter_envelope_and_tail) {
    constexpr int kN = 16;
    enaga_svf_coefficients c1, c2;
    {
        const float g = 0.35f;
        const float a1 = enaga_reciprocal(1.0f + g * (g + 1.0f));
        c1 = {a1, g * a1, g * g * a1, 1.0f};
        const float b1 = enaga_reciprocal(1.0f + g * (g + 0.1f));
        c2 = {b1, g * b1, g * g * b1, 0.1f};    // resonant: the soft clip gets pushed
    }
    // Fast enough that each stage boundary falls inside one 16-sample slice somewhere.
    const enaga_envelope_shape shapes[] = {{0.3f, 0.2f, 0.0f, 0.25f, 0}, {0.05f, 0.01f, 0.4f, 0.02f, 0}};
    const int starts[] = {ENAGA_ENV_ATTACK, ENAGA_ENV_DECAY, ENAGA_ENV_SUSTAIN, ENAGA_ENV_RELEASE,
                          ENAGA_ENV_IDLE};
    const float levels[] = {0.0f, 0.9f, 0.4f, 0.03f};

    int compared = 0;
    // DRV off (Enaga's filter alone) and on (strata_va_drive_filter's input clip in front).
    const float pres[] = {0.0f, 2.2f};
    for (const float pre : pres) {
    const float inv_pre = pre > 0.0f ? 1.0f / pre : 0.0f;
    for (int mode = STRATA_VA_LP24; mode <= STRATA_VA_HP12; mode++) {
        for (const enaga_envelope_shape &shape : shapes) {
            for (int start : starts) {
                for (float level : levels) {
                    enaga_svf ra{0.01f, -0.02f}, rb{0.2f, 0.1f}, fa = ra, fb = rb;
                    enaga_envelope ramp{start, level, 0}, famp = ramp;
                    float rbus[kN], fbus[kN];
                    for (int i = 0; i < kN; i++) rbus[i] = fbus[i] = 0.25f - float(i) * 0.03f;
                    uint32_t seed = 0xC0FFEEu + uint32_t(mode * 131 + start * 7);
                    float gain = 0.2f;
                    // Twelve slices of different lengths through one voice: state carries.
                    for (int slice = 0; slice < 12; slice++) {
                        const int n = 1 + (slice * 5) % kN;
                        float work[kN], ref_work[kN], env[kN];
                        for (int i = 0; i < n; i++) {
                            work[i] = enaga_bipolar(enaga_xorshift(&seed)) * 1.7f;
                            ref_work[i] = work[i];
                        }
                        const float step = (slice % 3 == 0 ? -0.01f : 0.004f);
                        // The reference: va.cpp's three passes, through Enaga's own functions.
                        if (pre > 0.0f) {
                            strata_va_drive_filter(ref_work, n, mode, &ra, &c1, &rb, &c2, pre,
                                                   inv_pre);
                        } else if (mode == STRATA_VA_LP24) {
                            enaga_svf_cascade(&ra, &c1, &rb, &c2, ENAGA_SVF_LOW, ref_work, ref_work,
                                              n);
                        } else {
                            enaga_svf_process(&rb, &c2, mode - STRATA_VA_LP12, ref_work, ref_work,
                                              n);
                        }
                        for (int i = 0; i < n; i++) env[i] = enaga_envelope_step(&ramp, &shape);
                        strata_va_tail(rbus, ref_work, env, n, 1.3f, gain, step);
                        // The fused kernel.
                        strata_va_back(fbus, work, n, mode, &fa, &c1, &fb, &c2, pre, inv_pre,
                                       &famp, &shape, 1.3f, gain, step);
                        gain += step * float(n);

                        CHECK(std::memcmp(rbus, fbus, sizeof rbus) == 0);
                        CHECK(std::memcmp(&ra, &fa, sizeof ra) == 0);
                        CHECK(std::memcmp(&rb, &fb, sizeof rb) == 0);
                        CHECK_EQ(famp.stage, ramp.stage);
                        CHECK(std::memcmp(&famp.level, &ramp.level, sizeof(float)) == 0);
                        compared++;
                    }
                }
            }
        }
    }
    }
    CHECK_EQ(compared, 2 * 4 * 2 * 5 * 4 * 12);
}

// VA MONO's saturating filter (dsp/valoops.ti.c, strata_va_back_sat).
namespace {

// A held envelope at 1, a unit output gain and no drive: what comes out is the filter.
float sat_peak(bool sat, int mode, float k, float amplitude, float *out, int n) {
    const float g = 0.12f;      // about 1.8 kHz
    const float a1 = enaga_reciprocal(1.0f + g * (g + 1.0f));
    const enaga_svf_coefficients c1 = {a1, g * a1, g * g * a1, 1.0f};
    const float b1 = enaga_reciprocal(1.0f + g * (g + k));
    const enaga_svf_coefficients c2 = {b1, g * b1, g * g * b1, k};
    const enaga_envelope_shape shape = {0.5f, 0.0f, 1.0f, 0.1f, 0};
    enaga_svf a{0.0f, 0.0f}, b{0.0f, 0.0f};
    enaga_envelope amp{ENAGA_ENV_SUSTAIN, 1.0f, 0};
    float peak = 0.0f;
    float phase = 0.0f;
    for (int i = 0; i < n; i += 16) {
        float work[16];
        for (int j = 0; j < 16; j++) {
            // A saw at the filter's corner, so the resonance is fed at its own frequency.
            phase += 1800.0f / 48000.0f;
            phase -= phase >= 1.0f ? 1.0f : 0.0f;
            work[j] = amplitude * (2.0f * phase - 1.0f);
            out[i + j] = 0.0f;
        }
        if (sat) {
            strata_va_back_sat(out + i, work, 16, mode, &a, &c1, &b, &c2, 0.0f, 0.0f, &amp, &shape,
                               0.01f, 100.0f, 0.0f, 1.0f);
        } else {
            strata_va_back(out + i, work, 16, mode, &a, &c1, &b, &c2, 0.0f, 0.0f, &amp, &shape,
                           0.01f, 100.0f, 0.0f);
        }
        for (int j = 0; j < 16; j++) {
            const float v = out[i + j] < 0.0f ? -out[i + j] : out[i + j];
            if (i > n / 2 && v > peak) peak = v;
        }
    }
    return peak;
}

}  // namespace

TEST(va_the_saturating_filter_is_the_linear_one_while_it_is_quiet) {
    // Under a tenth of full scale the clip on the state is the identity to a part in a thousand,
    // so a soft or unresonant voice hears the filter it always had.
    static float linear[4800], sat[4800];
    for (int mode = STRATA_VA_LP24; mode <= STRATA_VA_HP12; mode++) {
        sat_peak(false, mode, 1.0f, 0.05f, linear, 4800);
        sat_peak(true, mode, 1.0f, 0.05f, sat, 4800);
        float worst = 0.0f, size = 0.0f;
        for (int i = 0; i < 4800; i++) {
            const float d = linear[i] - sat[i], v = linear[i];
            worst = (d < 0.0f ? -d : d) > worst ? (d < 0.0f ? -d : d) : worst;
            size = (v < 0.0f ? -v : v) > size ? (v < 0.0f ? -v : v) : size;
        }
        CHECK(size > 0.01f);
        CHECK(worst < 0.01f * size);
    }
}

TEST(va_the_saturating_filter_compresses_a_loud_resonance) {
    // A resonant low-pass fed at its corner: the linear filter's peak is the input times Q,
    // whatever the level. The saturating one gives the same at a whisper and much less of it
    // when driven, and its band-pass memory never passes the clip's ceiling.
    static float linear[9600], sat[9600];
    const float k = 0.1f;       // Q of 10
    const float quiet_linear = sat_peak(false, STRATA_VA_LP12, k, 0.01f, linear, 9600);
    const float quiet_sat = sat_peak(true, STRATA_VA_LP12, k, 0.01f, sat, 9600);
    CHECK(quiet_sat > 0.95f * quiet_linear);
    const float loud_linear = sat_peak(false, STRATA_VA_LP12, k, 0.8f, linear, 9600);
    const float loud_sat = sat_peak(true, STRATA_VA_LP12, k, 0.8f, sat, 9600);
    CHECK(loud_linear > 60.0f * quiet_linear);          // linear: 80 times the input, 80 times out
    CHECK(loud_sat < 0.6f * loud_linear);               // saturating: it gives way
    CHECK(loud_sat > 0.8f);                             // but it is still a resonant peak
    for (int i = 0; i < 9600; i++) CHECK(sat[i] == sat[i]);
}

TEST(va_only_va_mono_has_the_saturating_filter) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, 64);
    VaMono mono;
    mono.init(48000.0f);
    mono.prepare(p);
    CHECK(mono.settings().filter_sat);
    VaMono wave;
    wave.set_wave(true);
    wave.init(48000.0f);
    wave.prepare(p);
    CHECK(!wave.settings().filter_sat);
    CHECK(!VaSettings::make(p, 48000.0f, 1.0f / 48000.0f).filter_sat);   // what VA POLY shares
}

// The saturating filter gives way at the same level whatever the cutoff (dsp/va.cpp, kSatRefG).
// A clip on the band-pass memory every sample damps in proportion to the samples a cycle, so at a
// low cutoff it took far more of the resonance than at a high one, at the same level: a line's
// squelch went as its sweep came down, whatever RES said.
namespace {

// The voice's band-pass, a saw with its fourth harmonic on the cutoff, RES 80, held: the RMS of
// the last half second, saturating over linear, in dB. By scale the linear filter gives the same
// level at every cutoff, so any difference between two cutoffs is the clip's.
float sat_ratio_db(uint8_t cut, float note) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, 64);
    p.set(1, 100);                                  // BP12: the output is the resonance
    p.set(2, cut);
    p.set(3, 80);
    p.set(8, 127);
    p.set(9, 0);                                    // no sweep: the cutoff stays put
    p.set(page_first(Page::asr) + 1, 127);          // SUS: held
    for (int i = 0; i < 4; i++) p.set(page_first(Page::osc) + i, 0);   // one saw, no sub, no DRV
    VaSettings s = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);
    double sum[2] = {0.0, 0.0};
    static float out[16], work[16], env[16];
    for (int sat = 0; sat < 2; sat++) {
        s.filter_sat = sat == 1;
        VaVoice v;
        v.reset();
        v.set_note(1.0f, false, false);
        v.set_target(note);
        v.set_pitch(note);
        v.gate_on();
        for (int i = 0; i < 48000; i += 16) {
            for (float &x : out) x = 0.0f;
            v.run(s, out, 16, work, env);
            if (i >= 24000) for (float x : out) sum[sat] += double(x) * double(x);
        }
    }
    return 10.0f * enaga::dsp::log10(float(sum[1] / sum[0]));
}

}  // namespace

TEST(va_the_saturating_filter_gives_way_at_one_level_at_every_cutoff) {
    // CUT 47 is 303 Hz and 107 4.78 kHz, 47.7 semitones apart; each note has its fourth harmonic
    // on its cutoff. With the clip at a full share every sample: -7.0 dB at 303 Hz, -2.1 at
    // 4.78 kHz.
    const float low = sat_ratio_db(47, 38.57f);
    const float high = sat_ratio_db(107, 86.29f);
    CHECK(low < 0.0f);                  // it still saturates
    CHECK(high < 0.0f);
    CHECK(low - high < 1.0f && high - low < 1.0f);
}

// --- DRF, the ANLG page's drift (dsp/va.cpp, kDriftMax) --------------------------------------

namespace {

// The pitch of a nearly pure tone, in cents against `hz`, over windows of `window` samples:
// upward zero crossings found to a fraction of a sample by linear interpolation, then the cycles
// between a window's first and last crossing over the time they took. Returns the windows filled.
int pitch_trace(const float *x, int n, int window, float hz, float *cents, int most) {
    int filled = 0;
    for (int w = 0; w < most && (w + 1) * window <= n; w++) {
        float first = -1.0f, last = -1.0f;
        int cycles = -1;
        for (int i = w * window + 1; i < (w + 1) * window; i++) {
            if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
                const float at = float(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
                if (first < 0.0f) first = at;
                last = at;
                cycles++;
            }
        }
        if (cycles < 2) break;
        const float measured = float(cycles) * kRate / (last - first);
        cents[filled++] = 1200.0f * enaga::dsp::log2(measured / hz);
    }
    return filled;
}

// A saw with no sub, the 24 dB low-pass just over its fundamental: close enough to a sine that
// its zero crossings are its period's.
TrackParams drift_patch(uint8_t drf) {
    TrackParams p = patch();
    p.set(kMod, kLp24);
    p.set(kCut, 50);                  // 35 Hz x 2^(8.42 x 50/127) = 350 Hz
    p.set(kOscFirst + 2, 0);          // no sub
    p.set(kScnFirst, drf);
    return p;
}

float spread(const float *x, int n) {
    float lo = x[0], hi = x[0];
    for (int i = 1; i < n; i++) {
        lo = x[i] < lo ? x[i] : lo;
        hi = x[i] > hi ? x[i] : hi;
    }
    return hi - lo;
}

}  // namespace

TEST(va_drf_0_holds_the_pitch_and_up_it_wanders_a_few_cents_slowly) {
    const int blocks = blocks_for(1.9f);
    const int from = int(0.1f * kRate);
    const int window = int(0.1f * kRate);
    const float hz = 440.0f * enaga::dsp::semitones(60.0f - 69.0f);
    float still[18], low[18], high[18];
    int counts[3] = {};
    const uint8_t knobs[3] = {0, 50, 127};
    float *traces[3] = {still, low, high};
    for (int k = 0; k < 3; k++) {
        const TrackParams p = drift_patch(knobs[k]);
        VaMono va;
        va.init(kRate);
        va.prepare(p);
        va.trigger(hit(60));
        clear(g_a, blocks * kBlk);
        render(va, p, g_a, blocks);
        CHECK_NEAR(va.settings().drift, 0.010f * float(knobs[k]) / 127.0f, 1e-6f);
        counts[k] = pitch_trace(g_a + from, blocks * kBlk - from, window, hz, traces[k], 18);
        CHECK_EQ(counts[k], 18);
    }
    // In tune at 0 (the noise and the window's ends move a crossing by a fraction of a sample).
    CHECK(spread(still, 18) < 0.6f);
    for (int w = 0; w < 18; w++) CHECK(still[w] < 0.5f && still[w] > -0.5f);
    // DRF 50: a few cents of wander, as an old polysynth's tuning; 127 more, never a detune.
    CHECK(spread(low, 18) > 1.2f && spread(low, 18) < 6.0f);      // 2.7 when written
    CHECK(spread(high, 18) > 3.5f && spread(high, 18) < 15.0f);   // 6.7
    CHECK(spread(high, 18) > spread(low, 18));
    // Slowly: a tenth of a second moves the pitch by much less than the whole wander, so it is a
    // drift and not a vibrato.
    float step = 0.0f;
    for (int w = 1; w < 18; w++) {
        const float d = high[w] - high[w - 1];
        step = d > step ? d : (-d > step ? -d : step);
    }
    CHECK(step < 0.6f * spread(high, 18));
}

TEST(va_drf_restarts_its_path_with_each_note_so_a_pattern_repeats) {
    // Two hits of the same note, each from silence, on the same voice: the same wander. The
    // noise stream has moved on between them, so the pitch is compared, not the samples.
    const TrackParams p = drift_patch(127);
    const int blocks = blocks_for(0.8f);
    const int window = int(0.1f * kRate);
    const int from = int(0.05f * kRate);
    const float hz = 440.0f * enaga::dsp::semitones(60.0f - 69.0f);
    VaMono va;
    va.init(kRate);
    float first[7], second[7], other[7];
    for (float *trace : {first, second}) {
        va.prepare(p);
        va.trigger(hit(60));
        clear(g_a, blocks * kBlk);
        render(va, p, g_a, blocks);
        CHECK_EQ(pitch_trace(g_a + from, blocks * kBlk - from, window, hz, trace, 7), 7);
        // Let it die away, so the next hit starts from silence.
        va.kill_all();
        clear(g_b, kCapture);
        render(va, p, g_b, blocks_for(0.1f));
        CHECK(!va.active());
    }
    for (int w = 0; w < 7; w++) CHECK_NEAR(first[w], second[w], 0.3f);
    // Another note takes another path.
    va.prepare(p);
    va.trigger(hit(62));
    clear(g_a, blocks * kBlk);
    render(va, p, g_a, blocks);
    CHECK_EQ(pitch_trace(g_a + from, blocks * kBlk - from, window,
                         440.0f * enaga::dsp::semitones(62.0f - 69.0f), other, 7), 7);
    float apart = 0.0f;
    for (int w = 0; w < 7; w++) {
        const float d = other[w] - first[w];
        apart = d > apart ? d : (-d > apart ? -d : apart);
    }
    CHECK(apart > 0.5f);
}

// Hard sync restarts OSC 2 part way through a cycle, so the synced wave's mean is not 0; the
// voice takes the known offset out (dsp/va.cpp, strata_va_fill). Without it a saw synced at
// 1.49 times OSC 1 sat 12.7 dB under the voice's RMS as DC, which the low-pass passes and the
// envelope turns into a thump at each note's start and end.
namespace {

// The voice held, filter open, no sweep: its mean over its RMS, in dB, over the second half second.
float sync_dc_db(uint8_t wav, uint8_t os2) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, 64);
    p.set(1, 70);                                   // LP12
    p.set(2, 110);                                  // open: about 5.5 kHz
    p.set(3, 0);
    p.set(8, 127);
    p.set(9, 0);
    p.set(page_first(Page::asr) + 1, 127);          // SUS: held
    p.set(page_first(Page::osc) + 0, wav);
    p.set(page_first(Page::osc) + 1, os2);          // 64-127: OSC 2 synced
    p.set(page_first(Page::osc) + 2, 0);
    p.set(page_first(Page::osc) + 3, 0);
    const VaSettings s = VaSettings::make(p, 48000.0f, 1.0f / 48000.0f);
    VaVoice v;
    v.reset();
    v.set_note(1.0f, false, false);
    v.set_target(48.0f);
    v.set_pitch(48.0f);
    v.gate_on();
    static float out[16], work[16], env[16];
    double sum = 0.0, sq = 0.0;
    int count = 0;
    for (int i = 0; i < 48000; i += 16) {
        for (float &x : out) x = 0.0f;
        v.run(s, out, 16, work, env);
        if (i < 24000) continue;
        for (float x : out) {
            sum += double(x);
            sq += double(x) * double(x);
            count++;
        }
    }
    const double mean = sum / count, rms2 = sq / count;
    return 10.0f * enaga::dsp::log10(float(mean * mean / rms2));
}

}  // namespace

TEST(va_hard_sync_leaves_no_dc) {
    CHECK(sync_dc_db(0, 82) < -40.0f);      // a saw synced at 1.49 times OSC 1
    CHECK(sync_dc_db(0, 110) < -40.0f);     // and at 2.75
    CHECK(sync_dc_db(40, 100) < -40.0f);    // a square at 2.21
    CHECK(sync_dc_db(0, 0) < -40.0f);       // and the unsynced voice, as it was
}

TEST(va_the_saturating_filters_state_stays_within_the_clip_at_every_share) {
    // VA_SAT scales the clip's cubic by `sat` (the cutoff's share) and clamps what it scales, so
    // however hard a resonance is fed and however low the share, the band-pass memory stops at
    // 1.5 - sat / 2: a low cutoff's clip is gentler, never unbounded.
    const float g = 0.05f;
    const float a1 = enaga_reciprocal(1.0f + g * (g + 1.0f));
    const enaga_svf_coefficients c1 = {a1, g * a1, g * g * a1, 1.0f};
    const float k = 0.02f;      // Q of 50
    const float b1 = enaga_reciprocal(1.0f + g * (g + k));
    const enaga_svf_coefficients c2 = {b1, g * b1, g * g * b1, k};
    enaga_envelope_shape shape{};
    shape.attack = 0.5f;
    shape.sustain = 1.0f;
    shape.release = 0.1f;
    const float shares[] = {0.05f, 0.2f, 0.5f, 1.0f};
    for (const float sat : shares) {
        for (int mode = STRATA_VA_LP24; mode <= STRATA_VA_HP12; mode++) {
            enaga_svf a{0.0f, 0.0f}, b{0.0f, 0.0f};
            enaga_envelope amp{};
            amp.stage = ENAGA_ENV_SUSTAIN;
            amp.level = 1.0f;
            float phase = 0.0f, worst = 0.0f;
            for (int block = 0; block < 600; block++) {
                float work[16], out[16] = {};
                for (int j = 0; j < 16; j++) {
                    phase += 760.0f / 48000.0f;     // about the corner
                    phase -= phase >= 1.0f ? 1.0f : 0.0f;
                    work[j] = 4.0f * (2.0f * phase - 1.0f);
                }
                strata_va_back_sat(out, work, 16, mode, &a, &c1, &b, &c2, 0.0f, 0.0f, &amp, &shape,
                                   0.01f, 1.0f, 0.0f, sat);
                const float s = b.s1 < 0.0f ? -b.s1 : b.s1;
                worst = s > worst ? s : worst;
                for (int j = 0; j < 16; j++) CHECK(out[j] == out[j]);
            }
            CHECK(worst <= 1.5f - 0.5f * sat + 1e-5f);
        }
    }
}
