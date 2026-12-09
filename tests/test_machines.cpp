// KICK, SNARE and HAT: the three drum machines in dsp/.
//
// These test measurable properties rather than sample values -- that a hit sounds, that it dies
// away, that a knob moves what it says it moves -- plus the published constants the machines
// follow (docs/SOUND.md), because a test that pins a reference number is what stops a later
// tidy-up from quietly changing the sound.
#include "check.hpp"

#include <enaga/abi.h>

#include "hat.hpp"
#include "kick.hpp"
#include "snare.hpp"

using namespace strata;

namespace {

constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr int kBlk = int(ENAGA_BLOCK_FRAMES);
constexpr int kCapture = ENAGA_SAMPLE_RATE * 3;      // 3 s, long enough for the longest tail

// Static, because three seconds of audio does not belong on a stack frame.
float g_buffer[kCapture];
float g_other[kCapture];

TrackParams uniform(uint8_t value) {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, value);
    return p;
}

Trig hit(uint8_t note = 60, uint8_t velocity = 100, uint32_t frame = 0, bool accent = false) {
    Trig t;
    t.note = note;
    t.velocity = velocity;
    t.frame = frame;
    t.accent = accent;
    return t;
}

void clear(float *x, int n) {
    for (int i = 0; i < n; i++) x[i] = 0.0f;
}

void fill(float *x, int n, float value) {
    for (int i = 0; i < n; i++) x[i] = value;
}

// Render `blocks` blocks of 64 frames, re-reading the parameters each block exactly as audio()
// does. The buffer is the caller's to clear.
int render_blocks(Machine &m, const TrackParams &p, float *out, int blocks) {
    for (int b = 0; b < blocks; b++) {
        m.prepare(p);
        m.render_add(out + b * kBlk, kBlk);
    }
    return blocks * kBlk;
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

int sign_changes(const float *x, int n) {
    int count = 0;
    for (int i = 1; i < n; i++) {
        if ((x[i - 1] < 0.0f) != (x[i] < 0.0f)) count++;
    }
    return count;
}

// The envelope read as the peak inside short windows: enough for a decaying drum, and it needs
// no filtering or Hilbert transform.
float window_peak(const float *x, int n, int from, int window) {
    if (from + window > n) return 0.0f;
    return peak(x + from, window);
}

// The same for noise, where energy is steadier than the peak.
float window_energy(const float *x, int n, int from, int window) {
    if (from + window > n) return 0.0f;
    return energy(x + from, window);
}

// Where the windowed envelope first falls below `fraction` of its largest value, in samples from
// the start of the signal.
int envelope_falls_below(const float *x, int n, int window, float fraction) {
    float best = 0.0f;
    for (int i = 0; i + window <= n; i += window) {
        const float p = peak(x + i, window);
        if (p > best) best = p;
    }
    const float target = best * fraction;
    for (int i = 0; i + window <= n; i += window) {
        if (peak(x + i, window) < target) return i;
    }
    return n;
}

// Where a given share of the whole signal's energy has arrived, in samples. A steadier measure
// of "how long did that take" than a threshold crossing, because it does not care about the
// shape in between.
int energy_quantile(const float *x, int n, float fraction) {
    const float target = energy(x, n) * fraction;
    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        sum += x[i] * x[i];
        if (sum >= target) return i;
    }
    return n;
}

// A harmonic-content meter that does not care about amplitude or about a slow envelope. A pure
// sampled sinusoid satisfies x[n+1] + x[n-1] == 2 cos(w) x[n] exactly, whatever its amplitude,
// so the energy left in that recurrence -- relative to the signal's own -- is zero for a pure
// sine at `frequency` and grows with every harmonic sitting on top of it. Far more selective
// here than a high-pass would be: the third harmonic of this body is 26 dB down, which no
// cheap filter separates from the fundamental an octave and a half below it.
float harmonic_residual(const float *x, int from, int count, float frequency) {
    const float twice_cosine = 2.0f * enaga::dsp::cos_turns(frequency / kRate);
    float residual = 0.0f;
    float total = 0.0f;
    for (int i = from; i < from + count; i++) {
        const float r = x[i + 1] + x[i - 1] - twice_cosine * x[i];
        residual += r * r;
        total += x[i] * x[i];
    }
    return total > 0.0f ? residual / total : 0.0f;
}

// The three candidate bodies, from the reference's own formulas, so a test can say which one a
// machine is actually making rather than only that two settings differ.
enum class Body { clean_sine, rational_fold, bare_triangle };

void synthesise(float *out, int n, float frequency, Body body) {
    const float dt = frequency / kRate;
    float phase = 0.25f;
    for (int i = 0; i < n; i++) {
        phase += dt;
        phase -= phase >= 1.0f ? 1.0f : 0.0f;
        const float triangle = (phase < 0.5f ? phase : 1.0f - phase) * 4.0f - 1.0f;
        const float magnitude = triangle < 0.0f ? -triangle : triangle;
        switch (body) {
        case Body::clean_sine:
            out[i] = enaga::dsp::sin_turns(phase + 0.75f);
            break;
        case Body::rational_fold:
            out[i] = 2.0f * triangle * enaga::dsp::reciprocal(1.0f + magnitude);
            break;
        case Body::bare_triangle:
            out[i] = triangle;
            break;
        }
    }
}

// Counts how many times the windowed envelope rises back over a threshold: the clap's bursts.
int count_bursts(const float *x, int n, int window, float fraction) {
    float best = 0.0f;
    for (int i = 0; i + window <= n; i += window) {
        const float p = peak(x + i, window);
        if (p > best) best = p;
    }
    const float threshold = best * fraction;
    int bursts = 0;
    bool above = false;
    for (int i = 0; i + window <= n; i += window) {
        const bool now = peak(x + i, window) > threshold;
        if (now && !above) bursts++;
        above = now;
    }
    return bursts;
}

// --- the properties every machine has to have ----------------------------

template <class M>
void silent_until_triggered() {
    M m;
    m.init(kRate);
    const TrackParams p = uniform(64);
    const int n = 8 * kBlk;
    clear(g_buffer, n);
    CHECK(!m.active());
    render_blocks(m, p, g_buffer, 8);
    CHECK(!m.active());
    CHECK_EQ(peak(g_buffer, n), 0.0f);
}

template <class M>
void a_trigger_sounds() {
    M m;
    m.init(kRate);
    const TrackParams p = uniform(64);
    m.prepare(p);
    m.trigger(hit());
    CHECK(m.active());
    const int n = 32 * kBlk;
    clear(g_buffer, n);
    render_blocks(m, p, g_buffer, 32);
    CHECK(m.active());
    CHECK(peak(g_buffer, n) > 0.01f);
}

template <class M>
void decays_back_to_silence() {
    M m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(8, 0);   // the shortest decay every machine has on AMP 8
    m.prepare(p);
    m.trigger(hit());
    const int blocks = 600;   // 800 ms: longer than the shortest tail of any of them
    clear(g_buffer, blocks * kBlk);
    render_blocks(m, p, g_buffer, blocks);
    CHECK(!m.active());
    // The last 16 blocks must be exactly zero: once nothing sounds, render_add adds nothing.
    CHECK_EQ(peak(g_buffer + (blocks - 16) * kBlk, 16 * kBlk), 0.0f);
}

template <class M>
void stays_finite_at_parameter_extremes() {
    for (int extreme = 0; extreme < 2; extreme++) {
        const TrackParams p = uniform(extreme == 0 ? uint8_t(0) : uint8_t(127));
        M m;
        m.init(kRate);
        const int blocks = 400;
        clear(g_buffer, blocks * kBlk);
        // Low, middle and high notes, quiet and loud, accented, and overlapping hits so both
        // voices sound at once and the steal path is taken.
        m.prepare(p);
        m.trigger(hit(24, 1));
        m.trigger(hit(60, 127, 17, true));
        for (int b = 0; b < blocks; b++) {
            if (b == 3) m.trigger(hit(96, 127, 40, true));
            if (b == 4) m.trigger(hit(127, 64));
            if (b == 40) m.trigger(hit(60, 127));
            m.prepare(p);
            m.render_add(g_buffer + b * kBlk, kBlk);
        }
        CHECK(finite_within(g_buffer, blocks * kBlk, 6.0f));
    }
}

template <class M>
void louder_velocity_is_a_louder_peak() {
    const TrackParams p = uniform(64);
    const int blocks = 64;
    float peaks[3] = {};
    const uint8_t velocities[3] = {20, 70, 127};
    for (int i = 0; i < 3; i++) {
        M m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, velocities[i]));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        peaks[i] = peak(g_buffer, blocks * kBlk);
    }
    CHECK(peaks[0] < peaks[1]);
    CHECK(peaks[1] < peaks[2]);
}

template <class M>
void render_add_accumulates() {
    // Two fresh machines, so their noise generators start from the same seed and the only
    // difference between the runs is what was already in the buffer.
    const TrackParams p = uniform(64);
    const int blocks = 24;
    const int n = blocks * kBlk;

    M a;
    a.init(kRate);
    a.prepare(p);
    a.trigger(hit());
    clear(g_buffer, n);
    render_blocks(a, p, g_buffer, blocks);

    M b;
    b.init(kRate);
    b.prepare(p);
    b.trigger(hit());
    fill(g_other, n, 0.25f);
    render_blocks(b, p, g_other, blocks);

    for (int i = 0; i < n; i++) CHECK_NEAR(g_other[i], g_buffer[i] + 0.25f, 1e-6);
}

