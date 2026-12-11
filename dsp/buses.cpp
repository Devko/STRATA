// The mixer, the two sends and the master chain. dsp/buses.hpp has the block protocol.
//
// --- what is expected to dominate -----------------------------------------------------------
//
// Delay and reverb measured 16% of the block together (docs/SPEC.md, "CPU and memory budget"),
// more than all 18 voices put together, and they are a FIXED tax: they cost the same whether
// one track sounds or eight. Two things here are aimed squarely at that:
//
//   * Both sends stop running once nothing has fed them for a whole tail. Feeding is tracked by
//     the send gains the chains report, which the app only sets on tracks that are sounding, so
//     a kit with the sends at zero pays nothing for either effect instead of 16%.
//   * The sends are mono, which is where a track's send cost goes from three bus passes to one.
//
// Expected order, per block: reverb (eight damped lines plus four all-passes, all per sample)
// first by a wide margin, then the delay (two interpolated taps and the tone filter), then the
// master's limiter (a cubic per sample per channel) and DJ filter (two cascades), then
// everything else. The master's glue compressor is deliberately NOT per sample: its detector is
// the block's peak and its gain is one value a block, ramped across the block with the output
// level in a single pass, which is 1.33 ms of attack quantisation and perhaps a twentieth of
// the cost of a per-sample detector.
//
// The master's four hand-written loops -- the peak detector, the gain ramp, the limiter and the
// interleave -- are the fixed tax that runs on every block however few tracks sound, so they
// live in dsp/masterloops.ti.c, which build_app.py sends to cl6x while this file goes through
// GCC (CLAUDE.md's *.ti.c rule; docs/archive/BUDGET_MILESTONES.md, M2, has the figures). The arithmetic moved
// unchanged.
#include "buses.hpp"

#include "masterloops.h"
#include "chainloops.h"
#include "filterloops.h"
#include "sendloops.h"

#include <cstddef>

