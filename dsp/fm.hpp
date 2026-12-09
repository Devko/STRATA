// FM: a four-operator FM voice for bells, tines, e-pianos, glassy pads and FM basses.
//
// PERC is STRATA's 2-operator FM drum. This is the melodic one: four sine operators in Yamaha's
// eight 4-operator algorithms (the TX81Z's), operator 4 with self-feedback. dsp/fmloops.h draws
// the network all eight share.
//
// The four operators get their ratios from two knobs, not four, so the machine stays dialable on
// a groovebox: the CARRIER pair (operators 1 and 3) sits at CAR, the MODULATOR pair (2 and 4) at
// RAT plus FIN, and DET pulls the second of each pair sharp. In the two-pair algorithm that is
// two detuned copies of one FM pair -- the thick, chorused sound of the classic FM e-piano -- and
// in the stack it is a modulator, carrier, modulator, carrier chain.
//
// Pages (the machine maps them; this voice reads only FmSettings):
//
//     SRC   ALG algorithm 1-8   RAT modulator ratio   IDX index           FBK op 4 feedback
//     AMP   DEC decay           IEN index envelope    VEL velocity>index  LVL level
//     OSC   DET pair detune     FIN ratio fine        BRT index keytrack  CAR carrier ratio
//     ASR   ATK attack          SUS sustain           REL release         FSU index sustain
//     OPS   WAV modulator wave  ACC accent to the index  (the SCN slots; two are free)
//
// WAV gives the modulator pair one of four waves, the sine and three of the TX81Z's variants of
// it, each a table the size of the sine's (fm_wave_table):
//
//     SIN   the sine: FM as it always was
//     SIN2  sin x |sin|: odd harmonics, the third 14 dB under the first. Hollow: reeds, clavs
//     HALF  the sine's upper half, then nothing: even harmonics, the second 7 dB under, and a
//           first harmonic of half the sine's, so the same IDX is mellower. Nasal: brass, organs
//     DBL   one cycle at twice the speed, then nothing: the first three harmonics about level.
//           Glassy and metallic at low IDX
//
// The carrier pair stays sine, so IDX 0 is still a pure tone -- except where an algorithm plays
// operator 2 or 4 straight out (6, 7 and 8), where the wave is heard as itself: on 8, the organ,
// WAV is a drawbar. The tables have no DC, which would thump on those; as a modulator DC is a
// fixed phase offset and inaudible.
//
// The index has its own envelope, faster than the amplitude's, because that is what makes FM
// percussive: a bright attack that mellows as the note rings (Chowning 1973). IEN says how much
// of IDX follows it -- 0 is a static timbre, 127 a timbre that decays to nothing.
#pragma once

#include <cstdint>

#include <enaga/dsp.hpp>

#include "fmloops.h"
#include "project.hpp"   // kKitFmWaves: WAV is a number
#include "track.hpp"

namespace strata {

constexpr int kFmAlgorithms = 8;
constexpr int kFmRatios = 8;
constexpr int kFmWaves = 4;
static_assert(kFmWaves == kKitFmWaves, "WAV's last number is the kit's limit for the slot");

// The knob zones, for the screen as well as for `make`.
int fm_algorithm(uint8_t value);          // 0..7
float fm_ratio(uint8_t value);            // RAT: 0.5, 1, 2, 3, 3.5, 4, 7, 14
float fm_fine(uint8_t value);             // FIN: -0.5..+0.5 added to RAT, 0 at 64
float fm_carrier_ratio(uint8_t value);    // CAR: 1, 0.5, 2, 3, 4
float fm_detune_cents(uint8_t value);     // DET: 0..25 cents
int fm_wave(uint8_t value);               // WAV: a number, 0..kFmWaves - 1; past the last is the last
const char *fm_wave_name(int wave);       // "SIN" "SIN2" "HALF" "DBL"

// The operators' sine table (fmloops.h), 4 KiB in BSS, filled on the first call. FmPoly::init
// and FmVoice::reset call it, so the fill never lands in the audio callback.
const float *fm_sine_table();
// The same for a WAV number: 0 is the sine's own table. All four are filled by the first call of
// either function (16 KiB of BSS together).
const float *fm_wave_table(int wave);
// How many times its own frequency a modulator with this wave reaches, for fm_index_cap: 1 for
// the sine, else about the last harmonic within 30 dB of its first, set by measurement
// (docs/DESIGN_NOTES.md, "FM4's OPS page").
float fm_wave_band(int wave);

// The largest index, in turns, that keeps every carrier's sidebands under `limit` (a fraction
// of the sample rate) for this algorithm, these operator frequencies (`f`, fractions of the
// rate) and op 4's feedback (turns). Carson's rule taken through the chain: an operator's band
// reaches its own frequency plus (I + 1) times the band of each operator modulating it, so in a
// stack the bands multiply, which a cap per pair does not see. Control rate, and only when the
// note or the settings change (FmVoice caches it): a bisection of 16 steps.
// `wave_band` is fm_wave_band of the modulator pair's wave: operators 2 and 4 count as that many
// times their frequency wide before any modulation.
float fm_index_cap(int algorithm, const float f[4], float feedback, float limit,
                   float wave_band = 1.0f);
// The same for one pair of the two-pair algorithm (5) alone: pair 0 is 2 > 1, pair 1 is 4 > 3.
// With RT4 the pairs sit at different ratios and each takes its own cap.
float fm_pair_cap(int pair, const float f[4], float feedback, float limit, float wave_band = 1.0f);
// RT4 (OPS knob C, slot 42): operator 4's own ratio. 0 is "RAT's" (the ratio it always had);
// past it, twelve ratios in zones (0.5 1 1.41 2 3 3.5 4 5 7 9 11 14).
float fm_ratio_b(uint8_t value);

struct FmSettings {
    // Reads SRC 0-3, AMP 8-11, the ASR page, the OSC page and the first SCN slot (WAV). Control rate, once per block.
    static FmSettings make(const TrackParams &params, float rate, float inv_rate);