template <class M>
void kill_all_silences_at_once() {
    M m;
    m.init(kRate);
    const TrackParams p = uniform(64);
    m.prepare(p);
    m.trigger(hit(60, 127));
    clear(g_buffer, 8 * kBlk);
    render_blocks(m, p, g_buffer, 4);
    CHECK(peak(g_buffer, 4 * kBlk) > 0.01f);

    m.kill_all();
    CHECK(!m.active());
    render_blocks(m, p, g_buffer + 4 * kBlk, 4);
    CHECK_EQ(peak(g_buffer + 4 * kBlk, 4 * kBlk), 0.0f);
}

template <class M>
void release_all_lets_the_tail_finish() {
    M m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(8, 100);   // a long decay, so there is a tail to let finish
    m.prepare(p);
    m.trigger(hit(60, 127));
    clear(g_buffer, 64 * kBlk);
    render_blocks(m, p, g_buffer, 4);

    m.release_all();
    CHECK(m.active());   // a one-shot's decay is its release: the tail keeps going
    render_blocks(m, p, g_buffer + 4 * kBlk, 12);
    CHECK(peak(g_buffer + 4 * kBlk, 12 * kBlk) > 0.005f);
    CHECK(m.active());
}

template <class M>
void a_trig_frame_offset_delays_the_hit() {
    M m;
    m.init(kRate);
    const TrackParams p = uniform(64);
    m.prepare(p);
    m.trigger(hit(60, 127, 40));
    clear(g_buffer, kBlk);
    m.render_add(g_buffer, kBlk);
    CHECK_EQ(peak(g_buffer, 40), 0.0f);          // silence up to the trig's frame
    CHECK(peak(g_buffer + 40, kBlk - 40) > 0.0f);
}

template <class M>
void a_long_call_matches_the_same_frames_in_blocks() {
    // render_add must cut a longer call into its own slices rather than overrun a buffer, and
    // the result has to be the same as the caller doing the slicing.
    const TrackParams p = uniform(64);
    const int n = 200;

    M a;
    a.init(kRate);
    a.prepare(p);
    a.trigger(hit());
    clear(g_buffer, n);
    a.render_add(g_buffer, n);

    M b;
    b.init(kRate);
    b.prepare(p);
    b.trigger(hit());
    clear(g_other, n);
    b.render_add(g_other, 64);
    b.render_add(g_other + 64, 64);
    b.render_add(g_other + 128, 64);
    b.render_add(g_other + 192, 8);

    for (int i = 0; i < n; i++) CHECK_NEAR(g_other[i], g_buffer[i], 1e-6);
}

template <class M>
void retriggering_does_not_step_the_waveform() {
    // Both voices busy, then a third hit: the stolen voice is faded rather than cut, so no
    // sample-to-sample jump should be anywhere near full scale.
    M m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(8, 110);   // long decays, so the third hit has to steal a loud voice
    const int blocks = 96;
    clear(g_buffer, blocks * kBlk);
    m.prepare(p);
    m.trigger(hit(60, 127));
    for (int b = 0; b < blocks; b++) {
        if (b == 8) m.trigger(hit(60, 127));
        if (b == 16) m.trigger(hit(60, 127));
        if (b == 24) m.trigger(hit(60, 127));
        m.prepare(p);
        m.render_add(g_buffer + b * kBlk, kBlk);
    }
    const int n = blocks * kBlk;
    float step = 0.0f;
    for (int i = 1; i < n; i++) {
        const float d = g_buffer[i] - g_buffer[i - 1];
        const float a = d < 0.0f ? -d : d;
        if (a > step) step = a;
    }
    // A hat's squares and any noise move fast by nature, so this is a ceiling on a glitch and
    // not a smoothness measure: a hard cut of a loud voice would land well above it.
    CHECK(step < 1.0f);
    CHECK(finite_within(g_buffer, n, 6.0f));
}

template <class M>
void names_are_three_characters_the_font_has() {
    M m;
    m.init(kRate);
    CHECK_EQ(m.used_params(), 8);
    for (int i = 0; i < kParams; i++) {
        const char *name = m.param_name(i);
        CHECK(name != nullptr);
        int length = 0;
        bool legal = true;
        for (const char *c = name; *c != '\0'; c++) {
            length++;
            const bool upper = *c >= 'A' && *c <= 'Z';
            const bool digit = *c >= '0' && *c <= '9';
            if (!upper && !digit && *c != '-') legal = false;
        }
        CHECK_EQ(length, 3);
        CHECK(legal);
    }
    // The pages a machine does not own are blanked, the ones it does are named.
    for (int i = 4; i < 8; i++) CHECK_EQ(m.param_name(i)[0], '-');
    for (int i = 12; i < 16; i++) CHECK_EQ(m.param_name(i)[0], '-');
    for (int i = 0; i < 4; i++) CHECK(m.param_name(i)[0] != '-');
    for (int i = 8; i < 12; i++) CHECK(m.param_name(i)[0] != '-');
}

}  // namespace

// --- the shared contract, once per machine --------------------------------

TEST(kick_is_silent_until_it_is_triggered) { silent_until_triggered<Kick>(); }
TEST(snare_is_silent_until_it_is_triggered) { silent_until_triggered<Snare>(); }
TEST(hat_is_silent_until_it_is_triggered) { silent_until_triggered<Hat>(); }

TEST(kick_sounds_when_triggered) { a_trigger_sounds<Kick>(); }
TEST(snare_sounds_when_triggered) { a_trigger_sounds<Snare>(); }
TEST(hat_sounds_when_triggered) { a_trigger_sounds<Hat>(); }

TEST(kick_decays_back_to_silence) { decays_back_to_silence<Kick>(); }
TEST(snare_decays_back_to_silence) { decays_back_to_silence<Snare>(); }
TEST(hat_decays_back_to_silence) { decays_back_to_silence<Hat>(); }

TEST(kick_stays_finite_at_parameter_extremes) { stays_finite_at_parameter_extremes<Kick>(); }
TEST(snare_stays_finite_at_parameter_extremes) { stays_finite_at_parameter_extremes<Snare>(); }
TEST(hat_stays_finite_at_parameter_extremes) { stays_finite_at_parameter_extremes<Hat>(); }

TEST(kick_gets_louder_with_velocity) { louder_velocity_is_a_louder_peak<Kick>(); }
TEST(snare_gets_louder_with_velocity) { louder_velocity_is_a_louder_peak<Snare>(); }
TEST(hat_gets_louder_with_velocity) { louder_velocity_is_a_louder_peak<Hat>(); }

TEST(kick_render_add_accumulates) { render_add_accumulates<Kick>(); }
TEST(snare_render_add_accumulates) { render_add_accumulates<Snare>(); }
TEST(hat_render_add_accumulates) { render_add_accumulates<Hat>(); }

TEST(kick_kill_all_silences_at_once) { kill_all_silences_at_once<Kick>(); }
TEST(snare_kill_all_silences_at_once) { kill_all_silences_at_once<Snare>(); }
TEST(hat_kill_all_silences_at_once) { kill_all_silences_at_once<Hat>(); }

TEST(kick_release_all_lets_the_tail_finish) { release_all_lets_the_tail_finish<Kick>(); }
TEST(snare_release_all_lets_the_tail_finish) { release_all_lets_the_tail_finish<Snare>(); }
TEST(hat_release_all_lets_the_tail_finish) { release_all_lets_the_tail_finish<Hat>(); }

TEST(kick_honours_the_trig_frame) { a_trig_frame_offset_delays_the_hit<Kick>(); }
TEST(snare_honours_the_trig_frame) { a_trig_frame_offset_delays_the_hit<Snare>(); }
TEST(hat_honours_the_trig_frame) { a_trig_frame_offset_delays_the_hit<Hat>(); }

TEST(kick_renders_a_long_call_in_slices) { a_long_call_matches_the_same_frames_in_blocks<Kick>(); }
TEST(snare_renders_a_long_call_in_slices) {
    a_long_call_matches_the_same_frames_in_blocks<Snare>();
}
TEST(hat_renders_a_long_call_in_slices) { a_long_call_matches_the_same_frames_in_blocks<Hat>(); }

TEST(kick_retriggers_without_a_step) { retriggering_does_not_step_the_waveform<Kick>(); }
TEST(snare_retriggers_without_a_step) { retriggering_does_not_step_the_waveform<Snare>(); }
TEST(hat_retriggers_without_a_step) { retriggering_does_not_step_the_waveform<Hat>(); }

TEST(kick_parameter_names_fit_the_font) { names_are_three_characters_the_font_has<Kick>(); }
TEST(snare_parameter_names_fit_the_font) { names_are_three_characters_the_font_has<Snare>(); }
TEST(hat_parameter_names_fit_the_font) { names_are_three_characters_the_font_has<Hat>(); }

// --- levels ---------------------------------------------------------------

namespace {

template <class M>
float peak_of_one_hit(const TrackParams &p, bool accent) {
    const int blocks = 400;
    M m;
    m.init(kRate);
    m.prepare(p);
    m.trigger(hit(60, 127, 0, accent));
    clear(g_buffer, blocks * kBlk);
    render_blocks(m, p, g_buffer, blocks);
    return peak(g_buffer, blocks * kBlk);
}

}  // namespace

TEST(machines_land_at_a_usable_level) {
    // Each machine has one trim constant, so that at the default parameter set it arrives at a
    // sensible level with no tweaking and the three sit in the same place next to each other --
    // what docs/SOUND.md asks for. This is the regression guard on those trims.
    const TrackParams mid = uniform(64);
    const TrackParams loud = uniform(127);

    const float kick = peak_of_one_hit<Kick>(mid, false);
    const float snare = peak_of_one_hit<Snare>(mid, false);
    const float hat = peak_of_one_hit<Hat>(mid, false);
    CHECK(kick > 0.1f && kick < 0.8f);
    CHECK(snare > 0.1f && snare < 0.8f);
    CHECK(hat > 0.1f && hat < 0.8f);

    // And with every knob up and an accent, loud but not absurd: the insert chain's drive and
    // the master limiter are after this.
    CHECK(peak_of_one_hit<Kick>(loud, true) < 2.0f);
    CHECK(peak_of_one_hit<Snare>(loud, true) < 2.0f);
    CHECK(peak_of_one_hit<Hat>(loud, true) < 2.0f);
    CHECK(peak_of_one_hit<Kick>(loud, true) > 0.5f);
    CHECK(peak_of_one_hit<Snare>(loud, true) > 0.5f);
    CHECK(peak_of_one_hit<Hat>(loud, true) > 0.5f);
}

