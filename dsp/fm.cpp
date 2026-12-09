#include "fm.hpp"

#include "va.hpp"   // the ASR page's knob curves, so ATK and REL feel the same on every machine

namespace strata {
namespace {

using enaga::dsp::EnvelopeShape;
using enaga::dsp::clamp;
using enaga::dsp::exp2;
using enaga::dsp::reciprocal;
using enaga::dsp::semitones;

constexpr float kRatios[kFmRatios] = {0.5f, 1.0f, 2.0f, 3.0f, 3.5f, 4.0f, 7.0f, 14.0f};
constexpr float kCarriers[5] = {1.0f, 0.5f, 2.0f, 3.0f, 4.0f};
// RT4's ratios (OPS knob C, the engine review of 2026-12-09): RAT's, and the inharmonic 1.41 for
// bells and metal, and 5, 9 and 11 between RAT's 4, 7 and 14 for tines.
constexpr int kFmRatiosB = 12;
constexpr float kRatiosB[kFmRatiosB] = {0.5f, 1.0f, 1.41f, 2.0f, 3.0f, 3.5f,
                                        4.0f, 5.0f, 7.0f, 9.0f, 11.0f, 14.0f};
// DC4 at 127: operator 4's index falls 32 times as fast as the others'.
constexpr float kIndexDecayBOctaves = 5.0f;

constexpr float kIndexMaxTurns = 2.0f;      // IDX 127: about 12.6 radians, a very bright FM
constexpr float kFeedbackMaxTurns = 0.22f;  // FBK 127: op 4 most of the way to noise
constexpr float kDetuneMaxCents = 25.0f;
constexpr float kDecayLowS = 0.015f;
constexpr float kDecayOctaves = 9.0589f;    // log2(8 / 0.015): DEC, 15 ms to 8 s
constexpr float kIndexDecayShare = 0.35f;   // the index envelope falls in about a third the time
// Velocity to level, around velocity 100 (run() has the figures); the accent is VA's.
constexpr float kVelocityRef = 100.0f * (1.0f / 127.0f);
constexpr float kVelocityLevel = 0.75f / (0.25f + 0.75f * (100.0f / 127.0f));
constexpr float kAccentGain = 1.40f;
// ACC at 127: an accent doubles the index.
constexpr float kAccentIndex = 1.0f;
constexpr float kLevelMax = 0.25f;          // LVL 127: a chord sits with VA POLY's (tests/test_fm_machine.cpp)

// Yamaha's eight 4-operator algorithms as link masks (m12 m13 m14 m23 m24 m34) and output
// weights. Operator 1 is always a carrier.
struct Algorithm {
    float m12, m13, m14, m23, m24, m34;
    float c1, c2, c3, c4;
};
constexpr Algorithm kAlgorithms[kFmAlgorithms] = {
    // 1: 4 > 3 > 2 > 1, one carrier: the brightest, most complex
    {1, 0, 0, 1, 0, 1, 1.0f, 0, 0, 0},
    // 2: (3 + 4) > 2 > 1
    {1, 0, 0, 1, 1, 0, 1.0f, 0, 0, 0},
    // 3: 3 > 2 > 1, and 4 > 1
    {1, 0, 1, 1, 0, 0, 1.0f, 0, 0, 0},
    // 4: 4 > 3 > 1, and 2 > 1
    {1, 1, 0, 0, 0, 1, 1.0f, 0, 0, 0},
    // 5: two pairs, 2 > 1 and 4 > 3: the e-piano and the thick detuned pair
    {1, 0, 0, 0, 0, 1, 0.5f, 0, 0.5f, 0},
    // 6: 4 > 1, 2 and 3: one modulator under three carriers
    {0, 0, 1, 0, 1, 1, 0.3333f, 0.3333f, 0.3333f, 0},
    // 7: 4 > 3, and 1 and 2 plain: one FM pair over two sines
    {0, 0, 0, 0, 0, 1, 0.3333f, 0.3333f, 0.3333f, 0},
    // 8: four sines, additive: an organ
    {0, 0, 0, 0, 0, 0, 0.25f, 0.25f, 0.25f, 0.25f},
};

int zone(uint8_t value, int zones) {
    const int z = int(value) * zones / 128;
    return z < zones - 1 ? z : zones - 1;
}

// The OSC page arrives with the VA overhaul (dsp/track.hpp, kOscFirst). Until a build has it,
// the four bytes read as their defaults: no detune, no fine offset, no keytrack, carrier 1.
template <int N>
uint8_t osc_byte(const uint8_t (&v)[N], int k) {
    constexpr int first = kAsrFirst + kAsrParams;
    if constexpr (N >= first + 4) {
        return v[first + k];
    } else {
        return k == 1 ? 64 : 0;
    }
}

// And the SCN page, whose first slot is WAV (the same guard as osc_byte).
template <int N>
uint8_t scn_byte(const uint8_t (&v)[N], int k) {
    if constexpr (N >= kScnFirst + 4) {
        return v[kScnFirst + k];
    } else {
        return 0;
    }
}

}  // namespace

const float *fm_wave_table(int wave) {
    static float table[kFmWaves][STRATA_FM_SINE_SIZE + 1];
    static bool filled = false;
    if (!filled) {
        constexpr float kStep = 1.0f / float(STRATA_FM_SINE_SIZE);
        constexpr float kHalfMean = 0.31830989f;   // 1 / pi: the half sine's DC
        for (int i = 0; i < STRATA_FM_SINE_SIZE; i++) {
            const float sine = enaga::dsp::sin_turns(float(i) * kStep);
            const bool first_half = i < STRATA_FM_SINE_SIZE / 2;
            table[0][i] = sine;
            table[1][i] = sine * (sine < 0.0f ? -sine : sine);
            table[2][i] = (first_half ? sine : 0.0f) - kHalfMean;
            table[3][i] = first_half ? enaga::dsp::sin_turns(float(2 * i) * kStep) : 0.0f;
        }
        for (int w = 0; w < kFmWaves; w++) table[w][STRATA_FM_SINE_SIZE] = table[w][0];
        filled = true;
    }
    return table[wave < 0 ? 0 : (wave < kFmWaves ? wave : kFmWaves - 1)];
}

const float *fm_sine_table() { return fm_wave_table(0); }

float fm_wave_band(int wave) {
    static constexpr float kBand[kFmWaves] = {1.0f, 3.0f, 4.0f, 8.0f};
    return kBand[wave < 0 ? 0 : (wave < kFmWaves ? wave : kFmWaves - 1)];
}

int fm_wave(uint8_t value) { return value < uint8_t(kFmWaves) ? int(value) : kFmWaves - 1; }

const char *fm_wave_name(int wave) {
    static const char *const names[kFmWaves] = {"SIN", "SIN2", "HALF", "DBL"};
    return names[wave < 0 ? 0 : (wave < kFmWaves ? wave : kFmWaves - 1)];
}

namespace {

// How far up a carrier's sidebands may reach by Carson's estimate, as a fraction of the rate,
// for each algorithm. Above 0.5 they fold back down as inharmonic tones -- FM's aliasing, which
// was loud: the stack (ALG 1) at IDX 90 on middle C had a folded tone 12 dB under the loudest
// harmonic, and 9 dB on C6, with the old per-pair cap. Carson's rule is pessimistic through the
// stack (the far sidebands it counts are weak), so its limit is set by measurement
// (tools/sound_probe.py), not at 0.5: at 1.0 the strongest fold under 5 kHz is 45-56 dB down,
// about the VA oscillators' own floor, and middle C keeps 20x of its 23x brightness; at 0.625
// it was -93 dB but only 9x bright, and at 1.5 -28 dB.
//
// That held for the stack alone. A plain pair (5, 6, 7) is what Carson's rule describes, and
// its last sidebands are strong: at 1.0 a pair at RAT 3 to 14 with IDX 100-127 folded tones
// 2-8 dB under the loudest harmonic below 5 kHz, and up to 2 dB OVER it in 5-12 kHz, from C4
// up; the branched chains (2, 3, 4) 19-24 dB under, from C3 up (engine review 2026-12-09).
// The pairs take Carson's own limit, the chains 0.8; the strongest fold under 5 kHz is then
// 38-49 dB down on the chains and 50-74 on the pairs, RAT 14 above C6 aside (its modulator
// passes 14 kHz there). At velocity 100 only GLASS on C6 and HORN on C5 and C6 lose
// brightness among the presets.
constexpr float kBandLimit[kFmAlgorithms] = {1.0f, 0.8f, 0.8f, 0.8f, 0.5f, 0.5f, 0.5f, 1.0f};

// The highest frequency each carrier reaches at index `turns` (fm_index_cap). Carson's rule
// for a sine is (I + 1) fm; the `min(I, 1)` makes the +1 fade in from I = 0, where a link with
// no index adds nothing.
float fm_band(const Algorithm &a, const float f[4], float b4, float turns) {
    const float rad = 6.2831853f * turns;
    const float q = rad + (rad < 1.0f ? rad : 1.0f);
    const float b3 = f[2] + a.m34 * q * b4;
    const float b2 = f[1] + q * (a.m23 * b3 + a.m24 * b4);
    const float b1 = f[0] + q * (a.m12 * b2 + a.m13 * b3 + a.m14 * b4);
    float top = a.c1 > 0.0f ? b1 : 0.0f;
    top = a.c2 > 0.0f && b2 > top ? b2 : top;
    top = a.c3 > 0.0f && b3 > top ? b3 : top;
    top = a.c4 > 0.0f && b4 > top ? b4 : top;
    return top;
}

float index_cap(const Algorithm &a, const float f_in[4], float feedback, float limit,
                float wave_band) {
    // The modulator pair's wave: its harmonics are there before any modulation.
    const float f[4] = {f_in[0], f_in[1] * wave_band, f_in[2], f_in[3] * wave_band};
    // Op 4's own band with its feedback, which is self-modulation of index FBK.
    const float fb_rad = 6.2831853f * feedback;
    const float b4 = f[3] * (1.0f + fb_rad + (fb_rad < 1.0f ? fb_rad : 1.0f));
    // A modulator past Nyquist cannot be played at all (its increment is clamped, so it would
    // sound at the wrong frequency): no index. RAT 14 on a high note is the case.
    const bool mod2 = a.m12 > 0.0f, mod3 = a.m13 + a.m23 > 0.0f, mod4 = a.m14 + a.m24 + a.m34 > 0.0f;
    if ((mod2 && f_in[1] >= 0.45f) || (mod3 && f_in[2] >= 0.45f) || (mod4 && f_in[3] >= 0.45f)) {
        return 0.0f;
    }
    if (fm_band(a, f, b4, kIndexMaxTurns) <= limit) return kIndexMaxTurns;
    if (fm_band(a, f, b4, 0.0f) >= limit) return 0.0f;
    float lo = 0.0f, hi = kIndexMaxTurns;
    for (int i = 0; i < 16; i++) {
        const float mid = 0.5f * (lo + hi);
        if (fm_band(a, f, b4, mid) <= limit) lo = mid;
        else hi = mid;
    }
    return lo;
}

}  // namespace

float fm_index_cap(int algorithm, const float f_in[4], float feedback, float limit,
                   float wave_band) {
    return index_cap(kAlgorithms[algorithm < 0 ? 0 : algorithm % kFmAlgorithms], f_in, feedback,
                     limit, wave_band);
}

float fm_pair_cap(int pair, const float f_in[4], float feedback, float limit, float wave_band) {
    // The two-pair algorithm with the other pair's link and output taken out.
    Algorithm a = kAlgorithms[4];
    if (pair == 0) {
        a.m34 = 0.0f;
        a.c3 = 0.0f;
    } else {
        a.m12 = 0.0f;
        a.c1 = 0.0f;
    }
    return index_cap(a, f_in, feedback, limit, wave_band);
}

float fm_ratio_b(uint8_t value) {
    if (value == 0) return 0.0f;
    const int z = (int(value) - 1) * kFmRatiosB / 127;
    return kRatiosB[z < kFmRatiosB - 1 ? z : kFmRatiosB - 1];
}

int fm_algorithm(uint8_t value) { return zone(value, kFmAlgorithms); }
float fm_ratio(uint8_t value) { return kRatios[zone(value, kFmRatios)]; }
float fm_fine(uint8_t value) { return float(int(value) - 64) * (1.0f / 128.0f); }
float fm_carrier_ratio(uint8_t value) { return kCarriers[zone(value, 5)]; }
float fm_detune_cents(uint8_t value) {
    const float u = float(value) * (1.0f / 127.0f);
    return kDetuneMaxCents * u * u;
}

FmSettings FmSettings::make(const TrackParams &params, float rate, float inv_rate) {
    FmSettings s;
    s.rate = rate;
    s.inv_rate = inv_rate;
    s.algorithm = fm_algorithm(params.get(0));
    s.wave = fm_wave(scn_byte(params.v, 0));

    const float mod = fm_ratio(params.get(1)) + fm_fine(osc_byte(params.v, 1));
    const float car = fm_carrier_ratio(osc_byte(params.v, 3));
    const float cents = fm_detune_cents(osc_byte(params.v, 0));
    const float spread = semitones(cents * 0.01f);
    s.ratio[0] = car;
    s.ratio[1] = mod > 0.05f ? mod : 0.05f;
    s.ratio[2] = car * spread;
    // RT4 (OPS knob C): operator 4 at its own ratio, 0 RAT's as it always was.
    const float rt4 = fm_ratio_b(scn_byte(params.v, 2));
    s.ratio[3] = (rt4 > 0.0f ? rt4 : s.ratio[1]) * spread;
    // Operator 4's index keeps operator 2's deviation where 2 modulates (algorithms 1-5); on 6
    // and 7 operator 2 is a carrier and 4 the only modulator, so it keeps IDX as it is.
    s.index_b = rt4 > 0.0f && s.algorithm <= 4 ? s.ratio[1] * reciprocal(rt4) : 1.0f;
    s.split_pairs = rt4 > 0.0f && s.algorithm == 4;
    // DET pulls operators 3 and 4 sharp. Where 3 or 4 is a carrier beside 1 or 2 (algorithms 5
    // to 8), the ear hears the beating mix at its power-weighted mean, so the whole voice would
    // sit sharp of the note: 12.5 cents at DET 127 on the two pairs. The voice moves down by the
    // sharp carriers' share of the power at the note, so the detune spreads either side of it.
    // On the pairs (5) and the organ (8) that is half: 1 against 3, 2 against 4. On 6 and 7 it
    // is 3 against 1, and against 2 as well where RAT puts it on 1 (the two then add in phase,
    // twice the amplitude, so 3 has a fifth of the power). The stacks (1 to 4) have one
    // carrier, operator 1, which DET never moves.
    const float sharp_share = s.algorithm == 4 || s.algorithm == 7 ? 0.5f
                              : s.algorithm == 5 || s.algorithm == 6
                                  ? (s.ratio[1] == s.ratio[0] ? 0.2f : 0.5f)
                                  : 0.0f;
    if (sharp_share > 0.0f && cents > 0.0f) {
        const float centre = semitones(-sharp_share * cents * 0.01f);
        for (float &r : s.ratio) r *= centre;
    }

    const float idx = params.unit(2);
    s.index = kIndexMaxTurns * idx * idx;
    s.feedback = kFeedbackMaxTurns * params.unit(3);
    s.index_env = params.unit(9);
    s.velocity_index = params.unit(10);
    s.accent_index = float(scn_byte(params.v, 1)) * (1.0f / 127.0f);
    s.keytrack = float(osc_byte(params.v, 2)) * (1.0f / 127.0f);
    const float lvl = params.unit(11);
    s.out_gain = kLevelMax * lvl * lvl;

    s.decay_s = kDecayLowS * exp2(kDecayOctaves * params.unit(8));
    const float attack_s = va_attack_seconds(params.get(Page::asr, 0));
    s.sustain = params.unit(Page::asr, 1);
    const float release_s = va_release_seconds(params.get(Page::asr, 2));
    const float index_sustain = params.unit(Page::asr, 3);
    s.amp_shape = EnvelopeShape::make(attack_s, s.decay_s, s.sustain, release_s, rate);
    s.index_shape = EnvelopeShape::make(attack_s, s.decay_s * kIndexDecayShare, index_sustain,
                                        release_s * kIndexDecayShare,
                                        rate * (1.0f / float(FmVoice::kControl)));
    const uint8_t dc4 = scn_byte(params.v, 3);
    if (dc4 == 0) {
        s.index_b_shape = s.index_shape;
    } else {
        const float share = kIndexDecayShare * exp2(-kIndexDecayBOctaves * float(dc4) * (1.0f / 127.0f));
        s.index_b_shape = EnvelopeShape::make(attack_s, s.decay_s * share, index_sustain,
                                              release_s * share,
                                              rate * (1.0f / float(FmVoice::kControl)));
    }
    return s;
}

void FmVoice::reset() {
    (void)fm_sine_table();
    amp_.kill();
    index_env_.kill();
    index_env_b_.kill();
    state_ = strata_fm_state{};
    for (float &i : index_) i = 0.0f;
    fb_ = 0.0f;
    level_ = -1.0f;
    fresh_ = true;
    new_note_ = true;
    choke_left_ = 0;
    choke_gain_ = 1.0f;
}

void FmVoice::kill() {
    amp_.kill();
    index_env_.kill();
    index_env_b_.kill();
    choke_left_ = 0;
    choke_gain_ = 1.0f;
}

void FmVoice::gate_on() {
    // A voice taken while silent starts its operators from zero, so every note of a patch has
    // the same attack; one retriggered while sounding keeps its phases, since a jump there clicks.
    const bool sounding_now = sounding();
    if (!sounding_now) {
        state_ = strata_fm_state{};
        level_ = -1.0f;
    }
    amp_.gate_on();
    // The index envelope starts from nothing on a note from silence, and from where it is on a
    // voice re-struck while it sounds (a repeated note, a common tone held across chords), as
    // the amplitude does; and the index ramps there across the first slice. Snapping it to the
    // new envelope's start stepped the modulation under a sounding carrier: a click, up to the
    // note's own level on a bright held pad (engine review 2026-12-09).
    index_env_.gate_on(!sounding_now);
    index_env_b_.gate_on(!sounding_now);   // DC4's, the same way
    fresh_ = !sounding_now;
    new_note_ = true;
    choke_left_ = 0;
    choke_gain_ = 1.0f;
}

void FmVoice::choke() {
    if (!sounding() || choke_left_ > 0) return;
    choke_left_ = kChokeFrames;
    choke_step_ = choke_gain_ * (1.0f / float(kChokeFrames));
}

void FmVoice::run(const FmSettings &s, float *out, int n, float *env) {
    if (n <= 0) return;
    // --- control rate: the operators' increments and the indices this slice ramps to ---
    // The note with VariSpeed on it; at rest the sum is the note to the bit.
    const float pitch = note_ + s.pitch_mod;
    const float hz = 440.0f * semitones(pitch - 69.0f);
    const float base = hz * s.inv_rate;
    strata_fm_block b{};
    b.sine = fm_sine_table();
    for (int op = 0; op < 4; op++) {
        float inc = base * s.ratio[op];
        inc = inc < 0.49f ? inc : 0.49f;
        b.inc[op] = uint32_t(inc * 4294967296.0f);
    }
    // WAV, for this note: a variant whose harmonics would pass half the rate on this note reads
    // the sine instead, since a table is not band-limited and they would fold straight back.
    // Chosen when the note starts or the knob moves, not every slice, so VariSpeed cannot swap
    // the table under a ringing note.
    if (new_note_ || s.wave != wave_asked_) {
        new_note_ = false;
        wave_asked_ = s.wave;
        const float top = s.ratio[1] > s.ratio[3] ? s.ratio[1] : s.ratio[3];
        wave_ = base * top * fm_wave_band(s.wave) < 0.5f ? s.wave : 0;
    }
    b.wave = fm_wave_table(wave_);
    const Algorithm &a = kAlgorithms[s.algorithm];
    b.m12 = a.m12;
    b.m13 = a.m13;
    b.m14 = a.m14;
    b.m23 = a.m23;
    b.m24 = a.m24;
    b.m34 = a.m34;
    b.c[0] = a.c1;
    b.c[1] = a.c2;
    b.c[2] = a.c3;
    b.c[3] = a.c4;

    const float ienv = index_env_.step(s.index_shape);
    // Operator 4's own envelope (DC4); at DC4 0 its shape is index_shape and it steps to ienv.
    const float ienv_b = index_env_b_.step(s.index_b_shape);
    const float vel = (1.0f - s.velocity_index) + s.velocity_index * velocity_;
    // ACC: an accented note's index is up to twice the plain one's, so the accent bites as well
    // as being louder. Before the cap below, which holds an accent as it holds a turn of IDX.
    const float acc = accent_ ? 1.0f + kAccentIndex * s.accent_index : 1.0f;
    // BRT: the index falls with the key above middle C, so high notes do not turn to glass.
    const float brt = exp2(-s.keytrack * clamp((note_ - 60.0f) * (1.0f / 12.0f), 0.0f, 6.0f));
    float index = s.index * ((1.0f - s.index_env) + s.index_env * ienv);
    index *= vel;
    index *= acc;
    index *= brt;
    // The same products in the same order, so at RT4 0 and DC4 0 index_b is index to the bit.
    float index_b = s.index * ((1.0f - s.index_env) + s.index_env * ienv_b);
    index_b *= vel;
    index_b *= acc;
    index_b *= brt;
    index_b *= s.index_b;
    // An index whose sidebands would fold past Nyquist is capped, for the whole chain at once
    // (fm_index_cap): every link carries the same index, so one cap holds the algorithm's
    // balance and only lowers its brightness. Recomputed when the note or a knob moves.
    if (pitch != cap_note_ || s.algorithm != cap_algorithm_ || wave_ != cap_wave_ ||
        s.feedback != cap_feedback_ ||
        s.inv_rate != cap_inv_rate_ || s.ratio[0] != cap_ratio_[0] ||
        s.ratio[1] != cap_ratio_[1] || s.ratio[2] != cap_ratio_[2] || s.ratio[3] != cap_ratio_[3] ||
        s.split_pairs != cap_split_) {
        cap_split_ = s.split_pairs;
        cap_note_ = pitch;
        cap_algorithm_ = s.algorithm;
        cap_wave_ = wave_;
        cap_feedback_ = s.feedback;
        cap_inv_rate_ = s.inv_rate;
        float f[4];
        for (int op = 0; op < 4; op++) {
            cap_ratio_[op] = s.ratio[op];
            f[op] = base * s.ratio[op];
        }
        if (s.split_pairs) {
            // RT4 up on the two pairs: each pair at its own ratios takes its own cap.
            cap_ = fm_pair_cap(0, f, s.feedback, kBandLimit[s.algorithm], fm_wave_band(wave_));
            cap_b_ = fm_pair_cap(1, f, s.feedback, kBandLimit[s.algorithm], fm_wave_band(wave_));
        } else {
            cap_ = fm_index_cap(s.algorithm, f, s.feedback, kBandLimit[s.algorithm],
                                fm_wave_band(wave_));
            cap_b_ = cap_;
        }
    }
    float target[3];
    target[0] = clamp(index, 0.0f, cap_);
    target[1] = target[0];
    target[2] = clamp(index_b, 0.0f, cap_b_);
    if (fresh_) {
        for (int m = 0; m < 3; m++) index_[m] = target[m];
        fb_ = s.feedback;
        fresh_ = false;
    }
    const float inv_n = reciprocal(float(n));
    b.i2 = index_[0];
    b.i3 = index_[1];
    b.i4 = index_[2];
    b.fb = fb_;
    b.di2 = (target[0] - index_[0]) * inv_n;
    b.di3 = (target[1] - index_[1]) * inv_n;
    b.di4 = (target[2] - index_[2]) * inv_n;
    b.dfb = (s.feedback - fb_) * inv_n;
    for (int m = 0; m < 3; m++) index_[m] = target[m];
    fb_ = s.feedback;

    // --- the amplitude envelope at the sample rate, with the level and any choke in it ---
    // Velocity and accent reach the level as well as the index (VEL): a part played softly is
    // quieter, not only duller. Around 100, the sequencer's default, where the factor is exactly
    // 1 -- so a pattern at the default velocity plays at the level it always did -- and with the
    // VA voice's slope and accent: velocity 127 is 1.5 dB up, 40 is 4.8 dB down, 1 is 10 dB down.
    amp_.render(env, n, s.amp_shape);
    const float level = s.out_gain * (1.0f + kVelocityLevel * (velocity_ - kVelocityRef)) *
                        (accent_ ? kAccentGain : 1.0f);
    // A level that moved since the last slice (LVL turned or swept by the LFO, a scene, a
    // retrigger at another velocity) ramps there across this one, as the VA voice's gain does:
    // a step of it under a sounding note is a click, and a run of them a zipper.
    const float from = level_ < 0.0f ? level : level_;
    level_ = level;
    if (choke_left_ <= 0 && from == level) {
        for (int i = 0; i < n; i++) env[i] *= level;
    } else if (choke_left_ <= 0) {
        const float step = (level - from) * inv_n;
        for (int i = 0; i < n; i++) env[i] *= from + step * float(i + 1);
    } else {
        // A choke (the shared voice budget taking this voice): a straight fade to silence over
        // kChokeFrames, then the voice is free. Rare, so it can afford its branches.
        for (int i = 0; i < n; i++) {
            env[i] *= level * choke_gain_;
            choke_gain_ = choke_gain_ > choke_step_ ? choke_gain_ - choke_step_ : 0.0f;
            if (--choke_left_ == 0) {
                for (int j = i + 1; j < n; j++) env[j] = 0.0f;
                kill();
                break;
            }
        }
    }
    // FBK at 0 across the slice: the loop with no sample-to-sample chain (fmloops.h).
    if (b.fb == 0.0f && b.dfb == 0.0f) {
        strata_fm_add_free(out, n, env, &state_, &b);
    } else {
        strata_fm_add(out, n, env, &state_, &b);
    }
}

}  // namespace strata