    enaga::dsp::EnvelopeShape amp_shape{};
    enaga::dsp::EnvelopeShape index_shape{};   // stepped once per control slice
    // DC4 (OPS knob D, slot 43; the engine review of 2026-12-09): operator 4's index envelope,
    // its decay up to 32 times shorter. With DC4 at 0 it is index_shape itself, so the two
    // envelopes step to the same values bit for bit.
    enaga::dsp::EnvelopeShape index_b_shape{};
    // Operator 4's index against the others': 1 at RT4 0, else RAT / RT4 (the same frequency
    // deviation: a modulator twice as high gets half the index, so its band stays the width IDX
    // sets and a 14:1 tine is a ding, not a wall of sidebands).
    float index_b = 1.0f;
    bool split_pairs = false;     // RT4 up on the two-pair algorithm: each pair its own cap
    int algorithm = 0;
    int wave = 0;                 // WAV, the modulator pair's table
    float accent_index = 0.0f;    // ACC, 0-1: how far an accent lifts the index (x2 at 1)
    float ratio[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float index = 0.0f;           // IDX, turns of the target's phase at the envelope's peak
    float index_env = 0.0f;       // IEN, 0-1: the part of the index the envelope moves
    float velocity_index = 0.0f;  // VEL, 0-1
    float keytrack = 0.0f;        // BRT, 0-1: the index falls this many octaves' worth per octave
    float feedback = 0.0f;        // FBK, turns
    float decay_s = 0.5f;
    float sustain = 0.0f;
    float out_gain = 0.25f;       // LVL
    float rate = 48000.0f;
    float inv_rate = 1.0f / 48000.0f;
    // Semitones on every voice's pitch, held notes too (Machine::set_pitch_mod): VariSpeed. Not
    // from the knobs, so `make` leaves it 0 and FmPoly puts it back after each prepare.
    float pitch_mod = 0.0f;
};

class FmVoice {
public:
    static constexpr int kControl = 16;
    static constexpr float kSilent = 1e-4f;
    static constexpr int kChokeFrames = 64;

    void reset();
    void kill();
    void set_note(float note, float velocity, bool accent = false) {
        note_ = note;
        velocity_ = velocity;
        accent_ = accent;
    }
    void gate_on();
    void gate_off() {
        amp_.gate_off();
        index_env_.gate_off();
        index_env_b_.gate_off();
    }
    bool released() const { return amp_.stage() == enaga::dsp::Envelope::release; }
    bool sounding() const {
        const enaga::dsp::Envelope::Stage s = amp_.stage();
        return s != enaga::dsp::Envelope::idle &&
               (s == enaga::dsp::Envelope::attack || amp_.level() >= kSilent);
    }
    float amp_level() const { return amp_.level(); }
    float pitch() const { return note_; }
    void choke();
    bool choking() const { return choke_left_ > 0; }

    // One control slice of n frames (1..kControl), ADDED into out. `env` is a kControl-float
    // scratch buffer the caller owns.
    void run(const FmSettings &s, float *out, int n, float *env);

    // For tests: the wave the note reads (WAV, or 0 where its harmonics would fold).
    int wave() const { return wave_; }
    // For tests: the index the last slice ended on, per modulator (operators 2-4).
    float last_index(int op) const { return op >= 2 && op <= 4 ? index_[op - 2] : 0.0f; }

private:
    enaga::dsp::Envelope amp_, index_env_, index_env_b_;
    strata_fm_state state_{};
    float note_ = 60.0f;
    float velocity_ = 1.0f;
    bool accent_ = false;
    float index_[3] = {};     // where each modulator's index ramp ended
    float fb_ = 0.0f;
    // fm_index_cap for the note and settings it was computed for: recomputed only when one of
    // them moves, which is a note start or a knob turn, not every slice.
    float cap_ = 0.0f;
    float cap_b_ = 0.0f;          // operator 4's links' (cap_ unless split_pairs)
    bool cap_split_ = false;
    float cap_note_ = -1.0f;
    float cap_ratio_[4] = {};
    float cap_feedback_ = -1.0f;
    float cap_inv_rate_ = 0.0f;
    int cap_algorithm_ = -1;
    int cap_wave_ = -1;
    int wave_ = 0;            // the table this note reads: WAV, or the sine where WAV would fold
    int wave_asked_ = -1;
    bool fresh_ = true;       // the first slice of a note from silence: no ramp from the last index
    bool new_note_ = true;    // a gate_on since the last slice: WAV is chosen for the note again
    int choke_left_ = 0;
    float choke_step_ = 0.0f;
    float choke_gain_ = 1.0f;
    // The output level the last slice ended on (LVL, velocity, accent), so a change of it ramps
    // across the next slice instead of stepping: -1 when the voice starts from silence.
    float level_ = -1.0f;
};

}  // namespace strata