TEST(an_accent_is_more_than_volume) {
    // The reference turns accent into the envelope's trigger level, which feeds a non-linear
    // stage, so an accented hit should not be just a scaled copy of a plain one.
    const TrackParams p = uniform(64);
    const int blocks = 64;

    Hat plain;
    plain.init(kRate);
    plain.prepare(p);
    plain.trigger(hit(60, 100, 0, false));
    clear(g_buffer, blocks * kBlk);
    render_blocks(plain, p, g_buffer, blocks);

    Hat accented;
    accented.init(kRate);
    accented.prepare(p);
    accented.trigger(hit(60, 100, 0, true));
    clear(g_other, blocks * kBlk);
    render_blocks(accented, p, g_other, blocks);

    const float a = peak(g_buffer, blocks * kBlk);
    const float b = peak(g_other, blocks * kBlk);
    CHECK(b > a);
    // Scale the plain hit up to the accented one's peak: if accent were only volume the two
    // would then match sample for sample. Through the asymmetric VCA they do not.
    const float scale = b / a;
    float worst = 0.0f;
    for (int i = 0; i < blocks * kBlk; i++) {
        const float d = g_other[i] - scale * g_buffer[i];
        const float m = d < 0.0f ? -d : d;
        if (m > worst) worst = m;
    }
    CHECK(worst > 0.02f * b);
}

// --- KICK -----------------------------------------------------------------

TEST(kick_tunes_to_55_hz_in_the_middle_of_the_knob) {
    Kick m;
    m.init(kRate);
    TrackParams p = uniform(64);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), 55.0f, 0.6);
    p.set(0, 0);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), 25.0f, 0.3);
    p.set(0, 127);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), 120.0f, 1.5);
}

TEST(kick_pitch_envelope_sweeps_down) {
    Kick m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(1, 127);   // FMA: the full sweep
    p.set(2, 64);    // FMD: a 32 ms sweep, so there is still motion to measure
    p.set(3, 0);     // CLK off: the click's noise would add crossings of its own
    p.set(8, 127);   // a long decay, so the late window still has signal
    p.set(9, 127);   // TON wide open
    p.set(10, 0);    // DRT clean
    m.prepare(p);
    m.trigger(hit(96, 127));   // high enough that a short window holds several cycles

    const int blocks = 200;
    clear(g_buffer, blocks * kBlk);
    render_blocks(m, p, g_buffer, blocks);

    const int early = sign_changes(g_buffer + 128, 512);
    const int late = sign_changes(g_buffer + 4096, 512);
    CHECK(early > 2 * late);   // the sweep is at least an octave of it by then
    CHECK(late > 0);
}

