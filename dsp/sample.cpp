// SAMPLE, the one-shot and slice player. dsp/sample.hpp has the ownership rules for the PCM and
// the three-layer edge policy for 4-point interpolation.
//
// --- what is expected to dominate -----------------------------------------------------------
//
// Four voices, so this is per voice per 64-frame block, counting the hot loops only. These are
// the figures the central measurement (docs/archive/BUDGET_MILESTONES.md and PLAN_MILESTONES.md, M0.5) should be compared against.
//
//   stage              expected to dominate                  flops/sample  bytes/sample
//   tap gather         4 int16 loads and 4 int-to-float      4 converts    8 (mono)
//                      converts; stereo loads 8 and sums                   16 (stereo)
//                      the pair as ints, so one convert
//                      per tap either way.  THE LARGEST
//                      STAGE, and it is load slots, not
//                      arithmetic.
//   Catmull-Rom        four coefficients (8 mul, 8 add) and  ~19           0
//                      a Horner evaluation (3 mul, 3 add).
//   phase              one add, a shift, a mask, a select     0 (6 int)    0
//                      and two adds. No division: the
//                      position is 32.24 fixed point.
//   amp env + VCA      Envelope::render, then the VCA and     ~6            0
//                      the mix into the track buffer in one
//                      enaga_mix_product pass. Both are cl6x
//                      block functions.
//
// So about 25 flops/sample plus 6 integer ops, against 8 bytes/sample of int16 loads (16 for a
// stereo source). The *traffic* is smaller than the load count: at the root pitch three of four
// taps are the previous sample's, so one new frame (2 bytes) crosses from DDR per output sample
// and the other loads hit L1D; at an octave up it is four new frames, and a 64-byte L1D line is
// used up every 8 output samples.
//
// Derived cycles. Enaga measured 1,868 cycles per block for a computed voice of roughly 70-80
// flops/sample (so ~2.5 flops/cycle on this core) and 2,592 for one that reads DDR -- a memory
// tax of 724 cycles, 11.3 cycles/sample, for a voice doing much less interpolation than this.
// Our 25 flops/sample is ~10 cycles/sample of arithmetic, about 640 cycles a block, and the taps
// cost at least Enaga's 11.3 cycles/sample and more as the pitch rises. Expect **1,400 cycles
// per voice at the root pitch and up to about 2,600 an octave up**, so four voices are
// **5,600-10,400 cycles, 1.1-2.1% of the 496,000-cycle block** -- comfortably cheaper than the
// 8 grains (21,520 cycles) that docs/SPEC.md budgets for track 8.
//
// **Memory-bound, not compute-bound**, at any pitch at or above the root; only a voice pitched
// well down is compute-bound, and then only because each DDR frame is reused over many output
// samples. Two consequences, and they are the reason for the choices in this file:
//
//   - A `*.ti.c` rewrite of the inner loop would buy back at most the ~10 cycles/sample of
//     arithmetic and nothing of the DDR stream, so it is worth far less here than for a computed
//     voice. If the measurement disappoints, the levers are the tap count and the access
//     pattern, not hand-tuning the Hermite.
//   - Which is exactly why the interpolator is the good one. Catmull-Rom over 4 taps costs ~12
//     flops/sample more than linear over 2, but it needs only two more loads that are usually
//     already in L1D, and those flops hide under loads that are happening anyway. Paying for
//     quality is cheap in the direction this machine is already bound.
#include "sample.hpp"

#include "loopsync.hpp"
#include "sampleloops.h"