namespace strata {
namespace {

// The chorus's sweep range, and how many blocks it runs on unfed: its line holds at most 9 ms
// (1.66 ms plus 7.3 ms of depth), which is 7 blocks of 64 at 48 kHz; 16 leaves room. Its sweep
// and tone are the Juno-60 chorus's (sendloops.h).
constexpr float kChorusRateLowHz = 0.05f;
constexpr float kChorusRateHighHz = 5.0f;
constexpr int kChorusTailBlocks = 16;
constexpr float kChorusShortestSeconds = 0.00166f;
constexpr float kChorusSpanSeconds = 0.00732f;
constexpr float kChorusToneHz = 8000.0f;

// RDR RLP, the reverb return's rumble stage: drive up to 16x (+24 dB), the 24 dB low-pass from
// 250 Hz (bright enough to keep a body) down to 60 Hz (the sub alone). The low-pass is two
// Butterworth stages (k = sqrt 2, a Linkwitz-Riley 24 dB), so it never rings.
constexpr float kReturnDriveMax = 16.0f;
constexpr float kReturnLowPassLowHz = 60.0f;
constexpr float kReturnLowPassHighHz = 250.0f;
constexpr float kReturnLowPassK = 1.41421356f;   // sqrt 2: Butterworth
// The drum bus: DRV's top (+12 dB) and its makeup (half the drive back, in dB), the BOM
// resonance's Q and its gain at the top, the bus's high-pass, and GLU's detector and curve
// (threshold -18 dB, up to 4:1 at the top, 10 ms attack and 120 ms release per block).
constexpr float kDrumDriveOctaves = 2.0f;
constexpr float kDrumAsymmetry = 0.8f;
constexpr float kDrumBoomK = 0.125f;          // 1 / Q, Q = 8
constexpr float kDrumBoomGain = 0.5f;
constexpr float kDrumHighPassHz = 27.0f;
constexpr float kDrumDcPole = 0.998953f;      // the insert chain's (chain.cpp, kDcPole)
constexpr float kDrumGlueThreshold = 0.125f;  // -18 dB
constexpr float kDrumGlueSlopeMax = 0.75f;    // 1 - 1/4: 4:1
constexpr float kDrumGlueAttackS = 0.010f;
constexpr float kDrumGlueReleaseS = 0.120f;
// OTT: the band's corner, the level it lifts towards (-18 dB RMS), its ceiling (+12 dB), the
// level under which it does nothing (-60 dB: silence is not lifted), and how fast the lift rises
// as the band falls (100 ms) and drops as it rises (5 ms).
constexpr float kDrumLowHz = 120.0f;
constexpr float kDrumLowTarget = 0.125f;
constexpr float kDrumLowMaxGain = 4.0f;
constexpr float kDrumLowFloor = 0.001f;
constexpr float kDrumLowRiseS = 0.100f;
constexpr float kDrumLowFallS = 0.005f;
// Its detector: the band's mean square smoothed over 30 ms. A block is 1.3 ms, a fraction of a
// 50 Hz cycle, so one block's level alone swings from nothing to the peak and back.
constexpr float kDrumLowDetectS = 0.030f;
// MNO's span: 40 Hz (the kick's fundamental alone) to 200 Hz (a bass line's body too).
constexpr float kMonoLowLowHz = 40.0f;
constexpr float kMonoLowHighHz = 200.0f;

float clamp_to(float value, float low, float high) {
    const float lowered = value < low ? low : value;
    return lowered > high ? high : lowered;
}

}  // namespace

// --- the send and master fields, by index ---------------------------------------------------
//
// Every setter CLAMPS to the range its field's comment in buses.hpp states, and that is the point
// of routing them through here rather than letting a caller assign: a reverb decay of 0 is a
// divide waiting to happen and a feedback of 1.0 is a delay that never stops growing. The UI
// clamps too, but the UI is not the only caller -- a loaded file is one, and a file can hold
// anything.

bool send_field_set(SendSettings &settings, uint8_t field, float value) {
    switch (SendField(field)) {
        case SendField::delay_seconds:
            // Up to the LONG delay's limit: the classic delay clamps to its own 2 s when it
            // resolves, so a slow 1/1 still lands there exactly as it always did.
            settings.delay_seconds = clamp_to(value, 0.001f, Mixer::kMaxLongDelaySeconds);
            return true;
        case SendField::delay_feedback:
            settings.delay_feedback = clamp_to(value, 0.0f, 0.95f);
            return true;
        case SendField::delay_tone:
            settings.delay_tone = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::delay_ping_pong:
            settings.delay_ping_pong = value >= 0.5f;
            return true;
        case SendField::delay_level:
            settings.delay_level = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::delay_to_reverb:
            settings.delay_to_reverb = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::reverb_decay_s:
            settings.reverb_decay_s = clamp_to(value, 0.2f, 30.0f);
            return true;
        case SendField::reverb_damping:
            settings.reverb_damping = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::reverb_high_pass_hz:
            settings.reverb_high_pass_hz = clamp_to(value, 20.0f, 2000.0f);
            return true;
        case SendField::reverb_level:
            settings.reverb_level = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::delay_mode:
            settings.delay_long = value >= 0.5f;
            return true;
        case SendField::delay_multiplier:
            settings.delay_multiplier = clamp_to(value, 1.0f, 8.0f);
            return true;
        case SendField::delay_wow:
            settings.delay_wow = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::delay_diffusion:
            settings.delay_diffusion = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::delay_low_cut_hz:
            settings.delay_low_cut_hz = clamp_to(value, 20.0f, 1000.0f);
            return true;
        case SendField::reverb_mode:
            settings.reverb_hall = value >= 0.5f;
            return true;
        case SendField::reverb_size:
            settings.reverb_size = clamp_to(value, HallReverb::kMinSize, HallReverb::kMaxSize);
            return true;
        case SendField::reverb_mod:
            settings.reverb_mod = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::reverb_shimmer:
            settings.reverb_shimmer = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::chorus_rate:
            settings.chorus_rate_hz = clamp_to(value, kChorusRateLowHz, kChorusRateHighHz);
            return true;
        case SendField::chorus_depth:
            settings.chorus_depth = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::chorus_level:
            settings.chorus_level = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::chorus_to_reverb:
            settings.chorus_to_reverb = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::reverb_duck:
            settings.reverb_duck = clamp_to(value, 0.0f, 1.0f);
            return true;
        case SendField::reverb_drive:
            settings.reverb_drive = clamp_to(value, 1.0f, kReturnDriveMax);
            return true;
        case SendField::reverb_low_pass:
            // 0 is off; anything else within the knob's span.
            settings.reverb_low_pass_hz =
                value <= 0.0f ? 0.0f : clamp_to(value, kReturnLowPassLowHz, kReturnLowPassHighHz);
            return true;
        default:
            return false;
    }
}

float send_field_get(const SendSettings &settings, uint8_t field) {
    switch (SendField(field)) {
        case SendField::delay_seconds:       return settings.delay_seconds;
        case SendField::delay_feedback:      return settings.delay_feedback;
        case SendField::delay_tone:          return settings.delay_tone;
        case SendField::delay_ping_pong:     return settings.delay_ping_pong ? 1.0f : 0.0f;
        case SendField::delay_level:         return settings.delay_level;
        case SendField::delay_to_reverb:     return settings.delay_to_reverb;
        case SendField::reverb_decay_s:      return settings.reverb_decay_s;
        case SendField::reverb_damping:      return settings.reverb_damping;
        case SendField::reverb_high_pass_hz: return settings.reverb_high_pass_hz;
        case SendField::reverb_level:        return settings.reverb_level;
        case SendField::delay_mode:          return settings.delay_long ? 1.0f : 0.0f;
        case SendField::delay_multiplier:    return settings.delay_multiplier;
        case SendField::delay_wow:           return settings.delay_wow;
        case SendField::delay_diffusion:     return settings.delay_diffusion;
        case SendField::delay_low_cut_hz:    return settings.delay_low_cut_hz;
        case SendField::reverb_mode:         return settings.reverb_hall ? 1.0f : 0.0f;
        case SendField::reverb_size:         return settings.reverb_size;
        case SendField::reverb_mod:          return settings.reverb_mod;
        case SendField::reverb_shimmer:      return settings.reverb_shimmer;
        case SendField::chorus_rate:         return settings.chorus_rate_hz;
        case SendField::chorus_depth:        return settings.chorus_depth;
        case SendField::chorus_level:        return settings.chorus_level;
        case SendField::chorus_to_reverb:    return settings.chorus_to_reverb;
        case SendField::reverb_duck:         return settings.reverb_duck;
        case SendField::reverb_drive:        return settings.reverb_drive;
        case SendField::reverb_low_pass:     return settings.reverb_low_pass_hz;
        default:                             return 0.0f;
    }
}

const char *send_field_name(uint8_t field) {
    static const char *const names[] = {"TIM", "FBK", "TON", "PNG", "LVL", "D>R", "DEC",
                                        "DMP", "HPF", "LVL", "TYP", "MUL", "WOW", "DIF",
                                        "LCT", "TYP", "SIZ", "MOD", "SHM", "RAT", "DEP",
                                        "LVL", "C>R", "RDK", "RDR", "RLP"};
    static_assert(sizeof(names) / sizeof(names[0]) == std::size_t(SendField::count),
                  "a send field without a name");
    return field < uint8_t(SendField::count) ? names[field] : "---";
}

bool master_field_set(MasterSettings &settings, uint8_t field, float value) {
    switch (MasterField(field)) {
        case MasterField::dj:
            settings.dj = clamp_to(value, -1.0f, 1.0f);      // signed: low-pass below 0
            return true;
        case MasterField::compressor:
            settings.compressor = clamp_to(value, 0.0f, 1.0f);
            return true;
        case MasterField::limit:
            // The same window `resolve_master` honours, not a wider one: a field that reads back
            // 0.05 while the limiter is running at 0.1 is a lie to whoever draws it. Not down to
            // 0, because a threshold of zero is a limiter that removes everything.
            settings.limit = clamp_to(value, 0.1f, 0.98f);
            return true;
        case MasterField::level:
            settings.level = clamp_to(value, 0.0f, 1.0f);
            return true;
        case MasterField::eq_low:
            settings.eq_low = clamp_to(value, 0.0f, 2.0f);
            return true;
        case MasterField::eq_mid:
            settings.eq_mid = clamp_to(value, 0.0f, 2.0f);
            return true;
        case MasterField::eq_high:
            settings.eq_high = clamp_to(value, 0.0f, 2.0f);
            return true;
        case MasterField::push:
            settings.push = clamp_to(value, 1.0f, 4.0f);
            return true;
        case MasterField::clip:
            settings.clip = clamp_to(value, 1.0f, 4.0f);
            return true;
        case MasterField::mono_low:
            settings.mono_low_hz =
                value <= 0.0f ? 0.0f : clamp_to(value, kMonoLowLowHz, kMonoLowHighHz);
            return true;
        case MasterField::drum_drive:
            settings.drum_drive = clamp_to(value, 0.0f, 1.0f);
            return true;
        case MasterField::drum_boom:
            settings.drum_boom = clamp_to(value, 0.0f, 1.0f);
            return true;
        case MasterField::drum_glue:
            settings.drum_glue = clamp_to(value, 0.0f, 1.0f);
            return true;
        case MasterField::drum_low:
            settings.drum_low = clamp_to(value, 0.0f, 1.0f);
            return true;
        default:
            return false;
    }
}

float master_field_get(const MasterSettings &settings, uint8_t field) {
    switch (MasterField(field)) {
        case MasterField::dj:         return settings.dj;
        case MasterField::compressor: return settings.compressor;
        case MasterField::limit:      return settings.limit;
        case MasterField::level:      return settings.level;
        case MasterField::eq_low:     return settings.eq_low;
        case MasterField::eq_mid:     return settings.eq_mid;
        case MasterField::eq_high:    return settings.eq_high;
        case MasterField::push:       return settings.push;
        case MasterField::clip:       return settings.clip;
        case MasterField::mono_low:   return settings.mono_low_hz;
        case MasterField::drum_drive: return settings.drum_drive;
        case MasterField::drum_boom:  return settings.drum_boom;
        case MasterField::drum_glue:  return settings.drum_glue;
        case MasterField::drum_low:   return settings.drum_low;
        default:                      return 0.0f;
    }
}

const char *master_field_name(uint8_t field) {
    static const char *const names[] = {"DJ",  "CMP", "LIM", "LVL", "LOW",
                                        "MID", "HI",  "PSH", "CLP", "MNO",
                                        "DRV", "BOM", "GLU", "OTT"};
    static_assert(sizeof(names) / sizeof(names[0]) == std::size_t(MasterField::count),
                  "a master field without a name");
    return field < uint8_t(MasterField::count) ? names[field] : "---";
}

// --- the encoder domain ---------------------------------------------------------------------
//
// A byte is what the encoder produces and what PROJECT.BIN stores (core/project.hpp says why).
// These turn one into the value the mixer runs on. They are CONTROL RATE at most -- a knob move
// or a project load -- so the two exponential fields are allowed their exp2.

namespace {

// 0..127 as 0..1. 1/127 rather than 1/128 so that 127 is exactly 1.0: a level knob at the top
// must be unity gain, not 0.992 of it.
constexpr float kByteScale = 1.0f / 127.0f;

float byte_unit(uint8_t byte) { return float(byte > 127 ? 127 : byte) * kByteScale; }

// Exponential, for the two fields where equal encoder steps should be equal musical steps: a
// reverb decay knob that is linear in seconds spends four fifths of its travel in cathedrals.
float byte_exponential(uint8_t byte, float low, float octaves) {
    return low * enaga::dsp::exp2(octaves * byte_unit(byte));
}

// The delay's divisions, in BEATS -- quarter notes, which is what a tempo in BPM counts.
// Straight, triplet and dotted, shortest first, so that turning the encoder up makes the delay
// longer. 1/1 is a bar of 4/4; at 130 BPM that is 1.85 s, just inside Mixer::kMaxDelaySeconds,
// and a slower tempo is clamped there by `send_field_set`.
constexpr float kDivisionBeats[kDelayDivisions] = {
    0.125f,          // 1/32
    1.0f / 6.0f,     // 1/16T
    0.25f,           // 1/16
    1.0f / 3.0f,     // 1/8T
    0.5f,            // 1/8
    0.75f,           // 1/8D
    1.0f,            // 1/4
    1.5f,            // 1/4D
    2.0f,            // 1/2
    4.0f,            // 1/1
};


}  // namespace

namespace {
constexpr int kMultipliers[kDelayMultipliers] = {1, 2, 3, 4, 6, 8};
}  // namespace

// The multiplier's bands, as the divisions' are: six of them across 0-127, each byte the middle.
int delay_multiplier_index(uint8_t byte) {
    const int index = int(byte > 127 ? 127 : byte) * kDelayMultipliers / 128;
    return index < kDelayMultipliers ? index : kDelayMultipliers - 1;
}

uint8_t delay_multiplier_byte(int index) {
    const int clamped =
        index < 0 ? 0 : (index >= kDelayMultipliers ? kDelayMultipliers - 1 : index);
    return uint8_t((clamped * 128 + 64) / kDelayMultipliers);
}

int delay_multiplier_value(uint8_t byte) { return kMultipliers[delay_multiplier_index(byte)]; }

int delay_division_index(uint8_t byte) {
    const int index = int(byte > 127 ? 127 : byte) * kDelayDivisions / 128;
    return index < kDelayDivisions ? index : kDelayDivisions - 1;
}

uint8_t delay_division_byte(int index) {
    const int clamped = index < 0 ? 0 : (index >= kDelayDivisions ? kDelayDivisions - 1 : index);
    // The MIDDLE of the band, not its edge. The bands are 12.8 bytes wide, not 12 -- 128 does
    // not divide by ten -- so this is (index + 1/2) * 128/10 in integers. Rounding it down to
    // twelve put the top division's byte in the band below it, and `delay_division_byte(9)`
    // read back as division 8.
    return uint8_t((clamped * 128 + 64) / kDelayDivisions);
}

const char *delay_division_name(uint8_t byte) {
    static const char *const names[kDelayDivisions] = {"1/32", "1/16T", "1/16", "1/8T", "1/8",
                                                       "1/8D", "1/4",   "1/4D", "1/2",  "1/1"};
    return names[delay_division_index(byte)];
}

float delay_division_seconds(uint8_t byte, float beat_seconds) {
    return kDivisionBeats[delay_division_index(byte)] * beat_seconds;
}

namespace {

uint8_t stepped(uint8_t byte, int delta) {
    const int value = int(byte) + delta;
    return uint8_t(value < 0 ? 0 : (value > 127 ? 127 : value));
}

}  // namespace

int send_field_click(uint8_t field) {
    switch (SendField(field)) {
        case SendField::delay_seconds:   return 1;    // a division
        case SendField::delay_ping_pong: return 1;    // a sign
        case SendField::delay_mode:      return 1;    // a sign
        case SendField::reverb_mode:     return 1;    // a sign
        case SendField::delay_multiplier: return 1;   // a multiplier
        default:                         return 2;    // a knob
    }
}

uint8_t send_byte_step(uint8_t field, uint8_t byte, int delta) {
    switch (SendField(field)) {
        case SendField::delay_seconds: {
            // One click is one DIVISION, and the ends HOLD rather than wrap: a delay that jumps
            // from a bar to a 32nd because the knob went one click too far is not a musical
            // control.
            const int index = delay_division_index(byte) + delta;
            return delay_division_byte(index < 0 ? 0
                                                 : (index >= kDelayDivisions ? kDelayDivisions - 1
                                                                             : index));
        }
        case SendField::delay_multiplier: {
            const int index = delay_multiplier_index(byte) + delta;
            return delay_multiplier_byte(index);
        }
        case SendField::delay_ping_pong:
        case SendField::delay_mode:
        case SendField::reverb_mode:
            // A switch, not a knob: either direction throws it.
            return delta > 0 ? 127 : (delta < 0 ? 0 : byte);
        default:
            return field < uint8_t(SendField::count) ? stepped(byte, delta) : byte;
    }
}

uint8_t master_byte_step(uint8_t field, uint8_t byte, int delta) {
    return field < uint8_t(MasterField::count) ? stepped(byte, delta) : byte;
}

float send_value_from_byte(uint8_t field, uint8_t byte, float beat_seconds) {
    switch (SendField(field)) {
        case SendField::delay_seconds:   return delay_division_seconds(byte, beat_seconds);
        case SendField::delay_feedback:  return byte_unit(byte) * 0.95f;
        case SendField::delay_tone:      return byte_unit(byte);
        // A switch, not a knob: the upper half of the encoder's travel is on.
        case SendField::delay_ping_pong: return byte >= 64 ? 1.0f : 0.0f;
        case SendField::delay_level:     return byte_unit(byte);
        case SendField::delay_to_reverb: return byte_unit(byte);
        // 0.2 s to 30 s: log2(150) octaves.
        case SendField::reverb_decay_s:  return byte_exponential(byte, 0.2f, 7.2288f);
        case SendField::reverb_damping:  return byte_unit(byte);
        // 20 Hz to 2 kHz: log2(100) octaves.
        case SendField::reverb_high_pass_hz: return byte_exponential(byte, 20.0f, 6.6439f);
        case SendField::reverb_level:    return byte_unit(byte);
        case SendField::delay_mode:      return byte >= 64 ? 1.0f : 0.0f;
        case SendField::delay_multiplier: return float(delay_multiplier_value(byte));
        case SendField::delay_wow:       return byte_unit(byte);
        case SendField::delay_diffusion: return byte_unit(byte);
        // 20 Hz to 1 kHz: log2(50) octaves.
        case SendField::delay_low_cut_hz: return byte_exponential(byte, 20.0f, 5.6439f);
        case SendField::reverb_mode:     return byte >= 64 ? 1.0f : 0.0f;
        // 0.35 to 1.8 times the hall's lines: log2(1.8 / 0.35) octaves.
        case SendField::reverb_size:     return byte_exponential(byte, 0.35f, 2.3626f);
        case SendField::reverb_mod:      return byte_unit(byte);
        case SendField::reverb_shimmer:  return byte_unit(byte);
        // 0.05 Hz to 5 Hz: log2(100) octaves, so the slow ensemble end has room.
        case SendField::chorus_rate:     return byte_exponential(byte, kChorusRateLowHz, 6.6439f);
        case SendField::chorus_depth:    return byte_unit(byte);
        case SendField::chorus_level:    return byte_unit(byte);
        case SendField::chorus_to_reverb: return byte_unit(byte);
        case SendField::reverb_duck:     return byte_unit(byte);
        // RDR: 0 off (1x), up to 16x (+24 dB) in equal dB steps.
        case SendField::reverb_drive:    return byte_exponential(byte, 1.0f, 4.0f);
        // RLP: 0 off; 1 is the knob's top corner and 127 its bottom, so turning it up darkens
        // the return into a rumble: 250 Hz down to 60 Hz, log2(250 / 60) octaves over 126 steps.
        case SendField::reverb_low_pass:
            return byte == 0 ? 0.0f
                             : kReturnLowPassHighHz *
                                   enaga::dsp::exp2(-2.0589f * float((byte > 127 ? 127 : byte) - 1) *
                                                    (1.0f / 126.0f));
        default:                         return 0.0f;
    }
}

float master_value_from_byte(uint8_t field, uint8_t byte) {
    switch (MasterField(field)) {
        // The one SIGNED field. 64 is exactly 0, which is the DJ filter's flat, bypassed centre,
        // so the two halves get 64 and 63 positions rather than a centre that is slightly on.
        case MasterField::dj:
            return byte <= 64 ? (float(byte) - 64.0f) * (1.0f / 64.0f)
                              : float(byte - 64) * (1.0f / 63.0f);
        case MasterField::compressor: return byte_unit(byte);
        case MasterField::limit:      return 0.1f + byte_unit(byte) * 0.88f;
        case MasterField::level:      return byte_unit(byte);
        // The kill EQ's bands: centred like the DJ filter, 64 exactly flat. Below it a square
        // law down to a kill at 0 (-12 dB half way down, which is where a DJ isolator's knob
        // starts to sound like a cut); above it up to +6 dB at 127.
        case MasterField::eq_low:
        case MasterField::eq_mid:
        case MasterField::eq_high: {
            if (byte >= 64) return 1.0f + float((byte > 127 ? 127 : byte) - 64) * (1.0f / 63.0f);
            const float u = float(byte) * (1.0f / 64.0f);
            return u * u;
        }
        // 0 to +12 dB in equal dB steps: 2^(2 * byte / 127), so 0 is exactly unity.
        case MasterField::push:       return enaga::dsp::exp2(2.0f * float(byte > 127 ? 127 : byte) * (1.0f / 127.0f));
        // CLP: the clipper's drive, the same 0 to +12 dB as PSH; 0 is off (unity, bypassed).
        case MasterField::clip:       return enaga::dsp::exp2(2.0f * float(byte > 127 ? 127 : byte) * (1.0f / 127.0f));
        // MNO: 0 off, then 40 Hz to 200 Hz, log2(5) octaves over 126 steps.
        case MasterField::mono_low:
            return byte == 0 ? 0.0f
                             : kMonoLowLowHz * enaga::dsp::exp2(2.3219f *
                                                                float((byte > 127 ? 127 : byte) - 1) *
                                                                (1.0f / 126.0f));
        case MasterField::drum_drive:
        case MasterField::drum_boom:
        case MasterField::drum_glue:
        case MasterField::drum_low:   return byte_unit(byte);
        default:                      return 0.0f;
    }
}

void sends_from_bytes(SendSettings &settings, const uint8_t *bytes, float beat_seconds) {
    if (bytes == nullptr) return;
    for (uint8_t f = 0; f < uint8_t(SendField::count); f++) {
        send_field_set(settings, f, send_value_from_byte(f, bytes[f], beat_seconds));
    }
}

float effective_delay_seconds(const SendSettings &settings) {
    if (!settings.delay_long) return clamp_to(settings.delay_seconds, 0.001f, Mixer::kMaxDelaySeconds);
    return clamp_to(settings.delay_seconds * settings.delay_multiplier, 0.001f,
                    Mixer::kMaxLongDelaySeconds);
}

void master_from_bytes(MasterSettings &settings, const uint8_t *bytes) {
    if (bytes == nullptr) return;
    for (uint8_t f = 0; f < uint8_t(MasterField::count); f++) {
        master_field_set(settings, f, master_value_from_byte(f, bytes[f]));
    }
}

namespace ed = enaga::dsp;

namespace {

// The reverb's right input. Its input is mono, the C block functions take restrict pointers, so
// the two inputs cannot be the same buffer; the network is linear, so a silent right channel
// with the mix doubled is exactly a mono feed into both.
const float kSilence[Mixer::kMaxFrames] = {};

// DJ filter: flat (and bypassed) inside the dead zone around the centre.
constexpr float kDjDeadZone = 0.03f;
constexpr float kDjSpan = 1.0f / (1.0f - kDjDeadZone);
constexpr float kDjLowTopHz = 20000.0f;     // the low-pass sweeps down from here...
constexpr float kDjLowOctaves = 8.0f;       // ...to 78 Hz
constexpr float kDjHighLowHz = 20.0f;       // the high-pass sweeps up from here...
constexpr float kDjHighOctaves = 8.6f;      // ...to 7.7 kHz
constexpr float kDjResonanceBase = 0.25f;
constexpr float kDjResonanceSpan = 0.35f;

// Glue compressor: a 4:1 knee above -6 dB at full amount, 10 ms attack and 150 ms release,
// smoothed once a block.
// CMP, the master's glue: a bus compressor on the mix's RMS (20 ms), before PSH. The knob moves
// the threshold down from -10 to -24 dB RMS and the ratio up from 1.3:1 to 4:1 together, over a
// 6 dB soft knee, with makeup for what it takes on a mix at about -14 dB RMS; 10 ms attack, 250 ms
// release, as an SSL bus compressor's. The one before it watched the block's peak against -6 dB
// and moved a mix by 0.07 dB on average (the engine review of 2026-12-09).
constexpr float kDbPerOctave = 6.0206f;
constexpr float kOctavesPerDb = 0.16609640f;
constexpr float kCompressorThresholdTopDb = -12.0f;
constexpr float kCompressorThresholdSpanDb = 10.0f;
constexpr float kCompressorSlope = 0.75f;   // 1 - 1/4 at the top
constexpr float kCompressorKneeDb = 6.0f;
constexpr float kCompressorMakeupRefDb = -15.0f;
constexpr float kCompressorRmsRate = 50.0f;          // 1 / 20 ms
constexpr float kCompressorAttackRate = 100.0f;      // 1 / 10 ms
constexpr float kCompressorReleaseRate = 4.0f;       // 1 / 250 ms

// Kill EQ: each band's gain moves this far to its target per block (64 frames), so a kill is
// -6 dB after 1.3 ms, -40 dB after 9 ms and gone after 13 ms -- quick enough to land on the one,
// smooth enough not to click on a full-scale kick. The stage fades in and out over four blocks
// (5.3 ms), and a gain this close to its target is taken as there.
constexpr float kKillEqGlide = 0.5f;
constexpr float kKillEqFadeStep = 0.25f;
constexpr float kKillEqSnap = 0.0001f;
constexpr float kButterworthK = 1.41421356f;   // 1 / Q for Q = 0.7071

static_assert(Mixer::kKillEqStates == STRATA_KILL_EQ_STATES,
              "the kill EQ's state size and its loop's have diverged");
static_assert(sizeof(enaga::dsp::SvfCoefficients) == 4 * sizeof(float),
              "strata_kill_eq reads SvfCoefficients as a1 a2 a3 k");

float largest(float a, float b) { return a > b ? a : b; }

}  // namespace

void Mixer::init(float sample_rate) {
    rate_ = sample_rate;

    // The only allocation in this file, and the reason init() belongs in App::init().
    delay_.init(kMaxDelaySeconds, sample_rate);
    delay_hp_[0] = delay_hp_[1] = 0.0f;
    // Two delay times: with ping-pong the echoes swap sides each pass and repeat every second.
    freeze_.init(sample_rate, 2.0f * kMaxDelaySeconds);
    init_reverb(sample_rate);
    // The ambient modes' own lines (dsp/ambient.hpp), 16-bit: 2.2 MiB for 12 s of stereo, 0.3 MiB of hall.
    long_delay_.init(sample_rate);
    hall_.init(sample_rate);
    // The chorus's line: 21 ms of the mono feed, 1024 floats.
    bbd_ = strata_bbd{};
    bbd_.ring = new float[STRATA_BBD_RING];
    if (bbd_.ring != nullptr) {
        for (int i = 0; i < STRATA_BBD_RING; i++) bbd_.ring[i] = 0.0f;
    }

    duck_.init(sample_rate);
    for (int t = 0; t < kTracks; t++) {
        chains_[t].init(sample_rate);
        chains_[t].allocate_width();   // WID on a mono track: 12 ms of line each
        chains_[t].allocate_slap();    // SLAP: 0.66 s of line each
    }
    input_chain_.init(sample_rate);

    reverb_high_pass_.reset();
    dj_l_a_.reset();
    dj_l_b_.reset();
    dj_r_a_.reset();
    dj_r_b_.reset();
    for (int i = 0; i < kKillEqStates; i++) {
        eq_state_l_[i] = 0.0f;
        eq_state_r_[i] = 0.0f;
    }
    for (int b = 0; b < kKillBands; b++) {
        eq_target_[b] = 1.0f;
        eq_gain_[b] = 1.0f;
    }
    eq_wet_ = 0.0f;
    eq_low_split_ = ed::SvfCoefficients::from_g(ed::tan_pi(kKillLowHz * ed::reciprocal(sample_rate)),
                                                kButterworthK);
    eq_high_split_ = ed::SvfCoefficients::from_g(
        ed::tan_pi(kKillHighHz * ed::reciprocal(sample_rate)), kButterworthK);
    compressor_gain_ = 1.0f;
    master_gain_ = 1.0f;
    delay_tail_ = 0;
    reverb_tail_ = 0;
    long_tail_ = 0;
    hall_tail_ = 0;
    chorus_tail_ = 0;

    prepare(SendSettings{}, MasterSettings{});
}

void Mixer::prepare(const SendSettings &sends, const MasterSettings &master_settings) {
    // Everything either call below resolves is derived purely from its struct, so a knob that
    // has not moved costs one comparison instead of a biquad design, the eight exp2 calls
    // inside set_reverb and the rest of it.
    if (!resolved_ || !(sends == last_sends_)) {
        last_sends_ = sends;
        resolve_sends(sends);
    }
    if (!resolved_ || !(master_settings == last_master_)) {
        last_master_ = master_settings;
        resolve_master(master_settings);
    }
    resolved_ = true;
}

void Mixer::resolve_sends(const SendSettings &sends) {
    // --- send A: the delay. Seconds in, because the app owns the tempo (CLAUDE.md). ----------
    const float seconds = ed::clamp(sends.delay_seconds, 0.001f, kMaxDelaySeconds);
    const float feedback = ed::clamp(sends.delay_feedback, 0.0f, 0.95f);
    delay_.set(seconds, feedback, ed::clamp(sends.delay_tone, 0.0f, 1.0f), sends.delay_ping_pong);
    // ROUTE's LCT: the high-pass in the feedback, as LONG has (sendloops.h).
    delay_cut_ = enaga_one_pole_coefficient(ed::clamp(sends.delay_low_cut_hz, 20.0f, 1000.0f), rate_);
    delay_loop_frames_ = int(seconds * rate_) * (sends.delay_ping_pong ? 2 : 1);
    delay_level_ = ed::clamp(sends.delay_level, 0.0f, 4.0f);
    delay_to_reverb_ = ed::clamp(sends.delay_to_reverb, 0.0f, 1.0f);

    // --- send A's LONG mode ---------------------------------------------------------------------
    // Resolved whichever mode is on, so a switch to it finds the settings already in place. A
    // delay with nothing sounding jumps to its new time; one that is ringing glides there.
    long_mode_ = sends.delay_long;
    const float long_seconds = ed::clamp(sends.delay_seconds * sends.delay_multiplier, 0.001f,
                                         kMaxLongDelaySeconds);
    long_delay_.set(long_seconds, feedback, sends.delay_tone, sends.delay_low_cut_hz,
                    sends.delay_wow, sends.delay_diffusion, sends.delay_ping_pong,
                    long_tail_ == 0);

    // --- send B's HALL mode ----------------------------------------------------------------------
    hall_mode_ = sends.reverb_hall;
    hall_.set(sends.reverb_decay_s, sends.reverb_damping, sends.reverb_size, sends.reverb_mod,
              sends.reverb_shimmer, hall_tail_ == 0);

    // --- send C: the chorus --------------------------------------------------------------------
    // A BBD ensemble (sendloops.h): the triangle's 0-1-0 is two ramps a turn, so the phase steps
    // twice the rate. DEP 64 sweeps 1.66 to 5.3 ms, the Juno-60's chorus I; DEP 127 to 9 ms.
    const float chorus_rate = ed::clamp(sends.chorus_rate_hz, kChorusRateLowHz, kChorusRateHighHz);
    bbd_block_.step = 2.0f * chorus_rate * ed::reciprocal(rate_);
    bbd_block_.min_frames = ed::clamp(kChorusShortestSeconds * rate_, 64.0f, 1000.0f);
    bbd_block_.span_frames = kChorusSpanSeconds * rate_ * ed::clamp(sends.chorus_depth, 0.0f, 1.0f);
    bbd_block_.lp = enaga_one_pole_coefficient(kChorusToneHz, rate_);
    chorus_level_ = ed::clamp(sends.chorus_level, 0.0f, 1.0f);
    chorus_to_reverb_ = ed::clamp(sends.chorus_to_reverb, 0.0f, 1.0f);
    reverb_duck_ = ed::clamp(sends.reverb_duck, 0.0f, 1.0f);
    // RDR RLP. The makeup is 1 / sqrt(drive): a drive that only squared the level would read
    // as louder rather than dirtier, and one with full makeup would lose the rumble's growl.
    return_drive_ = ed::clamp(sends.reverb_drive, 1.0f, kReturnDriveMax);
    return_makeup_ = ed::exp2(-0.5f * ed::log2(return_drive_));
    const bool lp_was_on = return_lp_on_;
    return_lp_on_ = sends.reverb_low_pass_hz > 0.0f;
    if (return_lp_on_) {
        const float hz =
            ed::clamp(sends.reverb_low_pass_hz, kReturnLowPassLowHz, kReturnLowPassHighHz);
        return_lp_coefficients_ =
            ed::SvfCoefficients::from_g(ed::tan_pi(hz * ed::reciprocal(rate_)), kReturnLowPassK);
        if (!lp_was_on) {
            return_lp_a_.reset();
            return_lp_b_.reset();
        }
    }
    return_shaped_ = return_drive_ > 1.0f || return_lp_on_;

    // --- send B: the reverb and the high-pass on its input -----------------------------------
    set_reverb(sends.reverb_decay_s, sends.reverb_damping);
    reverb_level_ = ed::clamp(sends.reverb_level, 0.0f, 4.0f);
    reverb_high_pass_coefficients_ = ed::BiquadCoefficients::make(
        ed::BiquadCoefficients::high_pass, ed::clamp(sends.reverb_high_pass_hz, 20.0f, 2000.0f),
        0.7071f, rate_);

    // --- how long each send keeps running after it stops being fed ---------------------------
    //
    // Long enough for the tail to fall 60 dB, and no shorter. The send stops RUNNING when this
    // runs out, which freezes the delay line and the reverb tanks with what they held; so a
    // tail cut short was audible twice -- echoes still at -18 dB stopped dead (an 8 s cap, at
    // feedback 0.95 on a 2 s delay), and the frozen buffer played back the next time the send
    // was fed. At -60 dB neither is audible.
    //
    // The delay: one pass per repeat, and -60 dB after log(0.001) / log(feedback) repeats. The
    // reverb: its decay setting is the RT60 (dsp/buses.hpp), plus a margin for the pre-delay
    // and the diffusion. Neither changes the worst case docs/BUDGET.md measures, which already
    // has both sends running; this only decides how long they keep running after the last hit.
    const float blocks_per_second = rate_ * ed::reciprocal(float(kMaxFrames));
    constexpr float kLog2Of60dB = -9.9658f;          // log2(0.001)
    const float repeats = feedback > 0.001f ? kLog2Of60dB * ed::reciprocal(ed::log2(feedback))
                                            : 0.0f;
    const float delay_tail_s = ed::clamp(seconds * (repeats + 1.0f) + 0.05f, 0.05f, kMaxTailSeconds);
    delay_tail_blocks_ = int(delay_tail_s * blocks_per_second) + 1;
    const float reverb_tail_s = ed::clamp(sends.reverb_decay_s * 1.2f + 0.2f, 0.3f, kMaxTailSeconds);
    reverb_tail_blocks_ = int(reverb_tail_s * blocks_per_second) + 1;
    // The LONG delay: the same count over its own period, plus the all-passes' smear. The HALL:
    // its lines are longer than the classic's and the shimmer re-feeds the tail, so half again.
    const float long_tail_s =
        ed::clamp(long_seconds * (repeats + 1.0f) + 0.25f, 0.3f, kMaxTailSeconds);
    long_tail_blocks_ = int(long_tail_s * blocks_per_second) + 1;
    const float hall_tail_s = ed::clamp(
        sends.reverb_decay_s * (1.3f + 0.7f * ed::clamp(sends.reverb_shimmer, 0.0f, 1.0f)) + 0.5f,
        0.5f, kMaxTailSeconds);
    hall_tail_blocks_ = int(hall_tail_s * blocks_per_second) + 1;
}

float Mixer::compressor_curve_db(float level_db) const {
    const float over = level_db - compressor_threshold_db_;
    const float half = 0.5f * kCompressorKneeDb;
    if (over <= -half) return 0.0f;
    if (over >= half) return compressor_slope_ * over;
    const float into = over + half;
    return compressor_slope_ * into * into * (0.5f / kCompressorKneeDb);
}

void Mixer::resolve_master(const MasterSettings &master_settings) {
    // --- master: the one-knob DJ filter ------------------------------------------------------
    const float dj = ed::clamp(master_settings.dj, -1.0f, 1.0f);
    const float swing = dj < 0.0f ? -dj : dj;
    dj_on_ = swing > kDjDeadZone;
    if (dj_on_) {
        const float amount = (swing - kDjDeadZone) * kDjSpan;
        float cutoff;
        if (dj < 0.0f) {
            dj_output_ = ed::Svf::low_pass;
            cutoff = kDjLowTopHz * ed::exp2(-kDjLowOctaves * amount);
        } else {
            dj_output_ = ed::Svf::high_pass;
            cutoff = kDjHighLowHz * ed::exp2(kDjHighOctaves * amount);
        }
        dj_coefficients_ = ed::SvfCoefficients::make(
            cutoff, kDjResonanceBase + kDjResonanceSpan * amount, rate_);
    }

    // --- master: the glue compressor ---------------------------------------------------------
    const float compressor = ed::clamp(master_settings.compressor, 0.0f, 1.0f);
    const bool compressor_was_on = compressor_on_;
    compressor_on_ = compressor > 0.0f;
    // The ratio rises with the square root of the knob, so a little CMP is already a gentle
    // 1.3:1 rather than nothing; the threshold falls in a line.
    const float root = ed::sqrt(compressor);
    compressor_slope_ = kCompressorSlope * root;
    compressor_threshold_db_ = kCompressorThresholdTopDb - kCompressorThresholdSpanDb * root;
    compressor_makeup_db_ = compressor_curve_db(kCompressorMakeupRefDb);
    compressor_inv_makeup_ = compressor_on_ ? ed::exp2(-compressor_makeup_db_ * kOctavesPerDb) : 1.0f;
    const float block_s = float(kMaxFrames) * ed::reciprocal(rate_);
    compressor_rms_rate_ = 1.0f - ed::exp(-block_s * kCompressorRmsRate);
    compressor_attack_ = 1.0f - ed::exp(-block_s * kCompressorAttackRate);
    compressor_release_ = 1.0f - ed::exp(-block_s * kCompressorReleaseRate);
    if (!compressor_on_) compressor_gain_ = 1.0f;
    if (compressor_on_ && !compressor_was_on) {
        compressor_power_ = 0.0f;
        compressor_gain_ = ed::exp2(compressor_makeup_db_ * kOctavesPerDb);
    }

    // --- master: the soft limiter and the output level ---------------------------------------
    // The threshold is what moves; the ceiling is always +-1, because the excess above the
    // threshold goes through enaga_soft_clip, which saturates at exactly 1.
    limit_threshold_ = ed::clamp(master_settings.limit, 0.1f, 0.98f);
    limit_headroom_ = 1.0f - limit_threshold_;
    limit_inv_headroom_ = ed::reciprocal(limit_headroom_);
    out_level_ = ed::clamp(master_settings.level, 0.0f, 1.0f);
    push_ = ed::clamp(master_settings.push, 1.0f, 4.0f);

    // --- the drum bus: on while any of its three is up -----------------------------------------
    const float drum_drive = ed::clamp(master_settings.drum_drive, 0.0f, 1.0f);
    const float drum_boom = ed::clamp(master_settings.drum_boom, 0.0f, 1.0f);
    const float drum_glue = ed::clamp(master_settings.drum_glue, 0.0f, 1.0f);
    const float drum_low = ed::clamp(master_settings.drum_low, 0.0f, 1.0f);
    const bool drum_was_on = drum_on_;
    drum_drive_on_ = drum_drive > 0.0f;
    drum_boom_on_ = drum_boom > 0.0f;
    drum_glue_on_ = drum_glue > 0.0f;
    drum_low_on_ = drum_low > 0.0f;
    drum_on_ = drum_drive_on_ || drum_boom_on_ || drum_glue_on_ || drum_low_on_;
    // OTT: the lift's exponent, 0 to 1 (the band pulled all the way to the target at the top).
    drum_low_amount_ = drum_low;
    drum_low_rise_ = 1.0f - ed::exp(-block_s * ed::reciprocal(kDrumLowRiseS));
    drum_low_fall_ = 1.0f - ed::exp(-block_s * ed::reciprocal(kDrumLowFallS));
    drum_low_detect_ = 1.0f - ed::exp(-block_s * ed::reciprocal(kDrumLowDetectS));
    drum_low_coefficients_ = ed::SvfCoefficients::from_g(
        ed::tan_pi(kDrumLowHz * ed::reciprocal(rate_)), kReturnLowPassK);
    // DRV: up to +12 dB into the asymmetric clip, half of it in dB taken back after.
    drum_drive_pos_ = ed::exp2(kDrumDriveOctaves * drum_drive);
    drum_drive_neg_ = drum_drive_pos_ * kDrumAsymmetry;
    drum_makeup_ = ed::exp2(-0.5f * kDrumDriveOctaves * drum_drive);
    drum_boom_ = kDrumBoomGain * drum_boom * drum_boom;
    drum_glue_slope_ = kDrumGlueSlopeMax * drum_glue;
    drum_glue_attack_ = 1.0f - ed::exp(-block_s * ed::reciprocal(kDrumGlueAttackS));
    drum_glue_release_ = 1.0f - ed::exp(-block_s * ed::reciprocal(kDrumGlueReleaseS));
    drum_hp_coefficients_ = ed::SvfCoefficients::from_g(
        ed::tan_pi(kDrumHighPassHz * ed::reciprocal(rate_)), kReturnLowPassK);
    if (drum_on_ && !drum_was_on) {
        // From silence, not from whatever the last use left behind.
        drum_dc_l_[0] = drum_dc_l_[1] = drum_dc_r_[0] = drum_dc_r_[1] = 0.0f;
        drum_boom_svf_.reset();
        drum_hp_l_.reset();
        drum_hp_r_.reset();
        drum_glue_gain_ = 1.0f;
        drum_gain_ = drum_makeup_;
        drum_low_gain_ = 1.0f;
        drum_low_state_[0] = drum_low_state_[1] = 0.0f;
        drum_low_env_ = 0.0f;
    }
    if (!drum_low_on_) drum_low_gain_ = 1.0f;
    if (!drum_glue_on_) drum_glue_gain_ = 1.0f;

    // --- master: CLP and MNO, each bypassed outright at 0 ------------------------------------
    clip_drive_ = ed::clamp(master_settings.clip, 1.0f, 4.0f);
    const bool clip_was_on = clip_on_;
    clip_on_ = clip_drive_ > 1.0f;
    clip_gain_ = clip_on_ ? clip_drive_ : 1.0f;
    if (clip_on_ && !clip_was_on) clip_prev_[0] = clip_prev_[1] = 0.0f;
    const bool mono_was_on = mono_low_on_;
    mono_low_on_ = master_settings.mono_low_hz > 0.0f;
    if (mono_low_on_) {
        const float hz = ed::clamp(master_settings.mono_low_hz, kMonoLowLowHz, kMonoLowHighHz);
        mono_low_coefficients_ =
            ed::SvfCoefficients::from_g(ed::tan_pi(hz * ed::reciprocal(rate_)), kReturnLowPassK);
        if (!mono_was_on) {
            for (float &state : mono_low_state_) state = 0.0f;
        }
    }

    // --- master: the kill EQ's targets, with the switches over the knobs ----------------------
    const float knobs[kKillBands] = {master_settings.eq_low, master_settings.eq_mid,
                                     master_settings.eq_high};
    for (int b = 0; b < kKillBands; b++) {
        const bool killed = (master_settings.kills >> b & 1u) != 0;
        eq_target_[b] = killed ? 0.0f : ed::clamp(knobs[b], 0.0f, 2.0f);
    }
}

void Mixer::begin_block(int frames) {
    frames_ = frames < 0 ? 0 : (frames > kMaxFrames ? kMaxFrames : frames);
    if (frames_ == 0) return;
    enaga_clear(mix_l_, frames_);
    enaga_clear(mix_r_, frames_);
    enaga_clear(send_a_, frames_);
    enaga_clear(send_b_, frames_);
    enaga_clear(send_c_, frames_);
    if (drum_on_) {
        enaga_clear(drum_l_, frames_);
        enaga_clear(drum_r_, frames_);
    }
    if (stems_on_) {
        // The tracks' planes; the returns' is made whole in finish_block.
        for (int s = 0; s < kTracks; s++) {
            enaga_clear(stems_[s][0], frames_);
            enaga_clear(stems_[s][1], frames_);
        }
    }
    // One duck envelope for the whole mixer; false means idle, and then no chain touches it.
    duck_active_ = duck_.render(duck_curve_, frames_);
}

void Mixer::add_track(int track, float *mono) { add_track_tapped(track, mono, nullptr); }

void Mixer::add_track_tapped(int track, float *mono, float *tap) {
    add_any(track, mono, nullptr, tap);
}

void Mixer::add_pair(int track, float *left, float *right, float *tap) {
    add_any(track, left, right, tap);
}

void Mixer::add_any(int track, float *mono, float *right, float *tap, bool tail) {
    if (track < 0 || track >= kTracks || frames_ <= 0) return;
    // A drum track's dry sound goes to the drum bus while it is on; its sends stay its own.
    const bool to_bus = drum_on_ && (drum_tracks_ >> track & 1u) != 0;
    float *dry_l = to_bus ? drum_l_ : mix_l_;
    float *dry_r = to_bus ? drum_r_ : mix_r_;
    if (!stems_on_) {
        add_through(chains_[track], mono, right, tap, dry_l, dry_r, tail);
        return;
    }
    // STEMS: the chain adds into the track's stem, cleared at begin_block, and finish_block adds
    // each stem to the bus it was going to, so the mix is what it is with stems off.
    add_through(chains_[track], mono, right, tap, stems_[track][0], stems_[track][1], tail);
    stems_added_ |= uint8_t(1u << track);
    if (to_bus) stems_to_bus_ |= uint8_t(1u << track);
}

void Mixer::add_tail(int track, float *silence) { add_any(track, silence, nullptr, nullptr, true); }

void Mixer::add_input(const float *interleaved, int frames) {
    if (interleaved == nullptr || frames_ <= 0) return;
    const int n = frames < frames_ ? frames : frames_;
    // The codec's block is interleaved, the chain works on planes: one pass splits it into the
    // two scratch blocks, which add_through then consumes like a stereo track's pair.
    for (int i = 0; i < n; i++) {
        scratch_[i] = interleaved[2 * i];
        scratch_r_[i] = interleaved[2 * i + 1];
    }
    for (int i = n; i < frames_; i++) {
        scratch_[i] = 0.0f;
        scratch_r_[i] = 0.0f;
    }
    add_through(input_chain_, scratch_, scratch_r_, nullptr, mix_l_, mix_r_);
}

void Mixer::add_through(InsertChain &insert, float *mono, float *right, float *tap, float *dry_l,
                        float *dry_r, bool tail) {

    // A non-zero send gain on a track the app is bothering to render is what "the send is being
    // fed" means here: it costs nothing to test, and the alternative (scanning the bus for a
    // non-zero sample) costs a pass over every block.
    // Only the mode that is on is fed; the other rings out what it holds.
    if (insert.send_a_gain() > 0.0f) {
        if (long_mode_) long_tail_ = long_tail_blocks_;
        else delay_tail_ = delay_tail_blocks_;
    }
    if (insert.send_b_gain() > 0.0f) {
        if (hall_mode_) hall_tail_ = hall_tail_blocks_;
        else reverb_tail_ = reverb_tail_blocks_;
    }
    if (insert.send_c_gain() > 0.0f) chorus_tail_ = kChorusTailBlocks;

    ChainOut out;
    out.dry_l = dry_l;
    out.dry_r = dry_r;
    out.send_a = send_a_;
    out.send_b = send_b_;
    out.send_c = send_c_;
    out.duck = duck_active_ ? duck_curve_ : nullptr;
    out.tap = tap;
    if (tail) insert.process_tail(mono, frames_, out);
    else if (right != nullptr) insert.process_pair(mono, right, frames_, out);
    else insert.process(mono, frames_, out);
}

void Mixer::finish_block(float *out, int frames) {
    const int n = frames_;

    // --- the drum bus, into the mix before the returns join it -------------------------------
    // STEMS: the tracks' stems into the buses they were going to, before the drum bus works.
    if (stems_on_ && n > 0) {
        for (int t = 0; t < kTracks; t++) {
            if ((stems_added_ >> t & 1u) == 0) continue;
            const bool bus = (stems_to_bus_ >> t & 1u) != 0;
            if (stem_frames_on_) {
                strata_stem_join(bus ? drum_l_ : mix_l_, bus ? drum_r_ : mix_r_, stems_[t][0],
                                 stems_[t][1], stem_frames_[t], n);
                continue;
            }
            enaga_add(bus ? drum_l_ : mix_l_, stems_[t][0], n);
            enaga_add(bus ? drum_r_ : mix_r_, stems_[t][1], n);
        }
    }
    stems_sounding_ = stems_added_;
    stems_added_ = 0;
    stems_to_bus_ = 0;

    if (drum_on_ && n > 0) drum_bus(n);

    // STEMS: the returns' stem starts as the mix before them, negated; it becomes their sum below.
    // Only the card's STEMS keep it: USB's Out 1-8 take the tracks alone.
    if (stems_on_ && stem_returns_ && n > 0) {
        enaga_clear(stems_[kStemReturns][0], n);
        enaga_clear(stems_[kStemReturns][1], n);
        enaga_mix(stems_[kStemReturns][0], mix_l_, n, -1.0f);
        enaga_mix(stems_[kStemReturns][1], mix_r_, n, -1.0f);
    }

    // --- send A: the delay -------------------------------------------------------------------
    // A freeze keeps the delay running whatever its tail says, and while held cuts its feed.
    const bool freezing = freeze_.active();
    if (freezing) delay_tail_ = delay_tail_ > 1 ? delay_tail_ : 1;
    if (n > 0 && delay_tail_ > 0) {
        delay_tail_--;
        // In LONG mode the classic delay only rings out: its feed is silence, and the bus is
        // left alone for the long delay below.
        const float *feed = long_mode_ ? kSilence : send_a_;
        if (long_mode_) {
            enaga_clear(send_a_right_, n);
        } else {
            if (freeze_.held()) enaga_clear(send_a_, n);
            // The send bus is mono and the delay's two inputs must not alias, so the feed is
            // copied once per block: 64 floats against the delay's own cost is nothing.
            for (int i = 0; i < n; i++) send_a_right_[i] = send_a_[i];
        }
        if (delay_to_reverb_ > 0.0f || freezing) {
            // The wet signal on its own: the reverb wants it, or the freeze records or replaces it.
            enaga_clear(wet_l_, n);
            enaga_clear(wet_r_, n);
            strata_classic_delay(&delay_.state_, delay_hp_, delay_cut_, feed, send_a_right_, wet_l_,
                                 wet_r_, n, 1.0f);
            if (freezing) freeze_.process(wet_l_, wet_r_, n);
            enaga_mix(mix_l_, wet_l_, n, delay_level_);
            enaga_mix(mix_r_, wet_r_, n, delay_level_);
            if (delay_to_reverb_ > 0.0f) {
                const float into_reverb = delay_to_reverb_ * 0.5f;
                enaga_mix(send_b_, wet_l_, n, into_reverb);
                enaga_mix(send_b_, wet_r_, n, into_reverb);
                // The delay is feeding it: keep it running.
                if (hall_mode_) hall_tail_ = hall_tail_blocks_;
                else reverb_tail_ = reverb_tail_blocks_;
            }
        } else {
            // Nothing needs the wet signal on its own, so the delay writes straight into the mix.
            strata_classic_delay(&delay_.state_, delay_hp_, delay_cut_, feed, send_a_right_, mix_l_,
                                 mix_r_, n, delay_level_);
        }
    }

    // --- send A's LONG mode -------------------------------------------------------------------
    // Held, it keeps running whatever its tail says: the loop is the sound.
    if (long_delay_.held()) long_tail_ = long_tail_ > long_tail_blocks_ ? long_tail_ : long_tail_blocks_;
    if (n > 0 && long_tail_ > 0) {
        long_tail_--;
        const float *feed = long_mode_ ? send_a_ : kSilence;
        if (delay_to_reverb_ > 0.0f) {
            enaga_clear(wet_l_, n);
            enaga_clear(wet_r_, n);
            long_delay_.process(feed, wet_l_, wet_r_, n, 1.0f);
            enaga_mix(mix_l_, wet_l_, n, delay_level_);
            enaga_mix(mix_r_, wet_r_, n, delay_level_);
            const float into_reverb = delay_to_reverb_ * 0.5f;
            enaga_mix(send_b_, wet_l_, n, into_reverb);
            enaga_mix(send_b_, wet_r_, n, into_reverb);
            if (hall_mode_) hall_tail_ = hall_tail_blocks_;
            else reverb_tail_ = reverb_tail_blocks_;
        } else {
            long_delay_.process(feed, mix_l_, mix_r_, n, delay_level_);
        }
    }

    // --- send C: the chorus -------------------------------------------------------------------
    // Wet only, as the other sends are: the track's dry sound is already on the bus, and the two
    // together are the chorus. Run while fed and for a few blocks after, until its line (9 ms at
    // the most) has emptied; idle, it costs nothing. One mono line read twice, the two sides'
    // sweeps in antiphase, which is the width.
    if (n > 0 && chorus_tail_ > 0 && bbd_.ring != nullptr) {
        chorus_tail_--;
        if (chorus_to_reverb_ > 0.0f) {
            enaga_clear(wet_l_, n);
            enaga_clear(wet_r_, n);
            strata_bbd_process(&bbd_, &bbd_block_, send_c_, wet_l_, wet_r_, n, 1.0f);
            enaga_mix(mix_l_, wet_l_, n, chorus_level_);
            enaga_mix(mix_r_, wet_r_, n, chorus_level_);
            const float into_reverb = chorus_to_reverb_ * 0.5f;
            enaga_mix(send_b_, wet_l_, n, into_reverb);
            enaga_mix(send_b_, wet_r_, n, into_reverb);
            if (hall_mode_) hall_tail_ = hall_tail_blocks_;
            else reverb_tail_ = reverb_tail_blocks_;
        } else {
            strata_bbd_process(&bbd_, &bbd_block_, send_c_, mix_l_, mix_r_, n, chorus_level_);
        }
    }

    // --- send B: the reverb, high-passed first ------------------------------------------------
    // The high-pass runs once for whichever mode is fed; a mode ringing out unfed takes silence.
    const bool fed_b = hall_mode_ ? hall_tail_ > 0 : reverb_tail_ > 0;
    if (n > 0 && fed_b) {
        strata_biquad_inplace(&reverb_high_pass_.state_, &reverb_high_pass_coefficients_, send_b_, n);
    }
    // RDK: with the duck running, the return is rendered aside and added under 1 - RDK x duck,
    // the curve every ducked track rides (dsp/chain.hpp). RDK 0, or the duck idle, adds straight
    // into the mix as before: no extra pass.
    // RDR RLP: the return rendered aside too, then summed to mono, driven and low-passed (the
    // rumble chain), before the duck. Off, no extra pass.
    const bool duck_return = reverb_duck_ > 0.0f && duck_active_;
    const bool running_b = reverb_tail_ > 0 || hall_tail_ > 0;
    const bool aside = duck_return || return_shaped_;
    float *rev_l = aside ? wet_l_ : mix_l_;
    float *rev_r = aside ? wet_r_ : mix_r_;
    if (aside && n > 0 && running_b) {
        enaga_clear(wet_l_, n);
        enaga_clear(wet_r_, n);
    }
    if (n > 0 && reverb_tail_ > 0) {
        reverb_tail_--;
        if (reverb_.line[0] != nullptr) {
            strata_reverb_process(&reverb_, hall_mode_ ? kSilence : send_b_, rev_l, rev_r, n,
                                  reverb_level_ * 2.0f);
        }
    }
    // --- send B's HALL mode -------------------------------------------------------------------
    if (n > 0 && hall_tail_ > 0) {
        hall_tail_--;
        hall_.process(hall_mode_ ? send_b_ : kSilence, rev_l, rev_r, n, reverb_level_);
    }
    if (return_shaped_ && n > 0 && running_b) {
        // One mono block in scratch_ (free: every track has been added by now).
        strata_return_drive(wet_l_, wet_r_, scratch_, n, return_drive_, return_makeup_);
        if (return_lp_on_) {
            strata_svf_cascade_inplace(&return_lp_a_.state_, &return_lp_coefficients_,
                                       &return_lp_b_.state_, &return_lp_coefficients_,
                                       ed::Svf::low_pass, scratch_, n);
        }
        if (duck_return) {
            strata_duck_mix(mix_l_, scratch_, duck_curve_, reverb_duck_, n);
            strata_duck_mix(mix_r_, scratch_, duck_curve_, reverb_duck_, n);
        } else {
            enaga_add(mix_l_, scratch_, n);
            enaga_add(mix_r_, scratch_, n);
        }
    } else if (duck_return && n > 0 && running_b) {
        strata_duck_mix(mix_l_, wet_l_, duck_curve_, reverb_duck_, n);
        strata_duck_mix(mix_r_, wet_r_, duck_curve_, reverb_duck_, n);
    }

    if (stems_on_ && stem_returns_ && n > 0) {
        enaga_mix(stems_[kStemReturns][0], mix_l_, n, 1.0f);
        enaga_mix(stems_[kStemReturns][1], mix_r_, n, 1.0f);
    }

    // --- master ------------------------------------------------------------------------------
    if (n > 0) master(n);

    // --- interleave, once, at the end --------------------------------------------------------
    // audio()'s buffer is L R L R (CLAUDE.md); everything above worked in planes because that
    // is the layout every Enaga block function wants.
    strata_interleave(out, mix_l_, mix_r_, n, frames);
}

void Mixer::init_reverb(float sample_rate) {
    // A cache line more, to start the rings on one: every ring is a power of two and a block
    // writes 64 samples at a multiple of 64 into each, so from a base on a 128-byte line a ring's
    // write is one line a block, not two (twelve rings: twelve lines a block, by where the heap
    // happened to put them; docs/BUDGET.md, "The engine's own state a block reads").
    constexpr uint32_t kLine = 128u / sizeof(strata_ring16);
    const uint32_t frames = strata_reverb_frames(sample_rate) + kLine;
    strata_ring16 *block = new strata_ring16[frames];
    reverb_ = strata_reverb{};
    reverb_bytes_ = 0;
    if (block == nullptr) return;
    for (uint32_t i = 0; i < frames; i++) block[i] = 0;
    reverb_bytes_ = std::size_t(frames) * sizeof(strata_ring16);
    const uintptr_t at = reinterpret_cast<uintptr_t>(block);
    strata_ring16 *rings = block + ((128u - (at & 127u)) & 127u) / sizeof(strata_ring16);
    strata_reverb_init(&reverb_, rings, sample_rate);
}

void Mixer::set_reverb(float decay_s, float damping) {
    if (reverb_.line[0] != nullptr) strata_reverb_set(&reverb_, decay_s, damping);
}

void Mixer::freeze_delay(bool held) {
    if (held) {
        if (delay_frozen()) return;
        freeze_on_long_ = long_mode_;
        if (freeze_on_long_) long_delay_.hold(true);
        else freeze_.hold(true, delay_loop_frames_);
        return;
    }
    if (freeze_on_long_) long_delay_.hold(false);
    else freeze_.hold(false, delay_loop_frames_);
}

float Mixer::inv_frames_for(int n) {
    if (n != ramp_frames_) {
        ramp_frames_ = n;
        inv_frames_ = ed::reciprocal(float(n));
    }
    return inv_frames_;
}

void Mixer::drum_bus(int n) {
    // The sub's rumble out first, so it does not drive the clip.
    // Both sides in one loop (filterloops.h): bit-identical to the left and then the right.
    strata_svf_pair_inplace(&drum_hp_l_.state_, &drum_hp_coefficients_, drum_l_,
                            &drum_hp_r_.state_, &drum_hp_coefficients_, drum_r_,
                            ed::Svf::high_pass, n);

    // OTT: the low band's level this block, and the lift that would bring it to the target,
    // ramped from the last block's. Loud blocks fall back fast; quiet ones rise slowly.
    if (drum_low_on_) {
        const float energy = strata_low_band(drum_l_, drum_r_, drum_low_, n,
                                             &drum_low_coefficients_.a1, drum_low_state_);
        drum_low_env_ += drum_low_detect_ * (energy * inv_frames_for(n) - drum_low_env_);
        const float rms = drum_low_env_ > 1e-12f ? ed::exp2(0.5f * ed::log2(drum_low_env_)) : 0.0f;
        float target = 1.0f;
        if (rms > kDrumLowFloor && rms < kDrumLowTarget) {
            target = ed::exp2(drum_low_amount_ * ed::log2(kDrumLowTarget * ed::reciprocal(rms)));
            target = target < kDrumLowMaxGain ? target : kDrumLowMaxGain;
        }
        const float from = drum_low_gain_;
        const float coefficient = target > from ? drum_low_rise_ : drum_low_fall_;
        drum_low_gain_ = from + coefficient * (target - from);
        if (from != 1.0f || drum_low_gain_ != 1.0f) {
            strata_low_lift(drum_l_, drum_r_, drum_low_, n, from,
                            (drum_low_gain_ - from) * inv_frames_for(n));
        }
    }

    // BOM: the bus's middle through a resonance at the kick's note, added back to both sides.
    // The coefficients follow the note only when it has moved.
    if (drum_boom_on_) {
        if (boom_hz_ != boom_hz_made_) {
            boom_hz_made_ = boom_hz_;
            drum_boom_coefficients_ = ed::SvfCoefficients::from_g(
                ed::tan_pi(ed::clamp(boom_hz_, 20.0f, 200.0f) * ed::reciprocal(rate_)), kDrumBoomK);
        }
        for (int i = 0; i < n; i++) scratch_[i] = 0.5f * (drum_l_[i] + drum_r_[i]);
        strata_svf_inplace(&drum_boom_svf_.state_, &drum_boom_coefficients_, ed::Svf::band_pass,
                           scratch_, n);
        enaga_mix(drum_l_, scratch_, n, drum_boom_);
        enaga_mix(drum_r_, scratch_, n, drum_boom_);
    }

    // DRV: the asymmetric clip with its DC blocker, the insert chain's own loop.
    if (drum_drive_on_) {
        strata_chain_drive(drum_l_, n, drum_drive_pos_, drum_drive_neg_, kDrumDcPole, drum_dc_l_);
        strata_chain_drive(drum_r_, n, drum_drive_pos_, drum_drive_neg_, kDrumDcPole, drum_dc_r_);
    }

    // GLU: one gain a block from the bus's peak, as the master's compressor, and DRV's makeup,
    // as one ramp from the last block's gain.
    if (drum_glue_on_) {
        const float peak = strata_master_peak(drum_l_, drum_r_, n);
        const float over = peak * (1.0f / kDrumGlueThreshold);
        const float target = over > 1.0f ? ed::exp2(-drum_glue_slope_ * ed::log2(over)) : 1.0f;
        const float coefficient = target < drum_glue_gain_ ? drum_glue_attack_ : drum_glue_release_;
        drum_glue_gain_ += coefficient * (target - drum_glue_gain_);
    }
    const float to = drum_glue_gain_ * drum_makeup_;
    if (n != ramp_frames_) {
        ramp_frames_ = n;
        inv_frames_ = ed::reciprocal(float(n));
    }
    strata_master_ramp(drum_l_, drum_r_, n, drum_gain_, (to - drum_gain_) * inv_frames_);
    drum_gain_ = to;
    enaga_add(mix_l_, drum_l_, n);
    enaga_add(mix_r_, drum_r_, n);
}

void Mixer::master(int n) {
    // --- the one-knob DJ filter: 24 dB per channel, and bypassed in the dead zone -------------
    if (dj_on_) {
        // Both channels in one loop: two independent recurrences side by side, which is what
        // fills this core's units (filterloops.h). Bit-identical to two Svf::cascade calls.
        strata_svf_cascade_stereo_inplace(&dj_l_a_.state_, &dj_l_b_.state_, &dj_r_a_.state_,
                                          &dj_r_b_.state_, &dj_coefficients_, &dj_coefficients_,
                                          dj_output_, mix_l_, mix_r_, n);
    }

    // --- the kill EQ, after the filter and before the detector, so the compressor sees the cut -
    kill_eq(n);

    // --- MNO: the lows mono, before the detector too ------------------------------------------
    if (mono_low_on_) {
        strata_master_mono_low(mix_l_, mix_r_, n, &mono_low_coefficients_.a1, mono_low_state_);
    }

    // --- the block's peak: the compressor's detector and the limiter's skip test --------------
    const float peak = strata_master_peak(mix_l_, mix_r_, n);
    peak_ = peak;

    // --- the glue compressor: one gain a block, smoothed ---------------------------------------
    if (compressor_on_) {
        // The mean square of both sides over 20 ms, in dB; the curve's reduction less the makeup.
        const float power = strata_master_power(mix_l_, mix_r_, n) * ed::reciprocal(float(2 * n));
        compressor_power_ += compressor_rms_rate_ * (power - compressor_power_);
        const float level_db = kDbPerOctave * 0.5f * ed::log2(compressor_power_ + 1e-12f);
        const float gain_db = compressor_makeup_db_ - compressor_curve_db(level_db);
        const float target = ed::exp2(gain_db * kOctavesPerDb);
        const float coefficient = target < compressor_gain_ ? compressor_attack_ : compressor_release_;
        compressor_gain_ += coefficient * (target - compressor_gain_);
    } else {
        compressor_gain_ = 1.0f;
    }

    // --- that gain and the output level, as one ramped pass ------------------------------------
    const float from = master_gain_;
    const float to = compressor_gain_ * out_level_ * push_;
    if (from != 1.0f || to != 1.0f) {
        if (n != ramp_frames_) {
            ramp_frames_ = n;
            inv_frames_ = ed::reciprocal(float(n));
        }
        const float step = (to - from) * inv_frames_;
        strata_master_ramp(mix_l_, mix_r_, n, from, step);
    }
    master_gain_ = to;

    // --- CLP: the soft clipper, after PSH and before the limiter ------------------------------
    // It drives the mix into a curve whose ceiling is full scale, so the limiter after it has
    // less to do. Its output can be louder than its input by the drive, so the limiter's skip
    // test below allows for that.
    if (clip_on_) {
        strata_master_clip(mix_l_, mix_r_, n, clip_drive_, clip_prev_);
    }

    // --- the soft limiter --------------------------------------------------------------------
    // Unity below the threshold, so a quiet master is bit-exact and the stage is skipped
    // outright when the block cannot reach the threshold even at the louder end of the ramp.
    if (peak * largest(from, to) * clip_gain_ > limit_threshold_) {
        strata_master_limit(mix_l_, mix_r_, n, limit_threshold_, limit_headroom_,
                            limit_inv_headroom_);
    }
}

void Mixer::kill_eq(int n) {
    // This block's gains: halfway to the targets, and exactly there once close.
    bool flat = true;
    float next[kKillBands];
    for (int b = 0; b < kKillBands; b++) {
        const float moved = eq_gain_[b] + kKillEqGlide * (eq_target_[b] - eq_gain_[b]);
        const float gap = moved - eq_target_[b];
        next[b] = (gap < kKillEqSnap && gap > -kKillEqSnap) ? eq_target_[b] : moved;
        flat = flat && next[b] == 1.0f && eq_gain_[b] == 1.0f;
    }

    // Fade the stage in while any band is off flat, and out again once all three are back and
    // have been for a block. The fade is what makes the bypass safe: the crossovers' sum is an
    // all-pass, not a wire, so switching straight between them would click on a loud low end.
    const float wet_to = flat ? (eq_wet_ - kKillEqFadeStep < 0.0f ? 0.0f : eq_wet_ - kKillEqFadeStep)
                              : (eq_wet_ + kKillEqFadeStep > 1.0f ? 1.0f : eq_wet_ + kKillEqFadeStep);
    if (eq_wet_ == 0.0f && wet_to == 0.0f) {
        // Bypassed, and staying so: nothing runs, nothing is touched.
        for (int b = 0; b < kKillBands; b++) eq_gain_[b] = next[b];
        return;
    }
    if (eq_wet_ == 0.0f) {
        // Starting from bypass: from silence, not from whatever the last use left behind.
        for (int i = 0; i < kKillEqStates; i++) {
            eq_state_l_[i] = 0.0f;
            eq_state_r_[i] = 0.0f;
        }
    }

    if (n != ramp_frames_) {
        ramp_frames_ = n;
        inv_frames_ = ed::reciprocal(float(n));
    }
    float steps[kKillBands];
    for (int b = 0; b < kKillBands; b++) steps[b] = (next[b] - eq_gain_[b]) * inv_frames_;
    strata_kill_eq(mix_l_, mix_r_, n, eq_state_l_, eq_state_r_, &eq_low_split_.a1,
                   &eq_high_split_.a1, eq_gain_, steps, eq_wet_, (wet_to - eq_wet_) * inv_frames_);
    for (int b = 0; b < kKillBands; b++) eq_gain_[b] = next[b];
    eq_wet_ = wet_to;
}

}  // namespace strata