TEST(kick_body_follows_the_trig_note) {
    Kick m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(1, 0);     // no sweep: the note is the only thing setting the pitch
    p.set(3, 0);
    p.set(8, 127);
    p.set(9, 127);
    const int blocks = 64;

    m.prepare(p);
    m.trigger(hit(72, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(m, p, g_buffer, blocks);
    const int high = sign_changes(g_buffer + 256, 2048);

    Kick n;
    n.init(kRate);
    n.prepare(p);
    n.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(n, p, g_other, blocks);
    const int low = sign_changes(g_other + 256, 2048);

    // An octave up is twice the crossings, within the window's own rounding.
    CHECK(high > low);
    CHECK_NEAR(float(high), 2.0f * float(low), 0.15 * double(high));
}

TEST(kick_decay_covers_the_references_twenty_to_640_ms) {
    // The reference's amplitude time constant is 20 ms * 2^(5 * decay^2). The energy of an
    // exponentially decaying tone is proportional to its time constant, so the energy ratio
    // across the knob pins both the range and the squaring of `decay`.
    TrackParams p = uniform(64);
    p.set(1, 0);     // no sweep and no click: just the body, so the energy is the envelope's
    p.set(3, 0);
    p.set(9, 127);
    const int blocks = 1400;   // 1.9 s: over 99% of the energy even at the longest setting
    float e[3] = {};
    const uint8_t decays[3] = {0, 64, 127};
    for (int i = 0; i < 3; i++) {
        p.set(8, decays[i]);
        Kick m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(72, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        e[i] = energy(g_buffer, blocks * kBlk);
    }
    CHECK(e[0] > 0.0f);
    // 640 / 20 = 32 at the top of the knob.
    CHECK_NEAR(e[2] / e[0], 32.0f, 8.0);
    // 20 ms * 2^(5 * 0.504^2) = 48 ms in the middle, which is 2.4. Without the squaring it
    // would be 2^2.52 = 5.7, so this is the test that `decay` is squared.
    CHECK_NEAR(e[1] / e[0], 2.4f, 0.7);
}

TEST(kick_dirtiness_runs_from_a_clean_sine_to_the_rational_fold) {
    // The reference's body is lerp(clean sine, rational soft sine, dirtiness), so DRT 0 has to
    // be a pure sine and DRT 127 the fold. The bare triangle is only the intermediate the fold
    // is computed from and must not appear at either end. Measured against all three waveforms
    // synthesised here from the reference's formulas.
    TrackParams p = uniform(64);
    p.set(0, 127);   // f0 at the top of TUN, and note 96 on top of that: the meter needs a
    p.set(1, 0);     // usable w. No sweep, so the frequency is one known constant.
    p.set(3, 0);     // no click and no attack noise
    p.set(8, 127);   // the longest decay, so the envelope is nearly flat across the window
    p.set(9, 127);   // TON wide open: the output low-pass is pass-through
    const int blocks = 200;
    const int from = 2048;
    const int count = 8192;

    float frequency = 0.0f;
    float measured[2] = {};
    const uint8_t dirt[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(10, dirt[i]);
        Kick m;
        m.init(kRate);
        m.prepare(p);
        frequency = m.base_frequency() * enaga::dsp::semitones(36.0f);
        m.trigger(hit(96, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        measured[i] = harmonic_residual(g_buffer, from, count, frequency);
    }

    synthesise(g_buffer, blocks * kBlk, frequency, Body::clean_sine);
    const float ideal_sine = harmonic_residual(g_buffer, from, count, frequency);
    synthesise(g_buffer, blocks * kBlk, frequency, Body::rational_fold);
    const float ideal_fold = harmonic_residual(g_buffer, from, count, frequency);
    synthesise(g_buffer, blocks * kBlk, frequency, Body::bare_triangle);
    const float ideal_triangle = harmonic_residual(g_buffer, from, count, frequency);

    // What these come out as, so a reader knows what the bounds are made of: the clean sine
    // 1.0e-11 (the meter's own floating-point floor), the fold 3.9e-4, the bare triangle
    // 1.7e-3, DRT 0 7.6e-11 and DRT 127 2.7e-4.
    //
    // First that the meter does what it claims: a sine has no harmonics at all, the fold has
    // some, and a bare triangle has four times as many again.
    CHECK(ideal_sine < 0.01f * ideal_fold);
    CHECK(ideal_fold < 0.3f * ideal_triangle);

    // DRT 0 is not merely cleaner than DRT 127, it is a pure sine: its residual sits on the
    // meter's floating-point floor, seven orders below the fold's.
    CHECK(measured[0] < 0.01f * ideal_fold);
    // DRT 127 is the fold. It lands at 0.70 of it rather than on it because the reference
    // scales dirtiness by max(1 - 8*f0, 0) first, which is 0.84 at this pitch, and the residual
    // goes as the square of that: 0.84^2 = 0.71.
    CHECK(measured[1] > 0.3f * ideal_fold);
    CHECK(measured[1] < 1.3f * ideal_fold);
    // And the bare triangle is at neither end. DRT 127 is an order of magnitude closer to the
    // fold than to the triangle.
    const float to_fold = measured[1] > ideal_fold ? measured[1] - ideal_fold
                                                   : ideal_fold - measured[1];
    const float to_triangle = ideal_triangle - measured[1];
    CHECK(to_fold < 0.5f * to_triangle);
    CHECK(measured[1] < 0.25f * ideal_triangle);
    CHECK(measured[0] < 0.01f * ideal_triangle);
    // The direction of the knob, on its own, so that a sign flip cannot hide behind the bounds.
    CHECK(measured[1] > 1000.0f * measured[0]);
}

TEST(kick_tone_knob_opens_the_output_low_pass) {
    TrackParams p = uniform(64);
    p.set(10, 127);   // DRT full, so there are harmonics for the filter to take away
    p.set(8, 100);
    const int blocks = 64;
    float e[2] = {};
    const uint8_t tones[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(9, tones[i]);
        Kick m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        e[i] = energy(g_buffer, blocks * kBlk);
    }
    CHECK(e[1] > 4.0f * e[0]);   // shut, the body is a thud; open, it is all there
}

TEST(kick_holds_the_body_for_1_3_ms_and_clicks_instead) {
    // The reference pins the phase at 0.25 for 1.3 ms after a trigger, and the shaper reads 0
    // there: the body is silent for 62 frames at 48 kHz and the click is what is heard. Those
    // two facts together are the 909's attack, so both are worth pinning.
    TrackParams p = uniform(64);
    p.set(1, 0);
    p.set(8, 40);
    const int blocks = 64;
    const int hold = 62;   // int(0.0013 * 48000)

    p.set(3, 0);           // no click: the hold is audible as silence
    Kick quiet;
    quiet.init(kRate);
    quiet.prepare(p);
    quiet.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(quiet, p, g_buffer, blocks);
    CHECK_EQ(energy(g_buffer, hold), 0.0f);
    CHECK(energy(g_buffer + hold, 256) > 0.0f);   // and the body does start right after it

    p.set(3, 127);         // the click fills that window
    Kick clicking;
    clicking.init(kRate);
    clicking.prepare(p);
    clicking.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(clicking, p, g_other, blocks);
    CHECK(energy(g_other, hold) > 0.001f);
    CHECK(energy(g_other, 128) > 3.0f * energy(g_buffer, 128));
    // The click is a 1 ms gate through a 5 ms envelope, so it is over well inside 40 ms and does
    // not go on colouring the body.
    const float late = energy(g_buffer + 2048, 2048);
    CHECK(late > 0.0f);
    CHECK_NEAR(energy(g_other + 2048, 2048), late, 0.05 * double(late));
}

// --- KICK's PNCH page (KNK KND TCK DRP, dsp/kick.hpp) -----------------------

namespace {

// One kick hit with `p` on a fresh machine (so the click's noise starts from the same seed),
// 9,600 frames into `out`. `before`, when given, is prepared first, as a knob that was elsewhere.
void kick_hit(const TrackParams &p, float *out, const TrackParams *before = nullptr) {
    Kick m;
    m.init(kRate);
    if (before != nullptr) m.prepare(*before);
    m.prepare(p);
    m.trigger(hit(60, 110));
    clear(out, 9600);
    render_blocks(m, p, out, 9600 / kBlk);
}

// Energy above `hz` in x[from, from + n): three one-pole high-passes in a row (18 dB an octave),
// so a 50 Hz body does not leak two octaves up.
float energy_above(const float *x, int from, int n, float hz) {
    const float a = 1.0f - enaga::dsp::exp(-6.2831853f * hz / kRate);
    float lp[3] = {0.0f, 0.0f, 0.0f};
    float sum = 0.0f;
    for (int i = 0; i < from + n; i++) {
        float y = x[i];
        for (float &state : lp) {
            state += a * (y - state);
            y -= state;
        }
        if (i >= from) sum += y * y;
    }
    return sum;
}

// The factory 909 (core/sounds.cpp) as TrackParams, the page at 0.
TrackParams kick_909() {
    TrackParams p{};
    const uint8_t src[4] = {55, 72, 56, 72}, amp[4] = {72, 60, 44, 110};
    for (int i = 0; i < 4; i++) {
        p.set(i, src[i]);
        p.set(8 + i, amp[i]);
    }
    return p;
}

}  // namespace

TEST(kick_pnch_at_zero_is_the_kick_it_was) {
    // Bytes 24-27 at 0 must not touch a sample: every saved kit has them at 0. A kick whose
    // page was turned up and back to 0 plays exactly the plain one.
    static float a[9600], b[9600];
    const TrackParams p = kick_909();
    kick_hit(p, a);
    TrackParams up = p;
    for (int i = 0; i < 4; i++) up.set(kAsrFirst + i, 100);
    kick_hit(p, b, &up);
    for (int i = 0; i < 9600; i++) CHECK(a[i] == b[i]);
}

TEST(kick_knock_puts_the_mid_punch_into_the_attack) {
    // KNK: a second, fast pitch envelope. The first 20 ms above 300 Hz grows by well over 6 dB,
    // and the knock is gone by 60 ms: the tail above 300 Hz stays within 3 dB of the plain kick.
    static float plain[9600], knock[9600];
    TrackParams p = kick_909();
    kick_hit(p, plain);
    p.set(kAsrFirst + 0, 127);   // KNK
    p.set(kAsrFirst + 1, 64);    // KND: 4 ms
    kick_hit(p, knock);
    CHECK(energy_above(knock, 0, 960, 300.0f) > 4.0f * energy_above(plain, 0, 960, 300.0f));
    const float tail_plain = energy_above(plain, 2880, 2880, 300.0f);
    const float tail_knock = energy_above(knock, 2880, 2880, 300.0f);
    CHECK(tail_knock < 2.0f * tail_plain);
    CHECK(finite_within(knock, 9600, 4.0f));
}

TEST(kick_knock_at_the_top_reaches_twice_as_far_as_half_of_it) {
    // KNK's reach is 30 x f0 (engine review 2026-12-09): 127 starts the knock about an octave
    // over 64, the old top, which an older kit's 127 opens as. Measured over the first 5 ms above
    // 1.6 kHz against the kick without a knock: 156 times at 127 (27 at the old reach) and about
    // a sixth of that at 64.
    static float plain[9600], half[9600], top[9600];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off: its click is broadband
    p.set(kAsrFirst + 1, 40);    // KND: short
    kick_hit(p, plain);
    p.set(kAsrFirst + 0, 64);
    kick_hit(p, half);
    p.set(kAsrFirst + 0, 127);
    kick_hit(p, top);
    const float base = energy_above(plain, 0, 240, 1600.0f);
    CHECK(energy_above(top, 0, 240, 1600.0f) > 80.0f * base);
    CHECK(energy_above(top, 0, 240, 1600.0f) > 4.0f * energy_above(half, 0, 240, 1600.0f));
    CHECK(finite_within(top, 9600, 4.0f));
}

TEST(kick_tick_is_a_top_click_that_is_over_in_milliseconds) {
    // TCK: noise high-passed at 2 kHz under a 1.5 ms envelope. The first 5 ms above 2 kHz grows
    // by well over 10 dB; after 30 ms the tick adds nothing measurable.
    static float plain[9600], tick[9600];
    TrackParams p = kick_909();
    kick_hit(p, plain);
    p.set(kAsrFirst + 2, 127);   // TCK
    kick_hit(p, tick);
    CHECK(energy_above(tick, 0, 240, 2000.0f) > 10.0f * energy_above(plain, 0, 240, 2000.0f));
    float late = 0.0f;
    for (int i = 1440; i < 9600; i++) late += (tick[i] - plain[i]) * (tick[i] - plain[i]);
    CHECK(late < 1e-6f * energy(plain, 9600));
}

TEST(kick_drop_keeps_the_pitch_falling_below_tun) {
    // DRP at the top: the pitch falls towards an octave below TUN on the amplitude's time
    // constant, so late in a long hit the body crosses zero far less often than without it.
    static float plain[9600], drop[9600];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off: its noise would add crossings
    p.set(8, 100);               // a 170 ms time constant: long, and the fall well along by 150 ms
    kick_hit(p, plain);
    p.set(kAsrFirst + 3, 127);   // DRP
    kick_hit(p, drop);
    const int plain_late = sign_changes(plain + 4800, 4800);
    const int drop_late = sign_changes(drop + 4800, 4800);
    CHECK(drop_late < plain_late * 17 / 20);
    CHECK(drop_late > plain_late / 3);   // falls towards an octave, never past it
    // and the start is untouched: the first 10 ms cross as often either way, give or take one.
    const int plain_early = sign_changes(plain, 480), drop_early = sign_changes(drop, 480);
    CHECK(drop_early >= plain_early - 1 && drop_early <= plain_early + 1);
}

TEST(kick_taps_add_ghost_hits_a_division_apart) {
    // TAPS (dsp/kick.hpp): one short hit, then ghosts every 1/16 at 120 BPM (6000 frames: 24
    // ticks of 250 frames). With TAP up, each 1/16 after the hit gains a ghost, each a little
    // quieter than the one before.
    static float plain[38400], tapped[38400];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off
    p.set(8, 0);                 // the shortest decay: the hit is over within the first 1/16
    p.set(kScnFirst + 1, 28);    // TDV 1/16
    p.set(kScnFirst + 2, 64);    // TFB about 48%
    p.set(kScnFirst + 3, 64);    // TDC about 35 ms
    auto run = [&](const TrackParams &q, float *out) {
        Kick m;
        m.init(kRate);
        m.set_tick_frames(250.0f);
        m.prepare(q);
        clear(out, 38400);
        m.trigger(hit(60, 110, 0));
        for (int b = 0; b < 38400 / kBlk; b++) {
            m.prepare(q);
            m.render_add(out + b * kBlk, kBlk);
        }
    };
    p.set(kScnFirst, 0);
    run(p, plain);
    TrackParams t = p;
    t.set(kScnFirst, 100);       // TAP
    run(t, tapped);
    // What TAPS added, a 1/16 at a time.
    auto added = [&](int from, int to) {
        float e = 0.0f;
        for (int i = from; i < to; i++) e += (tapped[i] - plain[i]) * (tapped[i] - plain[i]);
        return e;
    };
    const float first = added(6000, 12000), second = added(12000, 18000);
    CHECK(first > 1e-3f);                         // the first ghost
    CHECK(second > 0.0f && second < first);       // the second, quieter
    // Before the first ghost, the two renders are the same hit.
    for (int i = 0; i < 5000; i++) CHECK_NEAR(tapped[i], plain[i], 1e-6f);
    CHECK(finite_within(tapped, 38400, 4.0f));
}

TEST(kick_taps_ghosts_start_from_zero) {
    // A ghost's envelope jumps to its level in one sample, so the sine under it has to be at
    // zero there. Left at whatever phase the run had reached, the first ghost stepped by up to
    // 0.22 between two samples: a click on the ghost, different at every note and tempo.
    static float plain[19200], tapped[19200];
    const int notes[5] = {41, 48, 53, 60, 67};
    for (int note : notes) {
        TrackParams p = kick_909();
        p.set(3, 0);                 // CLK off
        p.set(8, 0);                 // the hit is over within the first 1/16
        p.set(kScnFirst + 1, 28);    // TDV 1/16: 6000 frames at 250 a tick
        p.set(kScnFirst + 2, 64);
        p.set(kScnFirst + 3, 64);
        for (int pass = 0; pass < 2; pass++) {
            float *out = pass == 0 ? plain : tapped;
            p.set(kScnFirst, pass == 0 ? 0 : 127);   // TAP
            Kick m;
            m.init(kRate);
            m.set_tick_frames(250.0f);
            m.prepare(p);
            clear(out, 19200);
            m.trigger(hit(uint8_t(note), 127, 0));
            for (int b = 0; b < 19200 / kBlk; b++) {
                m.prepare(p);
                m.render_add(out + b * kBlk, kBlk);
            }
        }
        float step = 0.0f, loudest = 0.0f;
        for (int i = 5990; i < 12000; i++) {
            const float now = tapped[i] - plain[i], before = tapped[i - 1] - plain[i - 1];
            const float d = now > before ? now - before : before - now;
            if (i < 6010 && d > step) step = d;
            const float size = now < 0.0f ? -now : now;
            if (size > loudest) loudest = size;
        }
        CHECK(loudest > 0.05f);               // the ghost is there ...
        CHECK(step < 0.12f * loudest);        // ... and comes in on its sine's own slope
    }
}

TEST(kick_taps_follow_a_tempo_change_without_a_prepare) {
    // The engine memoises prepare() on the parameters, so a tempo change reaches the kick only
    // through set_tick_frames(). Prepared at 120 BPM and then moved to 60, TAPS must be the run a
    // kick prepared at 60 makes, ghosts 1/16 = 12000 frames apart.
    static float moved[38400], fresh[38400];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off
    p.set(8, 0);
    p.set(kScnFirst, 100);       // TAP
    p.set(kScnFirst + 1, 28);    // TDV 1/16
    p.set(kScnFirst + 2, 64);
    p.set(kScnFirst + 3, 64);
    auto run = [&](float first_tick, float *out) {
        Kick m;
        m.init(kRate);
        m.set_tick_frames(first_tick);
        m.prepare(p);
        m.set_tick_frames(500.0f);
        clear(out, 38400);
        m.trigger(hit(60, 110, 0));
        for (int b = 0; b < 38400 / kBlk; b++) m.render_add(out + b * kBlk, kBlk);
    };
    run(250.0f, moved);
    run(500.0f, fresh);
    for (int i = 0; i < 38400; i++) CHECK_EQ(moved[i], fresh[i]);
}

TEST(kick_kill_all_stops_the_hold_rumble_and_taps) {
    // STOP's hard cut: HLD's held body, TAIL's rumble and the TAPS run go with the voices. A hit
    // queued 100 ms after the cut must find silence until it starts, not the old tail.
    TrackParams p = kick_909();
    p.set(3, 0);
    p.set(kOscFirst + 1, 110);   // RMB
    p.set(kOscFirst + 2, 64);    // RLN
    p.set(kOscFirst + 3, 64);    // HLD about 200 ms
    p.set(kScnFirst, 100);       // TAP
    p.set(kScnFirst + 1, 28);
    Kick m;
    m.init(kRate);
    m.set_tick_frames(250.0f);
    m.prepare(p);
    static float out[9600];
    clear(out, 9600);
    m.trigger(hit(60, 110, 0));
    for (int b = 0; b < 2400 / kBlk; b++) m.render_add(out + b * kBlk, kBlk);
    CHECK(peak(out, 2400) > 0.1f);
    m.kill_all();
    CHECK(!m.active());
    clear(out, 9600);
    m.trigger(hit(60, 110, 4800));
    for (int b = 0; b < 9600 / kBlk; b++) m.render_add(out + b * kBlk, kBlk);
    for (int i = 0; i < 4800; i++) CHECK_EQ(out[i], 0.0f);
    CHECK(peak(out + 4800, 4800) > 0.1f);
}

TEST(kick_choke_cuts_a_ringing_hit_at_the_next_one) {
    // CHK (dsp/kick.hpp, CUT): a long kick hit twice 200 ms apart. Without the choke the first
    // rings on under the second; with it, the first is gone within the choke's fade, so 50 ms
    // after the second hit the output is the second hit alone.
    static float plain[19200], choked[19200], second[19200];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off: no noise, so the three renders line up exactly
    p.set(8, 127);               // the longest decay
    auto two_hits = [&](const TrackParams &q, float *out, bool first) {
        Kick m;
        m.init(kRate);
        m.prepare(q);
        clear(out, 19200);
        if (first) m.trigger(hit(60, 110, 0));
        for (int b = 0; b < 19200 / kBlk; b++) {
            if (b * kBlk == 9600) m.trigger(hit(60, 110, 0));
            m.prepare(q);
            m.render_add(out + b * kBlk, kBlk);
        }
    };
    two_hits(p, plain, true);
    two_hits(p, second, false);
    TrackParams c = p;
    c.set(kOscFirst, 100);       // CHK: a fade of a few ms
    two_hits(c, choked, true);
    float rest_plain = 0.0f, rest_choked = 0.0f;
    for (int i = 9600 + 2400; i < 19200; i++) {
        rest_plain += (plain[i] - second[i]) * (plain[i] - second[i]);
        rest_choked += (choked[i] - second[i]) * (choked[i] - second[i]);
    }
    CHECK(rest_plain > 1e-3f);           // the first hit is still ringing without the choke
    CHECK(rest_choked < 1e-9f);          // and gone with it
    CHECK(finite_within(choked, 19200, 4.0f));
    // Before the second hit nothing differs.
    for (int i = 0; i < 9600; i++) CHECK(choked[i] == plain[i]);
    CHECK_NEAR(kick_choke_seconds(1), 0.060f, 1e-4);
    CHECK_NEAR(kick_choke_seconds(127), 0.001f, 1e-4);
    CHECK_EQ(kick_choke_seconds(0), 0.0f);
}

TEST(kick_choke_cuts_a_held_hit_too) {
    // CHK with HLD up (HEAVY and FAT have both): the choke fades the held body out at the next
    // hit and it stays out. The fade used to end in silence(), which left HLD's envelope alone,
    // so the choked voice came back at full gain a few ms later and rang under the new hit.
    static float choked[19200], second[19200];
    TrackParams p = kick_909();
    p.set(3, 0);                 // CLK off: no noise, so the renders line up exactly
    p.set(8, 110);               // a long DEC after the hold
    p.set(kOscFirst + 3, 127);   // HLD: 400 ms, so the first hit is still held at the second
    p.set(kOscFirst, 100);       // CHK: a fade of a few ms
    auto render = [&](float *out, bool first) {
        Kick m;
        m.init(kRate);
        m.prepare(p);
        clear(out, 19200);
        if (first) m.trigger(hit(60, 110, 0));
        for (int b = 0; b < 19200 / kBlk; b++) {
            if (b * kBlk == 9600) m.trigger(hit(60, 110, 0));
            m.prepare(p);
            m.render_add(out + b * kBlk, kBlk);
        }
    };
    render(choked, true);
    render(second, false);
    float rest = 0.0f, alone = 0.0f;
    for (int i = 9600 + 2400; i < 19200; i++) {
        rest += (choked[i] - second[i]) * (choked[i] - second[i]);
        alone += second[i] * second[i];
    }
    CHECK(alone > 1e-3f);
    CHECK(rest < 1e-9f * alone);   // nothing of the first hit is left 50 ms after the second
    CHECK(finite_within(choked, 19200, 4.0f));
}

TEST(kick_choke_does_not_delay_a_fast_hit) {
    // CHK at its slowest (a 60 ms fade) under hits 20 ms apart, as a ratchet plays them: the
    // third hit steals the voice the second hit's choke is fading. It starts on its own frame
    // (after the 0.5 ms declick), not when that fade ends 40 ms later.
    static float abc[9600], ab[9600], lone[9600];
    TrackParams p = kick_909();
    p.set(3, 0);              // CLK off: no noise, so the renders line up exactly
    p.set(kOscFirst, 1);      // CHK: 60 ms
    auto render = [&](float *out, int hits) {
        Kick m;
        m.init(kRate);
        m.prepare(p);
        clear(out, 9600);
        for (int b = 0; b < 9600 / kBlk; b++) {
            const int f = b * kBlk;
            if (f / 960 < hits && f % 960 == 0) m.trigger(hit(60, 110, 0));
            m.prepare(p);
            m.render_add(out + f, kBlk);
        }
    };
    render(abc, 3);
    render(ab, 2);
    render(lone, 1);
    // The third hit is what the three-hit render has over the two-hit one; over its first
    // 10 ms, from just after the declick, it holds a whole kick's attack, the lone hit's.
    float dot = 0.0f, third = 0.0f, attack = 0.0f;
    for (int i = 48; i < 48 + 480; i++) {
        const float d = abc[1920 + i] - ab[1920 + i];
        dot += d * lone[i];
        third += d * d;
        attack += lone[i] * lone[i];
    }
    CHECK(attack > 1e-3f);
    CHECK(third > 0.5f * attack);
    CHECK(dot > 0.0f && dot * dot > 0.81f * third * attack);   // the same shape: correlation 0.9
    CHECK(finite_within(abc, 9600, 4.0f));
}

TEST(kick_rumble_adds_a_low_tail_that_each_hit_ducks) {
    // TAIL's RMB (dsp/kick.hpp): low noise and the kick's note under a swell. With it up,
    // 150-200 ms after a short hit there is low energy where the plain kick has died away; at the
    // hit the swell is at zero, so the first 2 ms are the plain kick's; and it is all low:
    // little above 1 kHz.
    static float plain[19200], rumble[19200];
    TrackParams p = kick_909();
    p.set(3, 0);                     // CLK off: no noise, so the hits line up
    kick_hit(p, plain);
    TrackParams r = p;
    r.set(kOscFirst + 1, 110);       // RMB
    r.set(kOscFirst + 2, 64);        // RLN: about 0.35 s
    kick_hit(r, rumble);
    float late_plain = 0.0f, late_rumble = 0.0f;
    for (int i = 7200; i < 9600; i++) {
        late_plain += plain[i] * plain[i];
        late_rumble += rumble[i] * rumble[i];
    }
    CHECK(late_rumble > 4.0f * late_plain + 1e-6f);
    float early_diff = 0.0f, early = 0.0f;
    for (int i = 0; i < 96; i++) {
        early_diff += (rumble[i] - plain[i]) * (rumble[i] - plain[i]);
        early += plain[i] * plain[i];
    }
    CHECK(early_diff < 0.01f * early + 1e-9f);
    float diff[9600];
    for (int i = 0; i < 9600; i++) diff[i] = rumble[i] - plain[i];
    CHECK(energy_above(diff, 0, 9600, 1000.0f) < 0.01f * energy(diff, 9600));
    CHECK(finite_within(rumble, 9600, 4.0f));
}

TEST(kick_hold_keeps_the_body_up_then_decays_on_dec) {
    // HLD (dsp/kick.hpp, TAIL): the body at full level for the hold, then DEC's decay. With HLD at
    // 200 ms and a short DEC, the body 150-190 ms after the hit is still within 3 dB of its level
    // at 20-60 ms, where without the hold it has fallen far; and well after the hold it decays.
    static float plain[19200], held[19200];
    TrackParams p = kick_909();
    p.set(3, 0);
    p.set(8, 50);                    // a short DEC
    kick_hit(p, plain);
    TrackParams h = p;
    h.set(kOscFirst + 3, 64);        // HLD: about 200 ms
    kick_hit(h, held);
    auto rms = [](const float *x, int a, int b) {
        float s = 0.0f;
        for (int i = a; i < b; i++) s += x[i] * x[i];
        return s / float(b - a);
    };
    CHECK(rms(held, 7200, 9120) > 0.5f * rms(held, 960, 2880));
    CHECK(rms(plain, 7200, 9120) < 0.05f * rms(plain, 960, 2880));
    CHECK(finite_within(held, 9600, 4.0f));
}

// --- SNARE ----------------------------------------------------------------

TEST(snare_carries_the_909_oscillator_ratio) {
    // Straight off the 909 schematic, by way of Plaits. If a tidy-up changes it, the snare stops
    // being a 909 snare.
    CHECK_NEAR(Snare::kDrumRatio, 1.47f, 1e-6);
    CHECK_NEAR(Snare::kClapRatio, 2.00f, 1e-6);
}

TEST(snare_tunes_to_200_hz_in_the_middle_of_the_knob) {
    Snare m;
    m.init(kRate);
    TrackParams p = uniform(64);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), 200.0f, 2.0);
    p.set(0, 0);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), 90.0f, 1.0);
}

TEST(snare_noise_envelope_holds_before_it_decays) {
    // The reference holds the noise envelope at full level for 0.04 + 0.03 * decay seconds
    // before it decays at all, and missing that is what makes a synthesised snare sound wrong.
    // So: at the shortest setting the hold is 40 ms, at the longest it is 70 ms. Both are still
    // flat at 20 ms; at 55 ms only the long one is. Measured on the noise alone (SNP full),
    // which also keeps the tail's own length out of the measurement.
    TrackParams p = uniform(64);
    p.set(1, 127);   // all noise, so the drum does not colour the envelope
    p.set(3, 0);     // not a clap
    const int blocks = 200;
    const int window = 512;                    // 10.7 ms
    const int early = int(0.020f * kRate);     // inside both holds
    const int later = int(0.055f * kRate);     // past the 40 ms hold, inside the 70 ms one
    float plateau[2] = {};
    float after[2] = {};
    const uint8_t decays[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(8, decays[i]);
        Snare m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        plateau[i] = window_energy(g_buffer, blocks * kBlk, early, window);
        after[i] = window_energy(g_buffer, blocks * kBlk, later, window);
    }
    CHECK(plateau[0] > 0.0f);
    CHECK(plateau[1] > 0.0f);
    CHECK(after[0] < 0.3f * plateau[0]);    // the 40 ms hold has let go by 55 ms
    CHECK(after[1] > 0.8f * plateau[1]);    // the 70 ms hold has not
}

TEST(snare_snappy_trades_drum_for_noise) {
    TrackParams p = uniform(64);
    p.set(3, 0);
    p.set(8, 80);
    const int blocks = 64;
    int changes[2] = {};
    const uint8_t snappy[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(1, snappy[i]);
        Snare m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        changes[i] = sign_changes(g_buffer + 512, 2048);
    }
    // All drum is a tuned pair and crosses zero a few hundred times in 2048 frames; all noise
    // crosses far more often.
    CHECK(changes[1] > 3 * changes[0]);
}

TEST(snare_clap_mode_fires_several_bursts) {
    TrackParams p = uniform(64);
    p.set(1, 127);   // noise only, so a burst is unmistakable
    p.set(8, 0);     // the shortest tail, so the last burst does not smear into the rest
    p.set(9, 127);   // the widest spread: 40 ms between bursts
    const int blocks = 200;

    p.set(3, 127);   // four bursts
    Snare four;
    four.init(kRate);
    four.prepare(p);
    four.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(four, p, g_buffer, blocks);
    CHECK_EQ(count_bursts(g_buffer, blocks * kBlk, 128, 0.25f), 4);

    p.set(3, 64);    // three bursts
    Snare three;
    three.init(kRate);
    three.prepare(p);
    three.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(three, p, g_other, blocks);
    CHECK_EQ(count_bursts(g_other, blocks * kBlk, 128, 0.25f), 3);

    p.set(3, 0);     // off: one hit, with the hold instead of bursts
    Snare off;
    off.init(kRate);
    off.prepare(p);
    off.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(off, p, g_buffer, blocks);
    CHECK_EQ(count_bursts(g_buffer, blocks * kBlk, 128, 0.25f), 1);
}

TEST(snare_clap_bursts_are_as_loud_as_the_tail) {
    // The factory clap's settings: three bursts about 10 ms apart, mostly noise. A clap's flutter
    // is its bursts, so the strongest of them must reach the tail's level, not sit 10-18 dB under
    // it as they did when each burst died after a third of the gap.
    TrackParams p = uniform(64);
    p.set(1, 100);   // SNP
    p.set(2, 22);    // TON
    p.set(3, 64);    // three bursts
    p.set(8, 54);    // DEC
    p.set(9, 28);    // SPR: 2 + 38 * 28/127 = 10 ms
    p.set(11, 127);
    Snare m;
    m.init(kRate);
    m.prepare(p);
    m.trigger(hit(60, 127));
    const int blocks = 40;
    clear(g_buffer, blocks * kBlk);
    render_blocks(m, p, g_buffer, blocks);
    const int gap = int((0.002f + 0.038f * 28.0f / 127.0f) * kRate);
    const float bursts = peak(g_buffer, 2 * gap);        // the first two bursts
    const float tail = peak(g_buffer + 2 * gap, blocks * kBlk - 2 * gap);
    CHECK(bursts > 0.5f * tail);                        // within 6 dB
}

TEST(snare_clap_spread_sets_how_far_apart_the_bursts_are) {
    TrackParams p = uniform(64);
    p.set(1, 127);
    p.set(3, 127);
    p.set(8, 0);
    const int blocks = 200;
    int span[2] = {};
    const uint8_t spreads[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(9, spreads[i]);
        Snare m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        span[i] = energy_quantile(g_buffer, blocks * kBlk, 0.95f);
    }
    // 2 ms apart the four bursts are over in a few milliseconds; 40 ms apart the last one does
    // not even start until 120 ms in.
    CHECK(span[1] > 3 * span[0]);
    CHECK(span[1] > int(0.09f * kRate));
    CHECK(span[0] < int(0.05f * kRate));
}

// SNARE's CLAP page (slots kAsrFirst + 0-2, 2026-11-29): BRS sets 2-5 bursts in clap mode, HUM
// makes the gaps uneven, VBR makes a hard hit brighter than a soft one.
TEST(snare_clap_page_sets_two_to_five_bursts_in_clap_mode_only) {
    TrackParams p = uniform(64);
    p.set(1, 127);
    p.set(8, 0);
    p.set(9, 127);   // 40 ms apart
    p.set(3, 64);    // clap mode, three by CLP
    const int blocks = 250;
    const uint8_t brs[3] = {10, 120, 0};
    const int wanted[3] = {2, 5, 3};
    for (int i = 0; i < 3; i++) {
        p.set(kAsrFirst, brs[i]);
        Snare m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        CHECK_EQ(count_bursts(g_buffer, blocks * kBlk, 128, 0.25f), wanted[i]);
    }
    // A snare (CLP off) ignores it: one hit, its hold.
    p.set(3, 0);
    p.set(kAsrFirst, 120);
    Snare off;
    off.init(kRate);
    off.prepare(p);
    off.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(off, p, g_buffer, blocks);
    CHECK_EQ(count_bursts(g_buffer, blocks * kBlk, 128, 0.25f), 1);
}

TEST(snare_clap_hum_moves_the_bursts_off_the_clock) {
    TrackParams p = uniform(64);
    p.set(1, 127);
    p.set(3, 127);   // four bursts
    p.set(8, 0);
    p.set(9, 127);
    const int blocks = 250;
    Snare even;
    even.init(kRate);
    even.prepare(p);
    even.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(even, p, g_buffer, blocks);
    p.set(kAsrFirst + 1, 127);
    Snare uneven;
    uneven.init(kRate);
    uneven.prepare(p);
    uneven.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(uneven, p, g_other, blocks);
    // Same burst count, different timing: the first gap is the same draw-free start, after it the
    // two diverge.
    CHECK_EQ(count_bursts(g_other, blocks * kBlk, 128, 0.25f), 4);
    int differ = 0;
    for (int i = 0; i < blocks * kBlk; i++) differ += g_buffer[i] != g_other[i] ? 1 : 0;
    CHECK(differ > 1000);
}

TEST(snare_vbr_makes_a_hard_hit_brighter_than_a_soft_one) {
    TrackParams p = uniform(64);
    p.set(1, 127);   // all noise
    const int blocks = 20;
    float ratio[2] = {};
    for (int v = 0; v < 2; v++) {
        p.set(kAsrFirst + 2, v == 0 ? 0 : 127);
        int crossings[2] = {};
        const uint8_t velocities[2] = {30, 127};
        for (int k = 0; k < 2; k++) {
            Snare m;
            m.init(kRate);
            m.prepare(p);
            m.trigger(hit(60, velocities[k]));
            clear(g_buffer, blocks * kBlk);
            render_blocks(m, p, g_buffer, blocks);
            crossings[k] = sign_changes(g_buffer, blocks * kBlk);
        }
        ratio[v] = float(crossings[1]) / float(crossings[0] > 0 ? crossings[0] : 1);
    }
    // Without VBR the velocity barely moves the brightness; with it the hard hit is much brighter.
    CHECK(ratio[0] < 1.2f);
    CHECK(ratio[1] > 1.5f);
}

// HAT's CYM page: TLV 0 is the hat as it was; up, a high tail rings on long after the ping.
TEST(hat_cym_tail_rings_on_after_the_ping) {
    TrackParams p = uniform(64);
    p.set(8, 10);    // a short ping
    const int blocks = 750;   // 1 s
    Hat dry;
    dry.init(kRate);
    dry.prepare(p);
    dry.trigger(hit(60, 110));
    clear(g_buffer, blocks * kBlk);
    render_blocks(dry, p, g_buffer, blocks);
    const int from = int(0.5f * kRate);
    const float dry_late = energy(g_buffer + from, blocks * kBlk - from);

    p.set(kAsrFirst + 0, 100);   // TLV
    p.set(kAsrFirst + 1, 110);   // TDC: about 3.6 s
    p.set(kAsrFirst + 2, 40);    // THP: about 3.6 kHz
    Hat ride;
    ride.init(kRate);
    ride.prepare(p);
    ride.trigger(hit(60, 110));
    clear(g_other, blocks * kBlk);
    render_blocks(ride, p, g_other, blocks);
    const float ride_late = energy(g_other + from, blocks * kBlk - from);
    CHECK(ride_late > 1000.0f * (dry_late + 1e-12f));
    CHECK(ride.active());                       // still ringing after a second
    CHECK(finite_within(g_other, blocks * kBlk, 4.0f));
    // The tail is high: far more crossings than the ping's body alone would give.
    CHECK(sign_changes(g_other + from, kBlk * 50) > 600);
}

namespace {

// One hat hit with `p` on a fresh machine (the noise from the same seed), `blocks` into `out`.
void hat_hit(const TrackParams &p, float *out, int blocks) {
    Hat m;
    m.init(kRate);
    m.prepare(p);
    m.trigger(hit(60, 110));
    clear(out, blocks * kBlk);
    render_blocks(m, p, out, blocks);
}

// Energy through a Q 4 band-pass at `hz` (a TPT state-variable filter): a crude analyser.
float band_energy(const float *x, int n, float hz) {
    const float g = enaga::dsp::tan_pi(hz / kRate), k = 0.25f;
    const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float ic1 = 0.0f, ic2 = 0.0f, sum = 0.0f;
    for (int i = 0; i < n; i++) {
        const float v3 = x[i] - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        sum += v1 * v1;
    }
    return sum;
}

}  // namespace

// HAT's AIR (engine review, 2026-12-09): NOI's noise joins after the band-pass instead of being
// tuned by it. CLOSED's band (TON 86, about 2.5 kHz) with NOI 110: at AIR 0 the hat is mostly the
// band; at 127 the share above 8 kHz grows several times. Without noise AIR changes nothing, and
// 0 is the hat as it was (the goldens), sample for sample.
TEST(hat_air_puts_the_noise_over_the_band_and_needs_noise) {
    TrackParams p = uniform(64);
    p.set(1, 86);                    // TON
    p.set(2, 110);                   // NOI
    p.set(8, 30);                    // DEC
    p.set(kScnFirst, 0);
    const int blocks = 150;
    hat_hit(p, g_buffer, blocks);
    p.set(kScnFirst, 127);
    hat_hit(p, g_other, blocks);
    const int n = blocks * kBlk;
    const float top_old = energy_above(g_buffer, 0, n, 8000.0f) / energy(g_buffer, n);
    const float top_air = energy_above(g_other, 0, n, 8000.0f) / energy(g_other, n);
    CHECK(top_air > 2.0f * top_old);
    CHECK(finite_within(g_other, n, 4.0f));
    // NOI 0: AIR moves nothing.
    p.set(2, 0);
    p.set(kScnFirst, 0);
    hat_hit(p, g_buffer, blocks);
    p.set(kScnFirst, 127);
    hat_hit(p, g_other, blocks);
    for (int i = 0; i < n; i++) CHECK_EQ(g_buffer[i], g_other[i]);
}

// The CYM tail keeps its old source with AIR up: the squares crossfaded towards the noise, so a
// ride's ring is the same; only the ping changes.
TEST(hat_air_leaves_the_cym_tail_as_it_was) {
    TrackParams p = uniform(64);
    p.set(2, 100);
    p.set(8, 5);                     // a very short ping
    p.set(kAsrFirst + 0, 100);       // TLV
    p.set(kAsrFirst + 1, 110);       // TDC
    p.set(kAsrFirst + 2, 40);        // THP
    p.set(kAsrFirst + 3, 0);
    const int blocks = 400;
    p.set(kScnFirst, 0);
    hat_hit(p, g_buffer, blocks);
    p.set(kScnFirst, 127);
    hat_hit(p, g_other, blocks);
    // Past the ping (DEC 5: gone within 100 ms) the two are the same tail.
    const int from = int(0.3f * kRate);
    float diff = 0.0f;
    for (int i = from; i < blocks * kBlk; i++) diff += (g_buffer[i] - g_other[i]) * (g_buffer[i] - g_other[i]);
    CHECK(diff < 1e-6f * energy(g_buffer + from, blocks * kBlk - from));
}

// SNARE's BND (engine review, 2026-12-09): in clap mode it opens the noise band from SNP's Q
// towards 0.8. At SNP 127 the clap's noise peaks at its band (about 6 kHz here) 11 dB over 2 kHz;
// at BND 127 about 4 dB, with its level made up to within a dB. A snare (CLP off) ignores it,
// and 0 is the clap as it was.
TEST(snare_clap_band_opens_in_clap_mode_only) {
    TrackParams p = uniform(64);
    p.set(0, 52);                    // TUN
    p.set(1, 127);                   // SNP: Q 2.5, the honk, and no drum under the noise
    p.set(3, 64);                    // clap mode
    p.set(kAsrFirst + 0, 0);
    p.set(kAsrFirst + 1, 0);
    p.set(kAsrFirst + 2, 0);
    const int blocks = 200;
    const int n = blocks * kBlk;
    auto clap = [&](uint8_t band, float *out) {
        p.set(kAsrFirst + 3, band);
        Snare m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 110));
        clear(out, n);
        render_blocks(m, p, out, blocks);
    };
    clap(0, g_buffer);
    clap(127, g_other);
    const float honk_old = band_energy(g_buffer, n, 6350.0f) / band_energy(g_buffer, n, 2000.0f);
    const float honk_wide = band_energy(g_other, n, 6350.0f) / band_energy(g_other, n, 2000.0f);
    CHECK(honk_old > 8.0f);
    CHECK(honk_wide < honk_old / 3.0f);
    const float level = energy(g_other, n) / energy(g_buffer, n);
    CHECK(level > 0.7f && level < 1.4f);
    CHECK(finite_within(g_other, n, 4.0f));
    // A snare: the same samples at any BND.
    p.set(3, 0);
    clap(0, g_buffer);
    clap(127, g_other);
    for (int i = 0; i < n; i++) CHECK_EQ(g_buffer[i], g_other[i]);
}