namespace strata {
namespace {

using enaga::dsp::EnvelopeShape;
using enaga::dsp::clamp;
using enaga::dsp::exp2;
using enaga::dsp::reciprocal;
using enaga::dsp::semitones;

// The read position's fixed-point scale: 32 integer frames and 24 fractional bits.
constexpr int kFracBits = 24;
constexpr uint32_t kFracMask = (1u << kFracBits) - 1u;
constexpr float kFracScale = 16777216.0f;                     // 2^24
constexpr float kInvFracScale = 1.0f / kFracScale;

// Six octaves down, five up. Clamping here is what keeps the fixed-point step inside its word.
constexpr float kStepMin = 1.0f / 64.0f;
constexpr float kStepMax = 32.0f;

// --- Edges: the declick at a cut window ------------------------------------------------------
//
// A window that ends inside its file (LEN, a slice, a zone's END) used to stop on whatever value
// the read had reached, and a loop to jump from its end to its start: a step, heard as a click
// (engine review, 2026-12-09: a 110 Hz sine cut by LEN, a burst 15 dB under the tone's peak; a
// loop's seam, 7 dB). Three fixes, at control rate but for a short pass in the blocks that hold
// them:
//
//   - a one-shot whose window ends inside its file fades out over its last kEndFade samples;
//   - a loop crossfades its last kLoopXfadeMax source frames (at most a quarter of the window)
//     into the frames just before its start, so the seam lands on the start's own value; with no
//     such frames in the file (START at the file's first frame) it fades out instead, if its end
//     is inside the file;
//   - a reversed window whose first frame read is inside its file (its end, cut by LEN, a slice
//     or a zone's END) fades in over its first kStartFade samples: 0.33 ms. A forward start is
//     START, a slice's or a zone's own, chosen to begin on, and plays as it is: ATK 0 is no
//     attack, because a one-shot's transient is the sound (docs/ENAGA_API.md, "Gotchas").
//
// A file played whole -- START at its first frame, LEN to its end, looped or not -- is untouched,
// bit for bit: its edges are the file's own. The per-sample passes are cl6x loops
// (sampleloops.ti.c): a gain ramp, and a crossfade against a second read of the source.
constexpr uint8_t kEdgeNone = 0;
constexpr uint8_t kEdgeFade = 1;
constexpr uint8_t kEdgeXfade = 2;
constexpr int kEndFade = 64;                // 1.33 ms at 48 kHz, in output samples
constexpr int kStartFade = 16;              // 0.33 ms
constexpr float kInvStartFade = 1.0f / float(kStartFade);
constexpr float kLoopXfadeMax = 480.0f;     // 10 ms of source frames at 48 kHz
// A loop shorter than this (10.7 ms at 48 kHz) is a waveform more than a loop -- its seam is part
// of its tone -- and keeps its seam as it is. A longer one fades or crossfades over at most a
// quarter of itself.
constexpr int32_t kLoopEdgeMin = 512;

// A release so STOP-once leaves something to hear. Short, because a sampler's tail is the
// sample's own: this is a declick, not an effect. It is REL at 0 (the ASR page); REL up runs on
// to 8 s, the VAs' top, so a held sample can fade like a pad.
constexpr float kReleaseS = 0.03f;
constexpr float kReleaseOctaves = 8.0589f;   // log2(8 / 0.03): REL, 30 ms to 8 s
// LEN's longest gate, as the VAs and GRAIN: a held LEN rings across a pattern's end.
constexpr uint32_t kGateMax = 14400000u;

// 1/n for the slice count, as a table: dividing window_len by the slice count is the one place
// this machine would otherwise need a divide, and float or not it is not worth a run of Newton
// steps once per block.
constexpr float kInvSlices[Sampler::kSlicesMax] = {
    1.0f,        1.0f / 2.0f,  1.0f / 3.0f,  1.0f / 4.0f,  1.0f / 5.0f,  1.0f / 6.0f,
    1.0f / 7.0f, 1.0f / 8.0f,  1.0f / 9.0f,  1.0f / 10.0f, 1.0f / 11.0f, 1.0f / 12.0f,
    1.0f / 13.0f, 1.0f / 14.0f, 1.0f / 15.0f, 1.0f / 16.0f,
};

inline int32_t clampi(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : (x > hi ? hi : x); }

// One tap, as a raw int16 value in float. The 1/32768 and the stereo halving are folded into the
// output gain, so nothing here scales. For a stereo source the pair is summed as integers, which
// keeps it to one int-to-float convert per tap.
template <int kCh>
inline float tap(const int16_t *p) {
    if constexpr (kCh == 2) return float(int(p[0]) + int(p[1]));
    else return float(p[0]);
}

// Catmull-Rom: the cubic through x1 and x2 whose slopes are the central differences. docs/SPEC.md
// asks for 4-point interpolation; this is the usual choice, continuous in value and slope, and
// it cannot overshoot the way a Lagrange cubic does on a transient.
//
//   y = x1 + t*(0.5*(x2-x0)) + t^2*(x0 - 2.5*x1 + 2*x2 - 0.5*x3) + t^3*(0.5*(x3-x0) + 1.5*(x1-x2))
//
// t = 0 gives exactly x1 and t = 1 exactly x2, which is what makes the loop's seam clean.
inline float hermite4(float x0, float x1, float x2, float x3, float t) {
    const float c1 = 0.5f * (x2 - x0);
    const float c2 = x0 - 2.5f * x1 + 2.0f * x2 - 0.5f * x3;
    const float c3 = 0.5f * (x3 - x0) + 1.5f * (x1 - x2);
    return ((c3 * t + c2) * t + c1) * t + x1;
}

// Four taps around p at fractional position t, gathered with a signed stride so that reverse
// playback is the same code walking backwards.
template <int kCh>
inline float read4(const int16_t *p, int stride, float t) {
    return hermite4(tap<kCh>(p - stride), tap<kCh>(p), tap<kCh>(p + stride), tap<kCh>(p + 2 * stride), t);
}

// The exact integer position of the k-th sample of a run, used to verify the float estimate of
// how many samples fit in the safe interior. k <= 64 and the fractional step is under 2^24, so
// the whole thing stays inside 32 bits with no division and no 64-bit arithmetic.
inline int32_t run_end(int32_t pos, uint32_t frac, int32_t istep, uint32_t fstep, int k) {
    const uint32_t j = uint32_t(k - 1);
    return pos + int32_t(j) * istep + int32_t((frac + j * fstep) >> kFracBits);
}

// The position k samples on from (pos, frac), the fraction kept: run_end's arithmetic.
inline void walk(int32_t &pos, uint32_t &frac, int32_t istep, uint32_t fstep, int k) {
    const uint32_t f = frac + uint32_t(k) * fstep;
    pos += int32_t(k) * istep + int32_t(f >> kFracBits);
    frac = f & kFracMask;
}

// How far (pos, frac) is from the window's end, in source frames.
inline float to_end(int32_t len, int32_t pos, uint32_t frac) {
    return float(len - pos) - float(int32_t(frac)) * kInvFracScale;
}

// out += gain * in with gain walking by step each sample: the ramp a stolen voice fades out
// with. Two flops a sample and only on the steal path, so it never costs anything usually.
void mix_ramp(float *out, const float *in, int n, float gain, float step) {
    for (int i = 0; i < n; i++) {
        out[i] += gain * in[i];
        gain += step;
    }
}

}  // namespace

// --- parameters -----------------------------------------------------------
//
// SRC
//   0  PIT  pitch, (knob - 64) * 24/63 semitones: exactly unity at 64, +24 at 127, -24.4 at 0.
//           The step is then PIT x the trig note's ratio x source_rate/48 kHz, clamped to
//           1/64..32 (six octaves down, five up) so the fixed-point step cannot overflow. With
//           SLC = 1 the trig note transposes from note 60, so a one-shot plays chromatically
//           across the pads; with SLC > 1 the note picks the slice instead and PIT is the only
//           pitch control.
//   1  STA  start, linear over the whole sample: 0 is frame 0 and 127 is the last frame. 127 is
//           therefore a legal way to ask for silence (a 1-frame window does not play).
//   2  LEN  length, linear over what is left after START, so 127 always means "to the end"
//           whatever START is, and 0 means silence. The window is [START, START+LEN).
//   3  SLC  slice count, 1-16 in equal zones. 1 is one-shot mode (the whole window, the note
//           transposes). Above 1 the window is cut into SLC equal slices and the trig note
//           selects one: note 60 is slice 0, 61 is slice 1, and notes past the last slice clamp
//           to it rather than wrapping, so a chopped loop lies across the pads in order.
// AMP
//   8  ATK  attack. 0 is none at all -- the first sample is at full level, because a one-shot's
//           transient IS the sound -- and 1-127 is 0.5 ms * 2^(11 * knob), so 0.5 ms to about 1 s.
//   9  DEC  decay to silence, 5 ms * 2^(11.6 * knob): 5 ms to about 16 s, and **127 means hold**
//           (sustain 1.0), which is the setting a one-shot wants: the sound ends because the
//           sample ends. Below 127 the decay runs from the trigger with sustain 0, so DEC
//           shortens a hit without editing LEN.
//  10  PLY  play mode, four zones of 32: 0-31 forward one-shot, 32-63 forward loop, 64-95
//           reverse one-shot, 96-127 reverse loop. Loop and reverse are one knob because SRC and
//           AMP have 8 slots between them and both of these are a switch, not a sweep. Looping
//           repeats the window (or the slice), which is what makes a loop track a loop track.
//  11  LVL  output level, square law, 0-1. Square gives usable control over the quiet end.
// ASR -- SUS and REL only (2026-11-26): the attack has always been ATK on AMP, so the page's ATK
// and fourth knob are not this machine's. Both at 0 are the machine as it was, bit for bit.
//  25  SUS  sustain, 0 to 1. 0 leaves DEC in charge: the note decays to silence, or holds to the
//           sample's end with DEC at the top, whatever the step's LEN. Above 0 the note holds at
//           SUS (at the peak with DEC at the top) while a KEYS pad is held or the step's LEN
//           lasts, then fades over REL: a looped sample becomes a pad. As GRAIN's (dsp/grain.cpp).
//  26  REL  release, 30 ms at 0 (the old fixed declick) to 8 s exponential: what STOP, a key-up
//           or LEN's end leaves.

float sample_release_seconds(uint8_t value) {
    return kReleaseS * exp2(kReleaseOctaves * float(value) * (1.0f / 127.0f));
}

void Sampler::init(float sample_rate) {
    rate_ = sample_rate > 1.0f ? sample_rate : 48000.0f;
    inv_rate_ = reciprocal(rate_);
    rate_ratio_ = source_rate_ * inv_rate_;
    for (Voice &v : voices_) {
        v = Voice{};
        v.amp.kill();
    }
    steal_cursor_ = 0;
    active_ = false;
    // A machine must be safe to trigger before the first prepare(), so derive from mid values.
    TrackParams defaults{};
    for (int i = 0; i < kParams; i++) defaults.set(i, 64);
    prepare(defaults);
}

void Sampler::prepare(const TrackParams &params) {
    // 64 is exactly unity, so a pattern written at the centre plays at the sample's own pitch.
    pitch_ratio_ = semitones((float(params.get(0)) - 64.0f) * (24.0f / 63.0f));
    start_unit_ = params.unit(1);
    length_unit_ = params.unit(2);
    slices_ = clampi(1 + int32_t(params.unit(3) * float(kSlicesMax - 1) + 0.5f), 1, kSlicesMax);
    recompute_window();

    // ATK 0 is NO attack: a shape whose attack is under one step has coefficient 1, so the first
    // sample is already at full level. That is what a one-shot wants -- the transient is the
    // sound -- so it is the default rather than something to dial in.
    const float attack_knob = params.unit(8);
    const float attack = attack_knob > 0.0f ? 0.0005f * exp2(11.0f * attack_knob) : 0.0f;
    const float decay = 0.005f * exp2(11.6f * params.unit(9));      // 5 ms to ~16 s
    // The times above are already times-to-1%, which is what EnvelopeShape::make wants
    // (docs/ENAGA_API.md, "Gotchas"): there is no reference tau here to multiply by ln(100).
    // DEC at the top holds; SUS up (the ASR page) holds at SUS while gated. Both ASR bytes at 0
    // give exactly the old shape: sustain 0 or 1, the 30 ms release.
    const uint8_t sus = params.get(Page::asr, 1);
    sustains_ = sus > 0;
    const float sustain = params.get(9) >= 127 ? 1.0f : params.unit(Page::asr, 1);
    amp_shape_ = EnvelopeShape::make(attack, decay, sustain,
                                     sample_release_seconds(params.get(Page::asr, 2)), rate_);

    const int zone = int(params.get(10)) >> 5;    // four zones of 32: a shift, not a divide
    loop_ = (zone & 1) != 0;
    reverse_ = zone >= 2;

    const float level = params.unit(11);
    out_gain_ = level * level;
}

// START, LEN and SLC against the resident sample. Called from prepare() and from set_sample(),
// because the window is in frames and a new sample changes what a knob position means.
void Sampler::recompute_window() {
    window_start_ = 0;
    window_len_ = 0;
    slice_frames_ = 0.0f;
    play_len_ = 0;
    cuts_ = 0;
    if (!playable_) return;

    if (fifo_ != nullptr) {
        // A stream plays from its first frame, forward: no START, no slices, no reverse, because
        // each would need the stream to jump (set_stream, docs/FEATURES.md). LEN is an END point
        // and needs nothing of the card: the voice stops, or loops back to the head, that far
        // into the file. At the top it is exactly the file (a float cannot hold every length
        // past 2^24 frames, and the last frame is not to be lost to rounding).
        const int32_t total = int32_t(stream_total_);
        window_len_ = length_unit_ >= 1.0f
                          ? total
                          : clampi(int32_t(length_unit_ * float(total) + 0.5f), 0, total);
        slice_frames_ = float(window_len_);
        play_len_ = window_len_;
        return;
    }

    if (zone_count_ >= 2) {
        // Zones: the window is the last-played zone's, for wave_view. Each trigger works out its
        // own zone's (start()); SLC does nothing.
        zone_play_window(zone_view_, window_start_, window_len_);
        slice_frames_ = float(window_len_);
        play_len_ = window_len_;
        return;
    }

    // The range START and LEN work in: the file, or one zone's START..END window, which is
    // otherwise the file as it always was (slices, AUTO and a transposing note included).
    const int32_t lo = zone_count_ == 1 ? zones_[0].first : 0;
    const int32_t span = zone_count_ == 1 ? zones_[0].length : frames_;
    if (span <= 0) return;
    const int32_t last = span - 1;
    window_start_ = lo + clampi(int32_t(start_unit_ * float(last) + 0.5f), 0, last);
    const int32_t available = lo + span - window_start_;
    window_len_ = clampi(int32_t(length_unit_ * float(available) + 0.5f), 0, available);
    slice_frames_ = float(window_len_) * kInvSlices[slices_ - 1];
    play_len_ = clampi(int32_t(slice_frames_), 0, window_len_);

    const int32_t end = window_start_ + window_len_;
    int n = 0;
    // SLC MAN: every hand-placed point inside the window, SLC aside. None inside: one slice.
    if (man_) {
        cut_[n++] = window_start_;
        for (int i = 0; i < man_count_; i++) {
            const int32_t at = man_at_[i];
            if (at > cut_[n - 1] && at < end) cut_[n++] = at;
        }
        cut_[n] = end;
        cuts_ = n;
        if (n == 1) {
            slice_frames_ = float(window_len_);
            play_len_ = window_len_;
            cuts_ = 0;
        }
        return;
    }

    // SLC AUTO: the window cut at the strongest slices_ - 1 points inside it, in place order.
    if (!auto_ || slices_ < 2 || points_.count == 0) return;
    cut_[n++] = window_start_;
    for (int i = 0; i < points_.count; i++) {
        const int32_t at = int32_t(points_.at[i]);
        if (int(points_.rank[i]) >= slices_ - 1 || at <= window_start_ || at >= end) continue;
        cut_[n++] = at;
    }
    if (n < 2) return;                 // no point inside the window: equal slices, as without
    cut_[n] = end;
    cuts_ = n;
}

// A zone's START..END window shaped by STA and LEN, as recompute_window shapes the whole file:
// STA linear over the window, LEN over what is left after it.
void Sampler::zone_play_window(int zone, int32_t &base, int32_t &len) const {
    const ZonePlay &z = zones_[clampi(zone, 0, zone_count_ > 0 ? zone_count_ - 1 : 0)];
    base = z.first;
    len = 0;
    if (z.length <= 0) return;
    const int32_t into = clampi(int32_t(start_unit_ * float(z.length - 1) + 0.5f), 0, z.length - 1);
    const int32_t available = z.length - into;
    base = z.first + into;
    len = clampi(int32_t(length_unit_ * float(available) + 0.5f), 0, available);
}

// LVL and GAIN in dB as one factor, TUN as a ratio, and the window: control rate, when a zone's
// sound arrives (Cmd::set_sample, Cmd::kit_recall), never per trigger.
void Sampler::apply_zone_sound(ZonePlay &zone, const ZoneSound &sound) {
    zone.sound = sound;
    uint32_t first = 0, length = 0;
    zone_window(sound, uint32_t(zone.file_frames), first, length);
    zone.first = zone.file_base + int32_t(first);
    zone.length = int32_t(length);
    const float db = float(zone_level_sanitized(sound.level)) +
                     0.5f * float(zone_gain_sanitized(sound.gain));
    zone.gain = db == 0.0f ? 1.0f : exp2(db * (1.0f / 6.0206f));
    const int8_t tune = zone_tune_sanitized(sound.tune);
    zone.ratio = tune == 0 ? 1.0f : semitones(float(tune));
    zone.mode = zone_mode_sanitized(sound.mode);
    zone.choke = zone_choke_sanitized(sound.choke);
}

void Sampler::set_zones(const ZoneLayout &layout) {
    zone_count_ = 0;
    zone_view_ = 0;
    if (playable_ && fifo_ == nullptr) {
        const int count = layout.count < kZonesMax ? int(layout.count) : kZonesMax;
        for (int z = 0; z < count; z++) {
            // Checked against the buffer before anything is read through it: the layout came
            // across the ring, and a zone past the end is a read past the track's range.
            const uint32_t base = layout.base[z];
            const uint32_t frames = layout.frames[z];
            if (base >= uint32_t(frames_) || frames > uint32_t(frames_) - base) break;
            ZonePlay &zone = zones_[z];
            zone.file_base = int32_t(base);
            zone.file_frames = int32_t(frames);
            apply_zone_sound(zone, layout.sound[z]);
            zone_count_ = z + 1;
        }
    }
    recompute_window();
}

void Sampler::set_zone_sound(int index, const ZoneSound &sound) {
    if (index < 0 || index >= zone_count_) return;
    apply_zone_sound(zones_[index], sound);
    recompute_window();
}

void Sampler::set_zone_field(int index, ZoneField field, uint32_t value) {
    if (index < 0 || index >= zone_count_) return;
    ZoneSound sound = zones_[index].sound;
    zone_set_field(sound, field, value);
    apply_zone_sound(zones_[index], sound);
    recompute_window();
}

void Sampler::set_tick_frames(float frames) {
    bar_frames_ = frames > 0.0f ? frames * 384.0f : 0.0f;     // 384 ticks: a 4/4 bar at 96 PPQN
    inv_bar_frames_ = bar_frames_ > 0.0f ? reciprocal(bar_frames_) : 0.0f;
}

// --- BAR on the bar line ---------------------------------------------------

namespace {

// 1 / bars for a BAR zone's 1, 2, 4 or 8: no divide.
inline float inv_bars(uint32_t bars) {
    return bars >= 8u ? 0.125f : (bars >= 4u ? 0.25f : (bars >= 2u ? 0.5f : 1.0f));
}

}  // namespace

// Where in a BAR zone's window of `len` frames the song is, `into` frames past bar `bar`'s line:
// the share of its bars that have gone by since the last multiple of `bars`, counted from the
// transport's bar 0, so the window's first frame is on that bar line. Control rate.
int32_t Sampler::bar_phase(uint32_t bars, uint32_t bar, float into, int32_t len) const {
    float u = (float(bar & (bars - 1u)) + into * inv_bar_frames_) * inv_bars(bars);
    u -= float(int32_t(u));           // into may be negative, or past the bar: wrap to [0, 1)
    if (u < 0.0f) u += 1.0f;
    const int32_t pos = int32_t(u * float(len));
    return pos < 0 ? 0 : (pos >= len ? len - 1 : pos);
}

// A BAR voice reading at exactly its bars' rate: nothing but the tempo sets its step. PIT, TUN,
// the trig note's pitch or the LFO on PIT move it off, and it is then left to run.
bool Sampler::on_bar_rate(const Voice &v) const {
    const float other = rate_ratio_ * pitch_ratio_ * v.note_ratio * pitch_mod_ratio_;
    return other > 0.999f && other < 1.001f;
}

void Sampler::on_bar(uint32_t bar, int32_t frame) {
    own_clock_.on_bar(bar, frame);
    if (bar_frames_ <= 0.0f) return;
    for (Voice &v : voices_) {
        if (!v.playing || v.bars == 0 || v.fade > 0 || v.len < kMinFrames || !on_bar_rate(v)) {
            continue;
        }
        // Where the read belongs at this block's start, `frame` frames before the line.
        const uint32_t bars = v.bars;
        const int32_t want = bar_phase(bars, bar, float(-frame), v.len);
        if ((bar & (bars - 1u)) != 0u) {
            // Not the loop's own first bar: moved only when it is lost (dsp/loopsync.hpp), as
            // far off as kLoopLostFrames of time is in the window's frames.
            const float lost = float(kLoopLostFrames) * float(v.len) * inv_bar_frames_ *
                               inv_bars(bars);
            const int32_t d = want >= v.pos ? want - v.pos : v.pos - want;
            const int32_t apart = d < v.len - d ? d : v.len - d;
            if (float(apart) <= lost) continue;
        }
        v.pos = want;
        v.frac = 0;
    }
}

void Sampler::advance_clock(int frames, bool running) { own_clock_.advance(frames, running); }

void Sampler::BarClock::advance(int frames, bool running) {
    if (!running) {
        known = false;
        return;
    }
    if (!known) return;
    line -= frames;
    // Hours without a bar line (the clock stalled under an outside sync): forget it rather than
    // wrap. A bar line puts it back.
    if (line < -(1 << 30)) known = false;
}

void Sampler::set_slice_points(const SlicePoints &points) {
    points_ = points;
    if (points_.count > SlicePoints::kMax) points_.count = 0;
    recompute_window();
}

void Sampler::set_auto_slices(bool on) {
    auto_ = on;
    recompute_window();
}

void Sampler::set_man_slices(const uint32_t *at, int count, bool on) {
    man_count_ = 0;
    for (int i = 0; at != nullptr && i < count && i < kSlicesMax - 1; i++) {
        man_at_[man_count_++] = at[i] > uint32_t(INT32_MAX) ? INT32_MAX : int32_t(at[i]);
    }
    man_ = on;
    recompute_window();
}

int32_t Sampler::slice_start(int i) const {
    if (cuts_ > 0) return cut_[clampi(i, 0, cuts_ - 1)];
    if (man_) return window_start_;
    return window_start_ + int32_t(float(clampi(i, 0, slices_ - 1)) * slice_frames_);
}

void Sampler::wave_view(WaveView &view) const {
    view = WaveView{};
    if (!playable_) return;
    const float scale = view_scale_;
    if (window_len_ > 0) {
        view.lo = wave_column(float(window_start_), scale);
        view.hi = wave_column(float(window_start_ + window_len_ - 1), scale);
    }
    // The slice starts after the first (which is the window's own start, drawn as STA).
    const int count = fifo_ != nullptr ? 1 : slice_count();
    for (int i = 1; i < count; i++) wave_set_cut(view, wave_column(float(slice_start(i)), scale));
    int m = 0;
    float loudest = -1.0f;
    for (const Voice &v : voices_) {
        if (!v.playing || m >= WaveView::kMarks) continue;
        // pos counts up from the window's start whichever way the voice plays (sample.hpp).
        const int32_t frame = v.read0 + (v.dir > 0 ? v.pos : -v.pos);
        const float level = v.amp.level() * v.gain;
        if (level > loudest) {
            loudest = level;
            view.frame = frame;
        }
        const int glow = 1 + int(level * 14.0f + 0.5f);
        view.mark[m] = wave_column(float(frame), scale);
        view.glow[m] = uint8_t(glow > 15 ? 15 : glow);
        m++;
    }
}

bool Sampler::envelope_now(uint8_t &stage, float &level) const {
    const Voice *loudest = nullptr;
    for (const Voice &v : voices_) {
        if (v.playing && (loudest == nullptr || v.amp.level() > loudest->amp.level())) loudest = &v;
    }
    if (loudest == nullptr) return false;
    stage = uint8_t(loudest->amp.stage());
    level = loudest->amp.level();
    return true;
}

void Sampler::set_sample(const int16_t *data, uint32_t frames, int channels, float source_rate) {
    // The voices are reading the buffer that is being taken away, so they stop. A crossfade
    // between two samples belongs to the app, which has both buffers; the machine has one.
    kill_all();
    fifo_ = nullptr;
    stream_total_ = 0;
    points_ = SlicePoints{};           // the old sample's; the engine hands the new one's next
    zone_count_ = 0;                   // likewise its zones (set_zones)
    zone_view_ = 0;

    const bool ok = data != nullptr && (channels == 1 || channels == 2) &&
                    frames >= uint32_t(kMinFrames) && frames <= uint32_t(kMaxFrames);
    data_ = ok ? data : nullptr;
    frames_ = ok ? int32_t(frames) : 0;
    channels_ = ok ? channels : 1;
    playable_ = ok;

    source_rate_ = source_rate > 1.0f ? source_rate : rate_;
    rate_ratio_ = source_rate_ * inv_rate_;
    // int16 to float, with the stereo sum's halving folded in: the tap adds L and R, so a stereo
    // source is summed to mono for free (machines are mono; pan lives in the insert chain).
    src_scale_ = (channels_ == 2 ? 0.5f : 1.0f) * (1.0f / 32768.0f);
    view_scale_ = ok ? float(kWaveColumns) * reciprocal(float(frames_)) : 0.0f;
    recompute_window();
}

void Sampler::set_stream(const int16_t *head, uint32_t head_frames, uint32_t total_frames,
                         int channels, float source_rate, StreamFifo *fifo) {
    set_sample(head, head_frames, channels, source_rate);
    const bool ok = playable_ && fifo != nullptr && total_frames > head_frames &&
                    total_frames <= kMaxStreamFrames;
    if (!ok) {
        set_sample(nullptr, 0, 1, rate_);
        return;
    }
    fifo_ = fifo;
    stream_total_ = total_frames;
    view_scale_ = float(kWaveColumns) * reciprocal(float(total_frames));   // the whole file's
    fifo_->reset(channels_, uint32_t(frames_));
    recompute_window();
}

void Sampler::trigger(const Trig &trig) {
    // No sample, or a window too short for four taps: silent, and the machine never goes active.
    // docs/SPEC.md asks for exactly this -- a track whose sample is still loading stays silent.
    // With zones each zone has its own window, which start() checks.
    if (!playable_ || (zone_count_ < 2 && play_len_ < kMinFrames)) return;

    // A stream has one voice: there is one stream behind it, and it reads on from one place.
    int pick = fifo_ != nullptr ? 0 : -1;
    for (int i = 0; pick < 0 && i < kVoices; i++) {
        if (!voices_[i].busy()) {
            pick = i;
            break;
        }
    }
    if (pick < 0) {
        // Steal the quietest voice, which is the one furthest through its decay. The scan starts
        // at a rotating cursor so that voices held at the same level (DEC = hold, the usual
        // setting) are stolen in turn rather than always the first one.
        static_assert((kVoices & (kVoices - 1)) == 0, "the steal cursor masks instead of dividing");
        pick = steal_cursor_;
        float lowest = voices_[pick].amp.level();
        for (int n = 1; n < kVoices; n++) {
            const int i = (steal_cursor_ + n) & (kVoices - 1);
            const float level = voices_[i].amp.level();
            if (level < lowest) {
                lowest = level;
                pick = i;
            }
        }
        steal_cursor_ = (pick + 1) & (kVoices - 1);
    }

    Voice &v = voices_[pick];
    // A voice that is still loud is faded out first and the new note starts at the end of the
    // fade. Below kFadeFloor the splice is inaudible, so it starts straight away instead.
    if (v.fade == 0 && v.playing && v.amp.level() > kFadeFloor) {
        v.fade = kFadeFrames;
        v.gain = 1.0f;
    }
    v.next = trig;
    v.release_on_start = false;
    v.wait = trig.frame > 65535u ? 65535 : int(trig.frame);
    // Where this falls on the bar clock, for a BAR zone (start). From the trig's own frame: a
    // fade before it starts is 0.5 ms the loop takes no account of.
    const BarClock &bars = clock();
    v.sync_known = bars.known && bar_frames_ > 0.0f;
    v.sync_bar = bars.bar;
    v.sync_into = int32_t(v.wait) - bars.line;
    if (v.wait < v.fade) v.wait = v.fade;
    v.pending = true;
    active_ = true;
}

void Sampler::release_all() {
    // STOP once: let the envelope go, so what is sounding gets kReleaseS of tail instead of a
    // step to zero. A pending trig still starts -- it was scheduled before the stop.
    for (Voice &v : voices_) {
        if (v.playing) v.amp.gate_off();
        v.gate = -1;
        v.one_shot = false;
    }
}

void Sampler::release(uint8_t note) {
    // `next` is the trig a voice is playing once it has started, and the one it is waiting for
    // before that.
    for (Voice &v : voices_) {
        if (v.next.note != note) continue;
        if (v.pending) v.release_on_start = true;
        else if (v.playing) v.amp.gate_off();
        v.gate = -1;
    }
}

void Sampler::kill_all() {
    for (Voice &v : voices_) {
        v.pending = false;
        v.wait = 0;
        silence(v);
    }
    active_ = false;
}

void Sampler::render_add(float *out, int frames) { render_all(out, nullptr, frames); }

// The engine asks stereo() before each block and renders through here only while it holds: a
// stereo file, resident, with WID up (sample.hpp).
void Sampler::render_add_stereo(float *left, float *right, int frames) {
    render_all(left, stereo() ? right : nullptr, frames);
}

void Sampler::render_all(float *out, float *right, int frames) {
    if (!active_) return;      // nothing sounding and nothing pending: an idle machine costs a test
    if (!playable_) {
        // The sample went away between blocks (a swap, or a load that failed). Silence, now.
        kill_all();
        return;
    }
    int done = 0;
    while (done < frames) {
        const int n = frames - done < kBlock ? frames - done : kBlock;
        float *const r = right != nullptr ? right + done : nullptr;
        for (Voice &v : voices_) render_voice(v, out + done, r, n);
        done += n;
    }
    bool busy = false;
    for (const Voice &v : voices_) busy = busy || v.busy();
    active_ = busy;
}

const char *Sampler::param_name(int index) const {
    static const char *const names[kParams] = {
        "PIT", "STA", "LEN", "SLC",      // SRC
        "---", "---", "---", "---",      // FLTR: the insert chain's
        "ATK", "DEC", "PLY", "LVL",      // AMP
        "---", "---", "---", "---",      // FX: the insert chain's
    };
    return index >= 0 && index < kParams ? names[index] : "---";
}

// --- voices ---------------------------------------------------------------

void Sampler::start(Voice &v) {
    const Trig t = v.next;
    v.pending = false;
    v.wait = 0;
    v.fade = 0;
    v.gain = 1.0f;
    v.playing = false;
    v.zone = -1;
    v.zone_choke = 0;
    v.bars = 0;
    v.zone_gated = false;
    v.zone_gain = 1.0f;
    if (!playable_ || (zone_count_ < 2 && play_len_ < kMinFrames)) return;

    if (fifo_ != nullptr) {
        // The whole file, forward, from frame 0: the head is resident and the rest comes once
        // the engine has the stream reopened after it.
        v.note_ratio = clamp(semitones(float(int(t.note) - kRootNote)), kStepMin, kStepMax);
        v.len = play_len_;
        v.dir = 1;
        v.read0 = 0;
        v.loop = loop_;
        v.pos = 0;
        v.frac = 0;
        v.safe_lo = 0;
        v.safe_hi = -1;
        restart_stream();
        const float velocity = float(t.velocity) * (1.0f / 127.0f);
        v.level = clamp(velocity * (t.accent ? 1.25f : 1.0f), 0.0f, 1.0f);
        v.amp.gate_on(true);
        v.playing = true;
        open_gate(v, t);
        return;
    }

    int32_t base = window_start_;
    int32_t len = play_len_;
    bool loop = loop_;
    if (zone_count_ >= 2) {
        // The note picks the zone; its TUN is the pitch, STA and LEN shape its window.
        const int zone = zone_for_note(int(t.note), zone_count_);
        const ZonePlay &z = zones_[zone];
        zone_play_window(zone, base, len);
        if (zone_view_ != zone) {
            zone_view_ = zone;
            recompute_window();          // wave_view shows the zone that played
        }
        v.note_ratio = z.ratio;
        v.zone = int8_t(zone);
        v.zone_choke = z.choke;
        v.bars = uint8_t(zone_bars(z.mode));
        v.zone_gated = z.mode == kZoneModeLoop;
        v.zone_gain = z.gain;
        loop = loop || z.mode != kZoneModeOne;
    } else if (cuts_ > 0) {
        // SLC AUTO: the note picks a slice between two detected cuts, clamped as below.
        const int slice = clampi(int32_t(t.note) - kRootNote, 0, cuts_ - 1);
        base = cut_[slice];
        len = cut_[slice + 1] - base;
        v.note_ratio = 1.0f;
    } else if (slices_ > 1 && !man_) {
        // The note picks a slice. Clamped, not wrapped: notes past the last slice hold on it,
        // which keeps a chopped loop in order across the pads and needs no integer modulo.
        const int32_t slice = clampi(int32_t(t.note) - kRootNote, 0, slices_ - 1);
        base = window_start_ + int32_t(float(slice) * slice_frames_);
        base = clampi(base, 0, frames_ - 1);
        if (base + len > frames_) len = frames_ - base;      // the last slice can be short
        v.note_ratio = 1.0f;
    } else {
        v.note_ratio = clamp(semitones(float(int(t.note) - kRootNote)), kStepMin, kStepMax);
    }
    if (zone_count_ == 1) {
        // One zone is the file with its zone's sound: the note transposes as for any one-shot,
        // TUN on top.
        const ZonePlay &z = zones_[0];
        v.note_ratio = clamp(v.note_ratio * z.ratio, kStepMin, kStepMax);
        v.zone = 0;
        v.zone_choke = z.choke;
        v.bars = uint8_t(zone_bars(z.mode));
        v.zone_gated = z.mode == kZoneModeLoop;
        v.zone_gain = z.gain;
        loop = loop || z.mode != kZoneModeOne;
    }
    if (len < kMinFrames) return;      // fewer frames than the interpolator has taps: silent

    if (v.zone >= 0) cut_zone_voices(v);

    v.len = len;
    v.dir = reverse_ ? -1 : 1;
    v.read0 = reverse_ ? base + len - 1 : base;
    v.loop = loop;
    v.pos = 0;
    v.frac = 0;
    // A BAR zone starts where the song is in its bars, so its first frame is on a bar line
    // (on_bar). Stopped, or before the first bar line, it starts at its START.
    if (v.bars != 0 && v.sync_known && bar_frames_ > 0.0f) {
        v.pos = bar_phase(v.bars, v.sync_bar, float(v.sync_into), len);
    }

    // The safe interior, in window positions: the range of pos over which all four taps are
    // inside the buffer. Forward the taps are base-1..base+2, so the read frame must be in
    // [1, frames-3]; reversed they are base+1..base-2, so it must be in [2, frames-2]. Outside
    // this range -- which is at most a couple of frames at each end of the BUFFER, and only when
    // the window reaches them -- generate() takes the clamped path instead.
    const int32_t last = frames_ - 1;
    int32_t lo, hi;
    if (v.dir > 0) {
        lo = 1 - v.read0;
        hi = last - 2 - v.read0;
    } else {
        lo = v.read0 - (last - 1);
        hi = v.read0 - 2;
    }
    v.safe_lo = lo < 0 ? 0 : lo;
    v.safe_hi = hi > len - 1 ? len - 1 : hi;

    // The edges (Edges, above): the file this window is cut from, its first and last frame.
    int32_t file_lo = 0, file_hi = last;
    if (v.zone >= 0) {
        file_lo = zones_[v.zone].file_base;
        file_hi = file_lo + zones_[v.zone].file_frames - 1;
    }
    // In playing order: the frame a start reads first and the one an end reads last.
    const int32_t from = v.dir > 0 ? file_lo : file_hi;
    const int32_t to = v.dir > 0 ? file_hi : file_lo;
    const int32_t end_frame = v.read0 + v.dir * (len - 1);
    // Forward, the start is START, a slice's or a zone's: where the player chose to begin, often
    // on a transient, which plays as it is (ATK 0 is no attack). Reversed, the first frame read
    // is the window's END, a cut: that one fades in.
    v.cut_start = v.dir < 0 && v.read0 != from;
    v.fade_in = v.dir < 0 && (v.read0 + v.dir * v.pos) != from ? kStartFade : 0;
    v.edge = end_frame != to && (!loop || len >= kLoopEdgeMin) ? kEdgeFade : kEdgeNone;
    v.xfade = 0.0f;
    v.inv_xfade = 0.0f;
    if (loop && len >= kLoopEdgeMin) {
        // The frames before the start in playing order, that the seam crossfades into.
        const int32_t before = v.dir > 0 ? v.read0 - file_lo : file_hi - v.read0;
        float xf = float(len) * 0.25f;
        xf = xf < kLoopXfadeMax ? xf : kLoopXfadeMax;
        if (float(before) >= xf + 3.0f && xf >= 4.0f) {
            v.edge = kEdgeXfade;
            v.xfade = xf;
            v.inv_xfade = reciprocal(xf);
        }
    }

    const float velocity = float(t.velocity) * (1.0f / 127.0f);
    v.level = clamp(velocity * (t.accent ? 1.25f : 1.0f), 0.0f, 1.0f);
    v.amp.gate_on(true);
    v.playing = true;
    open_gate(v, t);
}

// A zone starting cuts what it chokes: every sounding voice of a zone in its CHK group, and, for
// a BAR zone, any voice still playing the same zone, so a retriggered loop restarts rather than
// stacking. The steal's 0.5 ms fade, or at once when it is already quiet.
void Sampler::cut_zone_voices(const Voice &starting) {
    for (Voice &u : voices_) {
        if (&u == &starting || !u.playing || u.pending || u.zone < 0) continue;
        const bool group = starting.zone_choke != 0 && u.zone_choke == starting.zone_choke;
        const bool same_loop = starting.bars != 0 && u.zone == starting.zone;
        if (!group && !same_loop) continue;
        if (u.fade > 0) continue;                       // already on its way out
        if (u.amp.level() * u.gain > kFadeFloor) {
            u.fade = kFadeFrames;
            u.gain = 1.0f;
        } else {
            silence(u);
        }
    }
}

// This note's LEN, counted from now, only with SUS up: at SUS 0 DEC ends the note, or the sample
// does, as it always has. A note with neither a LEN nor a key-up to come is a one-shot, which with
// SUS up must let go by itself (render_voice) or it would hold for ever.
void Sampler::open_gate(Voice &v, const Trig &t) {
    // A LOOP zone is ended by the step's LEN whatever SUS says; a BAR zone by nothing but a cut,
    // a retrigger or STOP, so it is never a one-shot that SUS lets go of.
    v.gate = (sustains_ || v.zone_gated) && v.bars == 0 && t.gate_frames > 0
                 ? int32_t(t.gate_frames > kGateMax ? kGateMax : t.gate_frames)
                 : -1;
    v.one_shot = v.gate < 0 && !t.held && v.bars == 0;
    if (v.release_on_start) {
        v.amp.gate_off();
        v.release_on_start = false;
        v.gate = -1;
        v.one_shot = false;
    }
}

void Sampler::silence(Voice &v) {
    v.amp.kill();
    v.gate = -1;
    v.one_shot = false;
    v.playing = false;
    v.fade = 0;
    v.gain = 1.0f;
}

void Sampler::render_voice(Voice &v, float *out, float *right, int n) {
    int i = 0;
    while (i < n) {
        if (v.pending && v.wait == 0) {
            start(v);      // sample-accurate: the note begins on trig.frame
            continue;
        }
        // A one-shot with SUS up: nothing will end it, so it lets go now (as GRAIN and the VAs),
        // and SUS raised under a sounding one-shot does too.
        if (v.playing && v.one_shot && sustains_) {
            v.amp.gate_off();
            v.one_shot = false;
        }
        int k = n - i;
        if (v.pending && v.wait < k) k = v.wait;
        if (v.fade > 0 && v.fade < k) k = v.fade;
        if (v.gate > 0 && v.gate < k) k = int(v.gate);   // and at LEN's end: released on its frame
        run(v, out + i, right != nullptr ? right + i : nullptr, k);
        if (v.pending) v.wait -= k;
        if (v.gate > 0) {
            v.gate -= k;
            if (v.gate <= 0) {
                v.amp.gate_off();                         // LEN is over: into REL, no click
                v.gate = -1;
            }
        }
        if (v.fade > 0) {
            v.fade -= k;
            if (v.fade == 0) silence(v);   // faded to zero: drop whatever was sounding
        }
        i += k;
    }
}

void Sampler::run(Voice &v, float *out, float *right, int n) {
    if (!v.playing) return;

    // Control rate, once per voice per block, because the trig note and PIT both move the step.
    // The fixed-point step is built here and nothing in the loop divides.
    // A BAR zone's window is stretched over its bars at the tempo now, so a tempo change is
    // followed from the next block.
    const float bar_ratio = v.bars != 0 && bar_frames_ > 0.0f
                                ? float(v.len) * reciprocal(float(v.bars) * bar_frames_)
                                : 1.0f;
    const float step = clamp(rate_ratio_ * pitch_ratio_ * v.note_ratio * pitch_mod_ratio_ * bar_ratio,
                             kStepMin, kStepMax);
    const int32_t istep = int32_t(step);
    const float fraction = (step - float(istep)) * kFracScale;
    const uint32_t fstep = uint32_t(int32_t(clamp(fraction, 0.0f, kFracScale - 1.0f)));
    const float inv_step = reciprocal(step);

    if (fifo_ != nullptr) {
        if (channels_ == 2) generate_stream<2>(v, istep, fstep, voice_, n);
        else generate_stream<1>(v, istep, fstep, voice_, n);
    } else if (right != nullptr) {
        const int32_t pos = v.pos;
        const uint32_t frac = v.frac;
        generate<2, true>(v, istep, fstep, inv_step, voice_, voice_right_, n);
        declick<2, true>(v, pos, frac, istep, fstep, step, inv_step, voice_, voice_right_, n);
    } else if (channels_ == 2) {
        const int32_t pos = v.pos;
        const uint32_t frac = v.frac;
        generate<2>(v, istep, fstep, inv_step, voice_, nullptr, n);
        declick<2>(v, pos, frac, istep, fstep, step, inv_step, voice_, nullptr, n);
    } else {
        const int32_t pos = v.pos;
        const uint32_t frac = v.frac;
        generate<1>(v, istep, fstep, inv_step, voice_, nullptr, n);
        declick<1>(v, pos, frac, istep, fstep, step, inv_step, voice_, nullptr, n);
    }

    v.amp.render(env_, n, amp_shape_);
    const float gain = out_gain_ * v.level * src_scale_ * v.zone_gain;
    if (right != nullptr && fifo_ == nullptr) {
        // A stereo file in stereo: the pair as mid and side, the side times WID. src_scale_ holds
        // the mono sum's 0.5, so at WID 127 each side is its own channel at unity and at 0 both
        // are the sum. The steal fade rides on the envelope here.
        const float s = float(width_) * (1.0f / 127.0f);
        if (v.fade > 0) {
            float g = v.gain;
            for (int i = 0; i < n; i++) {
                env_[i] *= g;
                g -= kFadeStep;
            }
            v.gain -= kFadeStep * float(n);
            if (v.gain < 0.0f) v.gain = 0.0f;
        }
        strata_sample_mix_pair(out, right, voice_, voice_right_, env_, n, gain * (1.0f + s),
                               gain * (1.0f - s));
    } else if (v.fade > 0) {
        // The steal fade needs a walking gain, so the VCA and the mix are two passes here. Only
        // on the steal path, and only for kFadeFrames.
        enaga_multiply(voice_, env_, n);
        mix_ramp(out, voice_, n, gain * v.gain, -gain * kFadeStep);
        v.gain -= kFadeStep * float(n);
        if (v.gain < 0.0f) v.gain = 0.0f;
    } else {
        // The VCA and the mix into the track buffer in one pass over the block.
        enaga_mix_product(out, voice_, env_, n, gain);
    }

    // The window ending stops the voice; so does the envelope reaching zero, which is what says
    // a sustain-0 one-shot has finished (docs/ENAGA_API.md, "Gotchas").
    if (!v.playing || Voice::done(v.amp)) {
        v.playing = false;
        v.amp.kill();
    }
}

template <int kCh, bool kPair>
void Sampler::generate(Voice &v, int32_t istep, uint32_t fstep, float inv_step, float *dst,
                       float *right, int n) {
    const int16_t *const src = data_;
    const int32_t last = frames_ - 1;
    const int stride = v.dir * kCh;
    const int istride = int(istep) * stride;

    int i = 0;
    while (i < n && v.playing) {
        if (v.pos < v.safe_lo || v.pos > v.safe_hi) {
            // The guarded path. Every tap index is clamped into the buffer, so the edge sample
            // is held rather than read past -- an out-of-bounds read here does not fault, it
            // returns garbage, and a crackle nobody can trace is the worst outcome in this file.
            // A handful of samples per note and per loop wrap, so the clamps are never hot.
            const int32_t base = clampi(v.read0 + v.dir * v.pos, 0, last);
            const int32_t i0 = clampi(base - v.dir, 0, last);
            const int32_t i2 = clampi(base + v.dir, 0, last);
            const int32_t i3 = clampi(base + 2 * v.dir, 0, last);
            const float t = float(int32_t(v.frac)) * kInvFracScale;
            if constexpr (kPair) {
                right[i] = hermite4(float(src[i0 * 2 + 1]), float(src[base * 2 + 1]),
                                    float(src[i2 * 2 + 1]), float(src[i3 * 2 + 1]), t);
                dst[i++] = hermite4(float(src[i0 * 2]), float(src[base * 2]), float(src[i2 * 2]),
                                    float(src[i3 * 2]), t);
            } else {
                dst[i++] = hermite4(tap<kCh>(src + i0 * kCh), tap<kCh>(src + base * kCh),
                                    tap<kCh>(src + i2 * kCh), tap<kCh>(src + i3 * kCh), t);
            }
        } else {
            // The interior. How many samples fit before pos leaves the safe range: a float
            // estimate (float division is hardware, integer division does not exist on this
            // core), then an exact integer check, because enaga_reciprocal is only good to 2e-7
            // and "never read outside the buffer" is not a 2e-7 kind of rule.
            const int room = n - i;
            const float estimate = float(v.safe_hi - v.pos - 1) * inv_step + 1.0f;
            int k = estimate >= float(room) ? room : (estimate >= 1.0f ? int(estimate) : 1);
            while (k > 1 && run_end(v.pos, v.frac, istep, fstep, k) > v.safe_hi) k >>= 1;

            // The run itself is a cl6x loop (dsp/sampleloops.ti.c): the same read4 and the same
            // stepping as the loop that used to be here, which GCC compiled in every build. The
            // last sample is read without advancing, so the pointer is never walked past the
            // final valid tap.
            const int16_t *p = src + (v.read0 + v.dir * v.pos) * kCh;
            if constexpr (kPair) {
                strata_sample_read_pair(dst + i, right + i, k, p, stride, istride, &v.frac, fstep,
                                        &v.pos, istep);
            } else if constexpr (kCh == 2) {
                strata_sample_read_stereo(dst + i, k, p, stride, istride, &v.frac, fstep, &v.pos,
                                          istep);
            } else {
                strata_sample_read_mono(dst + i, k, p, stride, istride, &v.frac, fstep, &v.pos,
                                        istep);
            }
            i += k;
        }

        // Advance past the sample just emitted, then wrap or stop. Shift and mask, never a
        // divide; the wrap subtracts because a step is at most 32 frames and a window at least 4.
        v.frac += fstep;
        v.pos += istep + int32_t(v.frac >> kFracBits);
        v.frac &= kFracMask;
        if (v.pos >= v.len) {
            if (v.loop) {
                while (v.pos >= v.len) v.pos -= v.len;
            } else {
                v.playing = false;
            }
        }
    }
    for (int j = i; j < n; j++) {        // the window ended inside this slice
        dst[j] = 0.0f;
        if constexpr (kPair) right[j] = 0.0f;
    }
}

// The declick (Edges, at the top): over dst[0..n), which generate() has just filled from window
// position (pos, frac). Nothing unless the block holds a fade: a start still fading in, or the
// window's end within reach. Then the block is walked run by run -- the samples up to the end or a
// loop's wrap, over which the position moves in a straight line -- and each run that holds a
// fade takes one pass of a cl6x loop.
template <int kCh, bool kPair>
void Sampler::declick(Voice &v, int32_t pos, uint32_t frac, int32_t istep, uint32_t fstep,
                      float step, float inv_step, float *dst, float *right, int n) {
    if (v.fade_in == 0 && v.edge == kEdgeNone) return;
    // A fade's length in source frames: kEndFade output samples, at most a quarter of a loop.
    float fade_src = v.edge == kEdgeXfade ? v.xfade : float(kEndFade) * step;
    if (v.edge == kEdgeFade && v.loop && fade_src > 0.25f * float(v.len)) fade_src = 0.25f * float(v.len);
    const bool near_end = v.edge != kEdgeNone &&
                          float(v.len - pos) <= float(n) * step + fade_src + 1.0f;
    if (v.fade_in == 0 && !near_end) return;
    const float inv_fade = reciprocal(fade_src);
    const int stride = v.dir * kCh;
    const int istride = int(istep) * stride;

    int i = 0;
    while (i < n) {
        // The run: how many samples read a position inside the window from here. The estimate
        // made exact with run_end, as generate() makes its own.
        const int room = n - i;
        const float left = to_end(v.len, pos, frac);
        int m = int(left * inv_step) + 1;
        m = m < 1 ? 1 : (m > room ? room : m);
        while (m > 1 && run_end(pos, frac, istep, fstep, m) >= v.len) m--;
        while (m < room && run_end(pos, frac, istep, fstep, m + 1) < v.len) m++;
        const float last_left = left - float(m - 1) * step;   // the run's last sample's

        // A start fading in and an end fading out, one gain ramp.
        const bool fades_out = v.edge == kEdgeFade && last_left < fade_src;
        if (v.fade_in > 0 || fades_out) {
            const float in0 = v.fade_in > 0 ? float(kStartFade - v.fade_in) * kInvStartFade : 1.0f;
            const float in_step = v.fade_in > 0 ? kInvStartFade : 0.0f;
            const float end0 = fades_out ? left * inv_fade : 2.0f;
            const float end_step = fades_out ? step * inv_fade : 0.0f;
            strata_sample_edge_gain(dst + i, m, in0, in_step, end0, end_step);
            if constexpr (kPair) strata_sample_edge_gain(right + i, m, in0, in_step, end0, end_step);
            v.fade_in = v.fade_in > m ? v.fade_in - m : 0;
        }

        // A loop's last frames crossfaded into the ones before its start: from the run's first
        // sample within xfade of the end, read again at the same fraction a window earlier.
        if (v.edge == kEdgeXfade && last_left < v.xfade) {
            const float early = (left - v.xfade) * inv_step;
            int j = early > 1.0f ? int(early) - 1 : 0;
            if (j > m - 1) j = m - 1;
            int32_t pj = pos;
            uint32_t fj = frac;
            walk(pj, fj, istep, fstep, j);
            while (j < m - 1 && to_end(v.len, pj, fj) >= v.xfade) {
                walk(pj, fj, istep, fstep, 1);
                j++;
            }
            // Every tap is inside the file: start() asked for xfade + 3 frames before the start,
            // and from here to the run's end the read is less than xfade + 1 frames before it
            // and at most a frame past it.
            const int k = m - j;
            const int16_t *p = data_ + (v.read0 + v.dir * (pj - v.len)) * kCh;
            const float w0 = 1.0f - to_end(v.len, pj, fj) * v.inv_xfade;
            int32_t at = pj;
            if constexpr (kPair) {
                strata_sample_read_pair(pre_, pre_right_, k, p, stride, istride, &fj, fstep, &at,
                                        istep);
                strata_sample_xfade(right + i + j, pre_right_, k, w0, step * v.inv_xfade);
            } else if constexpr (kCh == 2) {
                strata_sample_read_stereo(pre_, k, p, stride, istride, &fj, fstep, &at, istep);
            } else {
                strata_sample_read_mono(pre_, k, p, stride, istride, &fj, fstep, &at, istep);
            }
            strata_sample_xfade(dst + i + j, pre_, k, w0, step * v.inv_xfade);
        }

        walk(pos, frac, istep, fstep, m);
        i += m;
        if (pos >= v.len) {
            if (!v.loop) break;               // generate() zeroed the rest
            while (pos >= v.len) pos -= v.len;
            // A faded loop starts again from inside its file: it fades in again.
            if (v.edge == kEdgeFade && v.cut_start) v.fade_in = kStartFade;
        }
    }
}

// --- the stream voice -------------------------------------------------------
//
// One voice, a per-sample tap fetch with a branch: the head, the fifo, or silence when the card
// is late. Not the interior fast path generate() has, and it does not need one: there is one
// such voice per streamed track, against generate()'s four, and the taps are a handful of
// compares on data already in L1D. Not bit-exact with a whole-loaded file either, and it need
// not be: a file is streamed only when it cannot be loaded whole.

void Sampler::restart_stream() {
    // Back to frame 0: the head plays from RAM while the engine has the stream reopened at the
    // head's end, and whatever the fifo held from the last pass is stale.
    fifo_->reset(channels_, uint32_t(frames_));
    restarts_++;
}

template <int kCh>
float Sampler::stream_tap(int32_t frame) {
    const int32_t last = int32_t(stream_total_) - 1;
    const int32_t f = clampi(frame, 0, last);
    if (f < frames_) return tap<kCh>(data_ + f * kCh);
    if (fifo_->has(uint32_t(f))) return tap<kCh>(fifo_->frame(uint32_t(f)));
    late_++;
    return 0.0f;
}

template <int kCh>
void Sampler::generate_stream(Voice &v, int32_t istep, uint32_t fstep, float *dst, int n) {
    int i = 0;
    while (i < n && v.playing) {
        const float t = float(int32_t(v.frac)) * kInvFracScale;
        const int32_t p = v.pos;
        dst[i++] = hermite4(stream_tap<kCh>(p - 1), stream_tap<kCh>(p), stream_tap<kCh>(p + 1),
                            stream_tap<kCh>(p + 2), t);
        v.frac += fstep;
        v.pos += istep + int32_t(v.frac >> kFracBits);
        v.frac &= kFracMask;
        if (v.pos >= v.len) {
            if (v.loop) {
                while (v.pos >= v.len) v.pos -= v.len;
                // A loop shorter than the head never leaves RAM: nothing to reopen.
                if (v.len > frames_) restart_stream();
            } else {
                v.playing = false;
            }
        }
    }
    while (i < n) dst[i++] = 0.0f;
    // Everything before the next sample's first tap is done with, including frames that have
    // not arrived yet: they will be thrown away when they do (core/streamfifo.hpp).
    if (v.pos > 1) fifo_->drop_before(uint32_t(v.pos - 1));
}

}  // namespace strata