// HAT's OPN (review of 2026-11-30, proposal 3): 0 is off, a long trig plays as the hat always
// did; up, a trig marked open rings on with OPN's decay, and the next hit cuts it.
TEST(hat_opn_plays_long_steps_open_and_the_next_hit_cuts_them) {
    TrackParams p = uniform(64);
    p.set(8, 20);                    // DEC: a closed hat
    const int blocks = 375;          // 0.5 s
    const int from = int(0.15f * kRate);
    Trig open = hit(60, 110);
    open.open = true;

    // OPN 0: a trig marked open is the closed hit, sample for sample.
    Hat off;
    off.init(kRate);
    off.prepare(p);
    off.trigger(open);
    clear(g_buffer, blocks * kBlk);
    render_blocks(off, p, g_buffer, blocks);
    Hat plain;
    plain.init(kRate);
    plain.prepare(p);
    plain.trigger(hit(60, 110));
    clear(g_other, blocks * kBlk);
    render_blocks(plain, p, g_other, blocks);
    for (int i = 0; i < blocks * kBlk; i++) CHECK_EQ(g_buffer[i], g_other[i]);
    const float closed_late = energy(g_other + from, blocks * kBlk - from);

    // OPN up: open rings on; a plain hit on the same hat stays closed.
    p.set(kAsrFirst + 3, 70);
    Hat hat;
    hat.init(kRate);
    hat.prepare(p);
    hat.trigger(open);
    clear(g_buffer, blocks * kBlk);
    render_blocks(hat, p, g_buffer, blocks);
    const float open_late = energy(g_buffer + from, blocks * kBlk - from);
    CHECK(open_late > 100.0f * (closed_late + 1e-12f));
    CHECK(finite_within(g_buffer, blocks * kBlk, 4.0f));

    Hat closed;
    closed.init(kRate);
    closed.prepare(p);
    closed.trigger(hit(60, 110));
    clear(g_other, blocks * kBlk);
    render_blocks(closed, p, g_other, blocks);
    CHECK(energy(g_other + from, blocks * kBlk - from) < 2.0f * closed_late + 1e-9f);

    // The next hit chokes the open one: 0.1 s after a closed hit lands on it, only the closed
    // hit's own short tail is left.
    Hat cut;
    cut.init(kRate);
    cut.prepare(p);
    cut.trigger(open);
    const int gap = 30;              // blocks, 40 ms
    clear(g_buffer, blocks * kBlk);
    render_blocks(cut, p, g_buffer, gap);
    cut.trigger(hit(60, 110));
    render_blocks(cut, p, g_buffer + gap * kBlk, blocks - gap);
    const int later = gap * kBlk + from;
    CHECK(energy(g_buffer + later, blocks * kBlk - later) < 0.05f * open_late);
}

// --- HAT ------------------------------------------------------------------

TEST(hat_carries_the_808_square_ratios) {
    // The six ratios and the nominal f0 from hi_hat.h: 414, 540, 607, 740, 800 and 1050 Hz.
    CHECK_NEAR(Hat::kNominalHz, 414.0f, 1e-4);
    CHECK_NEAR(Hat::kRatio[0], 1.0f, 1e-6);
    CHECK_NEAR(Hat::kRatio[1], 1.304f, 1e-6);
    CHECK_NEAR(Hat::kRatio[2], 1.466f, 1e-6);
    CHECK_NEAR(Hat::kRatio[3], 1.787f, 1e-6);
    CHECK_NEAR(Hat::kRatio[4], 1.932f, 1e-6);
    CHECK_NEAR(Hat::kRatio[5], 2.536f, 1e-6);
    // And they come out as the frequencies the source comments give.
    for (int i = 0; i < Hat::kOscillators; i++) {
        CHECK(Hat::kNominalHz * Hat::kRatio[i] > 400.0f);
    }
    CHECK_NEAR(Hat::kNominalHz * Hat::kRatio[1], 540.0f, 1.0);
    CHECK_NEAR(Hat::kNominalHz * Hat::kRatio[2], 607.0f, 1.0);
    CHECK_NEAR(Hat::kNominalHz * Hat::kRatio[3], 740.0f, 1.0);
    CHECK_NEAR(Hat::kNominalHz * Hat::kRatio[4], 800.0f, 1.0);
    CHECK_NEAR(Hat::kNominalHz * Hat::kRatio[5], 1050.0f, 1.0);
}

TEST(hat_detune_knob_is_the_reference_in_the_middle) {
    Hat m;
    m.init(kRate);
    TrackParams p = uniform(64);
    m.prepare(p);
    CHECK_NEAR(m.base_frequency(), Hat::kNominalHz, 1.0);
    for (int i = 0; i < Hat::kOscillators; i++) {
        CHECK_NEAR(m.detune_ratio(i), Hat::kRatio[i], 1e-5);
    }
    // Away from the middle the squares close on unison or spread past the 808.
    p.set(3, 0);
    m.prepare(p);
    CHECK(m.detune_ratio(5) < Hat::kRatio[5]);
    CHECK(m.detune_ratio(5) > 1.0f);
    p.set(3, 127);
    m.prepare(p);
    CHECK(m.detune_ratio(5) > Hat::kRatio[5]);
}

TEST(hat_being_choked_cuts_the_sound_short) {
    TrackParams p = uniform(64);
    p.set(8, 127);   // the longest tail, so there is plenty to cut
    p.set(9, 0);     // the fastest choke tail: 2 ms
    const int blocks = 400;

    Hat choked;
    choked.init(kRate);
    choked.prepare(p);
    choked.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(choked, p, g_buffer, 8);
    choked.choke();
    render_blocks(choked, p, g_buffer + 8 * kBlk, blocks - 8);

    Hat ringing;
    ringing.init(kRate);
    ringing.prepare(p);
    ringing.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(ringing, p, g_other, blocks);

    const int from = 16 * kBlk;
    const int n = (blocks - 16) * kBlk;
    CHECK(energy(g_buffer + from, n) < 0.02f * energy(g_other + from, n));
    CHECK(!choked.active());    // and it lets go, rather than ringing on at a low level
    CHECK(ringing.active());
    // The cut is a fast tail, not a step: the choke happened at block 8.
    CHECK(window_peak(g_buffer, blocks * kBlk, 8 * kBlk, 64) > 0.0f);
}

TEST(hat_choke_target_lets_one_hat_cut_another) {
    TrackParams open_params = uniform(64);
    open_params.set(8, 127);   // a long open hat
    TrackParams closed_params = uniform(64);
    closed_params.set(8, 20);  // a short closed hat
    closed_params.set(9, 0);

    Hat open, closed;
    open.init(kRate);
    closed.init(kRate);
    CHECK(closed.choke_target() == nullptr);
    closed.set_choke_target(&open);
    CHECK(closed.choke_target() == &open);
    // A hat is not allowed to choke itself, however the app wires it.
    closed.set_choke_target(&closed);
    CHECK(closed.choke_target() == nullptr);
    closed.set_choke_target(&open);

    const int blocks = 300;
    clear(g_buffer, blocks * kBlk);
    open.prepare(open_params);
    open.trigger(hit(60, 127));
    for (int b = 0; b < blocks; b++) {
        if (b == 8) {
            closed.prepare(closed_params);
            closed.trigger(hit(60, 127));   // this is what chokes the open hat
        }
        open.prepare(open_params);
        open.render_add(g_buffer + b * kBlk, kBlk);
    }
    CHECK(!open.active());   // the open hat was taken away by the closed one's trigger

    clear(g_other, blocks * kBlk);
    Hat alone;
    alone.init(kRate);
    alone.prepare(open_params);
    alone.trigger(hit(60, 127));
    render_blocks(alone, open_params, g_other, blocks);
    CHECK(alone.active());
    const int from = 16 * kBlk;
    const int n = (blocks - 16) * kBlk;
    CHECK(energy(g_buffer + from, n) < 0.05f * energy(g_other + from, n));
}

TEST(hat_choke_group_reports_the_knob) {
    Hat m;
    m.init(kRate);
    TrackParams p = uniform(64);
    p.set(10, 0);
    m.prepare(p);
    CHECK_EQ(m.choke_group(), 0);
    p.set(10, 127);
    m.prepare(p);
    CHECK_EQ(m.choke_group(), 4);
    p.set(10, 64);
    m.prepare(p);
    CHECK(m.choke_group() >= 1 && m.choke_group() <= 3);
}

TEST(hat_decay_knob_sweeps_from_a_tick_to_a_ride) {
    TrackParams p = uniform(64);
    const int blocks = 1400;
    int length[3] = {};
    const uint8_t decays[3] = {0, 64, 127};
    for (int i = 0; i < 3; i++) {
        p.set(8, decays[i]);
        Hat m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        length[i] = envelope_falls_below(g_buffer, blocks * kBlk, 256, 0.05f);
    }
    CHECK(length[0] < length[1]);
    CHECK(length[1] < length[2]);
    // 7 ms at the bottom of the knob: three time constants of it is well inside 100 ms.
    CHECK(length[0] < 4800);
    // 0.9 s at the top.
    CHECK(length[2] > 24000);
}

TEST(hat_tone_knob_moves_the_band) {
    TrackParams p = uniform(64);
    p.set(8, 80);
    const int blocks = 64;
    int changes[2] = {};
    const uint8_t tones[2] = {0, 127};
    for (int i = 0; i < 2; i++) {
        p.set(1, tones[i]);
        Hat m;
        m.init(kRate);
        m.prepare(p);
        m.trigger(hit(60, 127));
        clear(g_buffer, blocks * kBlk);
        render_blocks(m, p, g_buffer, blocks);
        changes[i] = sign_changes(g_buffer + 256, 2048);
    }
    // 150 Hz at the bottom of the knob against 9.6 kHz at the top: the output has to get busier.
    CHECK(changes[1] > 4 * changes[0]);
}

TEST(hat_noise_knob_blends_in_the_clocked_noise) {
    TrackParams p = uniform(64);
    p.set(8, 80);
    const int blocks = 64;

    p.set(2, 0);
    Hat metal;
    metal.init(kRate);
    metal.prepare(p);
    metal.trigger(hit(60, 127));
    clear(g_buffer, blocks * kBlk);
    render_blocks(metal, p, g_buffer, blocks);

    p.set(2, 127);
    Hat noisy;
    noisy.init(kRate);
    noisy.prepare(p);
    noisy.trigger(hit(60, 127));
    clear(g_other, blocks * kBlk);
    render_blocks(noisy, p, g_other, blocks);

    // The squares are periodic, the clocked noise is not: the two differ.
    bool different = false;
    for (int i = 0; i < blocks * kBlk; i++) {
        const float d = g_other[i] - g_buffer[i];
        if (d > 1e-4f || d < -1e-4f) different = true;
    }
    CHECK(different);
    CHECK(finite_within(g_other, blocks * kBlk, 6.0f));
}
