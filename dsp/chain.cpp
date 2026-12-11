// The per-track insert chain. dsp/chain.hpp has the signal order and the parameter map.
//
// --- what is expected to dominate, per stage -------------------------------------------------
//
// Eight of these run every block, so this file is written for cycles first. The figures below
// are what the central measurement (docs/archive/BUDGET_MILESTONES.md and PLAN_MILESTONES.md, M0.5) should be compared against;
// they are per track, per 64-frame block, counting multiplies and adds in the hot loops only.
//
//   stage    expected to dominate                                flops/sample  neutral cost
//   drive    enaga_soft_clip: a clamp and a cubic. One select      ~7           0 (DRV = 0)
//            picks the positive or negative gain, so there is
//            no branch. The cubic is the whole cost.
//   filter   Svf::process, a cl6x block function: 2 one-pole      ~9 (12 dB)    0 (MOD = OFF)
//            integrators and the mix. THE LARGEST STAGE, and      ~12 (24 dB)
//            the reason 24 dB uses Svf::cascade: two poles for
//            about the price of one, so LP24 is NOT twice LP12.
//   lo-fi    the sample-and-hold select plus a round-trip         ~6           0 (LOF = 0,
//            through floor_int for the bit crush. Off by                       the default)
//            default and skipped outright, not computed and
//            thrown away. Expect this to be the first stage
//            cut if the measured tax is too high.
//   duck     one multiply-add against the mixer's shared duck      2           0 (depth = 0)
//            curve. Nothing per track is rendered: the envelope
//            is the mixer's, once per block for all eight.
//   pan +    enaga_ramp_stereo_add, one cl6x block function:       4           0 (level = 0,
//   level    the ramp, both gains and the add into the bus in                  whole chain
//            one pass. Pan and level are one multiply at                       returns)
//            control rate, not two stages.
//   sends    one enaga_mix each, mono. Stereo sends would cost     2 each      0 (amount = 0)
//            three times the bus traffic of the dry path; the
//            reverb sums to mono internally anyway and the
//            delay's ping-pong makes its own stereo.
//
// So the expectation is: the filter first (half the chain when it is on), drive second, lo-fi
// third, and everything after the filter close to free. A track at its neutral settings (no
// drive, MOD = OFF, no lo-fi, no duck, sends at 0) costs one pass over the block; a muted track
// costs one compare. The buffer and filter work is all in Enaga's C block functions, which cl6x
// compiles and pipelines - CLAUDE.md's *.ti.c rule bit only on the three hand-written loops
// here (drive, lo-fi, duck), and all three now live in dsp/chainloops.ti.c, which build_app.py
// sends to cl6x while this file goes through GCC (docs/archive/BUDGET_MILESTONES.md, M2, has the figures). The
// arithmetic moved unchanged, so a bypassed stage is still bit-identical.
//
// Duck::render's curve joined them (strata_duck_curve): a state machine run once a block for all
// eight tracks, but per sample in C++ it was about 2,700 cycles of every block the duck moved.
#include "chain.hpp"

#include "chainloops.h"
#include "project.hpp"
#include "filterloops.h"

namespace strata {
namespace ed = enaga::dsp;

namespace {

// Drive: enaga_soft_clip biased off zero by kDriveBias (chainloops.h), so the even harmonics
// grow with the level, scaled so the negative side tops out at -1, and with the gain that keeps
// a quiet signal's level where the old clip had it (0.85 of the drive, the average of its two
// halves' gains: 1 and 0.7).
constexpr float kDriveBias = 0.2f;
constexpr float kDriveSlope = 0.85f;
constexpr float kDriveOctaves = 4.0f;       // +24 dB at DRV = 127
// SAT, the drive on a synth track (D8, slot 6), gives most of its gain back after the clip: a
// synth reaches the chain about 25 dB under full scale, so the drive is mostly gain, and SAT
// without this made a stab 20 dB louder at the top. With the fader's gain at 2^(-0.85 x octaves)
// it plays within about a dB of SAT 0 from 64 up on six presets (VA MONO, VA POLY, WAVE POLY; the
// signature-sounds probes, 2026-12-06) and a little louder below, where the clip barely bends.
// The other machines' DRV keeps its gain, as it always had.
constexpr float kSatMakeup = 0.85f;
// The DC blocker after it (chainloops.h): a corner of 8 Hz, 1 - 2 pi 8 / 48,000. Low enough to
// leave a kick's 40-50 Hz alone (-0.1 dB, a few degrees), high enough that a held note's offset
// is gone in a few tens of milliseconds. The rate is the platform's, fixed.
constexpr float kDcPole = 0.998953f;

// Cutoff: 20 Hz to 18 kHz. log2(18000 / 20) = 9.8138.
constexpr float kCutoffLowHz = 20.0f;
constexpr float kCutoffOctaves = 9.8138f;

constexpr float kResonanceMax12 = 0.95f;
constexpr float kResonanceMax24 = 0.85f;    // it compounds through the cascade

// TON's resonance: a touch, no more, for a tone control. Its curves are core/project.hpp's, the
// same constants kit_tone_from_insert inverts.
constexpr float kToneResonance = 0.1f;

// Lo-fi: 2^15 quantisation steps (transparent) down to 2^2 (four), and the sample rate down to
// a thirty-second of itself.
constexpr float kLofiBitsTop = 15.0f;
constexpr float kLofiBitsSpan = 13.0f;
constexpr float kLofiRateOctaves = 5.0f;
// The bit crush rounds through an int, so the sample it holds is bounded first: a machine
// handing over something wild would otherwise make the conversion undefined. Two selects, no
// branch, and only on a stage that is off by default anyway.
constexpr float kLofiCeiling = 8.0f;

// Mapping of the MOD knob onto FilterMode: seven equal zones, OFF first.
FilterMode mode_from(uint8_t value) {
    const int zones = int(FilterMode::count);                 // 7
    int zone = (int(value) * zones) / 128;
    zone = zone < 0 ? 0 : (zone >= zones ? zones - 1 : zone);
    return FilterMode(zone);
}

ed::Svf::Output output_of(FilterMode mode) {
    switch (mode) {
        case FilterMode::bp12:
        case FilterMode::bp24: return ed::Svf::band_pass;
        case FilterMode::hp12:
        case FilterMode::hp24: return ed::Svf::high_pass;
        default: return ed::Svf::low_pass;
    }
}

bool is_24_db(FilterMode mode) {
    return mode == FilterMode::lp24 || mode == FilterMode::bp24 || mode == FilterMode::hp24;
}

}  // namespace

// --- the duck -------------------------------------------------------------------------------

void Duck::init(float sample_rate) {
    rate_ = sample_rate;
    reset();
    set(0.004f, 0.050f, 0.140f);
}

void Duck::set(float attack_s, float hold_s, float release_s) {
    // One reciprocal each, at control rate: the render loop only adds.
    attack_step_ = ed::reciprocal(ed::clamp(attack_s, 0.0005f, 1.0f) * rate_);
    release_step_ = ed::reciprocal(ed::clamp(release_s, 0.0005f, 4.0f) * rate_);
    hold_samples_ = int(ed::clamp(hold_s, 0.0f, 2.0f) * rate_);
}

void Duck::trigger(uint32_t frame) {
    if (pending_ == kNoTrigger) pending_ = frame;
}

void Duck::reset() {
    amount_ = 0.0f;
    held_ = 0;
    stage_ = Stage::idle;
    pending_ = kNoTrigger;
}

bool Duck::render(float *out, int frames) {
    if (stage_ == Stage::idle && pending_ == kNoTrigger) return false;   // idle costs nothing

    // A trigger aimed past the end of this block is CARRIED, not consumed.
    //
    // It used to be cleared unconditionally, and the retrigger's frame test then never fired: the
    // trigger was lost for good rather than deferred. Reachable, and measured: the only caller
    // hands this `StepEvent::frame`, and a ratcheted step's later hits sit thousands of frames
    // into the step -- so a kick roll on the duck-source track pumped once and then not at all.
    //
    // app/engine.cpp now defers those events itself, so in this app the frame always lands
    // inside the block. This is the belt as well as the braces: dsp/chain.hpp's contract states
    // no precondition, so the code should not have one, and a silently dropped trigger is the
    // worst way for a caller to find out.
    uint32_t at = kNoTrigger;
    if (pending_ != kNoTrigger) {
        if (pending_ < uint32_t(frames)) {
            at = pending_;
            pending_ = kNoTrigger;
        } else {
            pending_ -= uint32_t(frames);        // next block, at the frame it asked for
        }
    }
    // The curve itself, sample-accurate from the retrigger's frame: chainloops.ti.c, which cl6x
    // pipelines. The stages are the enum's values, in its order (idle, attack, hold, release).
    static_assert(int(Stage::idle) == 0 && int(Stage::attack) == 1 && int(Stage::hold) == 2 &&
                      int(Stage::release) == 3,
                  "strata_duck_curve numbers the stages as Duck::Stage does");
    int stage = int(stage_);
    int held = held_;
    strata_duck_curve(out, frames, at == kNoTrigger ? -1 : int(at), attack_step_, release_step_,
                      hold_samples_, &stage, &held, &amount_);
    stage_ = Stage(stage);
    held_ = held;
    return true;
}

// --- the chain ------------------------------------------------------------------------------

void InsertChain::init(float sample_rate) {
    rate_ = sample_rate;
    reset();
}

void InsertChain::allocate_width() {
    width_delay_ = int(kWidthDelayMs * 0.001f * rate_ + 0.5f);
    // A block of reads ahead of the writes (DelayLine::read) and the delay itself.
    width_line_.allocate(uint32_t(width_delay_ + kChainFrames + 1));
    width_split_ = ed::SvfCoefficients::make(kWidthSplitHz, 0.0f, rate_);
    width_allocated_ = true;
}

void InsertChain::allocate_slap() {
    slap_line_.allocate(uint32_t(kSlapMaxSeconds * rate_) + uint32_t(kChainFrames) + 2u);
    // The longest echo the line can hold with a block of reads ahead of the writes.
    slap_max_frames_ = float(slap_line_.capacity()) - float(kChainFrames) - 2.0f;
    slap_allocated_ = true;
    // The pool's memory is not promised to be zero: cleared now, at init, in one go.
    slap_dirty_ = false;
    float *buffer = slap_line_.state_.buffer;
    for (uint32_t i = 0; i < slap_line_.capacity(); i++) buffer[i] = 0.0f;
    slap_fresh_ = int(slap_line_.capacity());
}

void InsertChain::forget_slap() {
    // A tail that is over, or a SLAP turned off: from here on the line reads as silence up to
    // where it is written again, so the next echo starts from silence.
    if (slap_dirty_ && (!slap_on() || slap_tail_ <= 0)) {
        slap_dirty_ = false;
        slap_fresh_ = 0;
        slap_bp_.reset();
    }
}

void InsertChain::reset() {
    clear_state();
    width_gain_ = 0.0f;
    gain_l_ = 0.0f;
    gain_r_ = 0.0f;
}

void InsertChain::clear_state() {
    svf_a_.reset();
    svf_b_.reset();
    lofi_phase_ = 0xFFFFFFFFu;     // so the first sample of a block is taken, not a stale hold
    lofi_hold_ = 0.0f;
    dc_[0] = 0.0f;
    dc_[1] = 0.0f;
    svf_r_a_.reset();
    svf_r_b_.reset();
    lofi_hold_r_ = 0.0f;
    dc_r_[0] = 0.0f;
    dc_r_[1] = 0.0f;
    clear_width();
}

void InsertChain::clear_width() {
    width_hp_.reset();
    width_dirty_ = false;
    if (!width_allocated_) return;
    // Silence in the line: a width turned up (or a track that starts again) adds nothing it
    // heard before. Control rate, a few hundred floats.
    for (int i = 0; i <= width_delay_ + kChainFrames; i++) width_line_.write(0.0f);
}

const char *InsertChain::param_name(int index) {
    switch (index) {
        case 4:  return "DRV";
        case 5:  return "CUT";
        case 6:  return "RES";
        case 7:  return "MOD";
        case 12: return "LOF";
        case 13: return "PAN";
        case 14: return "SNA";
        case 15: return "SNB";
        default: return "---";
    }
}

size_t InsertChain::idle_bytes() const {
    const char *base = reinterpret_cast<const char *>(this);
    const char *ends[] = {reinterpret_cast<const char *>(&width_dirty_ + 1),
                          reinterpret_cast<const char *>(&slap_dirty_ + 1),
                          reinterpret_cast<const char *>(&slap_tail_ + 1),
                          reinterpret_cast<const char *>(&slap_target_ + 1),
                          reinterpret_cast<const char *>(&slap_gain_ + 1),
                          reinterpret_cast<const char *>(&width_target_ + 1),
                          reinterpret_cast<const char *>(&width_gain_ + 1)};
    size_t end = 0;
    for (const char *at : ends) end = size_t(at - base) > end ? size_t(at - base) : end;
    return end;
}

bool InsertChain::silent() const {
    return target_l_ == 0.0f && target_r_ == 0.0f && gain_l_ == 0.0f && gain_r_ == 0.0f &&
           send_a_gain_ == 0.0f && send_b_gain_ == 0.0f && send_c_gain_ == 0.0f;
}

void InsertChain::prepare(const TrackParams &params, const ChainMix &mix, bool tone, bool block_dc) {
    const int fltr = page_first(Page::fltr);
    const int fx = page_first(Page::fx);

    // --- drive: 0 is a true bypass, not unity gain through the clip -------------------------
    // On a track with a voice filter (D8) it is SAT, slot 6, after the voice's own filter: the
    // bite a stab or a lead gets from a distortion after its filter, which the voice's DRV,
    // before the filter, cannot give. Slot 4 there is FDE, the machine's.
    const uint8_t drive = params.get(fltr + (tone ? 2 : 0));
    const bool was_on = drive_on_;
    drive_on_ = drive != 0;
    // Back on after a bypass (a DRV lock of 0 on one step and not the next): the DC blocker's
    // state is from wherever the drive last ran, and carried over it would subtract that old
    // sample from this block's first -- a click. It starts from rest, as a drive from cold does.
    if (drive_on_ && !was_on) {
        dc_[0] = 0.0f;
        dc_[1] = 0.0f;
        dc_r_[0] = 0.0f;
        dc_r_[1] = 0.0f;
    }
    // A synth track with SAT at 0 still runs the drive's DC blocker (engine review, 2026-12-09):
    // the voice's own DRV and VA MONO's saturating filter tilt an asymmetric wave off zero (-25 to
    // -33 dB of its level on a square), which nothing took out, so it ate headroom and thumped
    // at the envelope's ends. On every other machine the chain gets what the machine makes, with
    // no clip of its own ahead of it (prepare's block_dc). From rest when it comes on, as the
    // drive does.
    const bool was_blocking = dc_block_;
    dc_block_ = block_dc && !drive_on_;
    if (dc_block_ && !was_blocking) {
        dc_[0] = 0.0f;
        dc_[1] = 0.0f;
        dc_r_[0] = 0.0f;
        dc_r_[1] = 0.0f;
    }
    sat_makeup_ = 1.0f;
    if (drive_on_) {
        const float amount = ed::exp2(float(drive) * (1.0f / 127.0f) * kDriveOctaves);
        // soft_clip(b) and its slope there, b well inside the curve's cubic part.
        drive_offset_ = kDriveBias - (4.0f / 27.0f) * kDriveBias * kDriveBias * kDriveBias;
        drive_scale_ = ed::reciprocal(1.0f + drive_offset_);
        const float slope = 1.0f - (4.0f / 9.0f) * kDriveBias * kDriveBias;
        drive_gain_ = kDriveSlope * amount * ed::reciprocal(drive_scale_ * slope);
        if (tone) sat_makeup_ = ed::exp2(-kSatMakeup * float(drive) * (1.0f / 127.0f) * kDriveOctaves);
    }

    // --- filter ------------------------------------------------------------------------------
    if (tone) {
        // TON (D8): one knob, flat in the middle, and flat costs nothing.
        const int t = int(params.get(fltr + 1));
        mode_ = t < 64 ? FilterMode::lp12 : (t > 64 ? FilterMode::hp12 : FilterMode::off);
        if (mode_ != FilterMode::off) {
            filter_24_ = false;
            svf_output_ = output_of(mode_);
            cutoff_hz_ = t < 64 ? kToneLpTopHz * ed::exp2(-kToneLpOctaves * float(64 - t) * (1.0f / 64.0f))
                                : kToneHpLowHz * ed::exp2(kToneHpOctaves * float(t - 64) * (1.0f / 63.0f));
            coefficients_ = ed::SvfCoefficients::make(cutoff_hz_, kToneResonance, rate_);
        }
    } else {
        mode_ = mode_from(params.get(fltr + 3));
    }
    if (!tone && mode_ != FilterMode::off) {
        filter_24_ = is_24_db(mode_);
        svf_output_ = output_of(mode_);
        cutoff_hz_ = kCutoffLowHz * ed::exp2(params.unit(fltr + 1) * kCutoffOctaves);
        const float resonance =
            params.unit(fltr + 2) * (filter_24_ ? kResonanceMax24 : kResonanceMax12);
        coefficients_ = ed::SvfCoefficients::make(cutoff_hz_, resonance, rate_);
    }

    // --- lo-fi: off by default, and off means skipped ---------------------------------------
    const uint8_t lofi = params.get(fx + 0);
    lofi_on_ = lofi != 0;
    if (lofi_on_) {
        const float amount = float(lofi) * (1.0f / 127.0f);
        lofi_levels_ = ed::exp2(kLofiBitsTop - kLofiBitsSpan * amount);
        lofi_step_ = ed::reciprocal(lofi_levels_);
        // A 32-bit phase whose wrap says "take a new sample": no division, no compare against a
        // float period, and the ratio can sit anywhere between 1 and 1/32 of the sample rate.
        const float ratio = ed::clamp(ed::exp2(-kLofiRateOctaves * amount), 0.0f, 0.999f);
        lofi_increment_ = uint32_t(ratio * 4294967296.0f);
    }

    // --- duck --------------------------------------------------------------------------------
    duck_depth_ = ed::clamp(mix.duck, 0.0f, 1.0f);

    // --- pan, level and the sends ------------------------------------------------------------
    // PAN is bipolar around 64, so that 64 is exactly centre and 0 and 127 are exactly hard
    // left and hard right; the law is constant power, snapped at the ends so that a hard pan
    // puts a bit-exact signal in one channel and a true zero in the other.
    const int pan_value = int(params.get(fx + 1));
    const float pan = pan_value <= 64 ? float(pan_value - 64) * (1.0f / 64.0f)
                                      : float(pan_value - 64) * (1.0f / 63.0f);
    float pan_l, pan_r;
    if (pan <= -1.0f) {
        pan_l = 1.0f;
        pan_r = 0.0f;
    } else if (pan >= 1.0f) {
        pan_l = 0.0f;
        pan_r = 1.0f;
    } else {
        const float turns = 0.125f * (pan + 1.0f);     // 0 to a quarter turn
        pan_l = ed::cos_turns(turns);
        pan_r = ed::sin_turns(turns);
    }

    // SAT's makeup rides on the fader (kSatMakeup), so the sends, post-fader, follow it too.
    const float level = ed::clamp(mix.level, 0.0f, 4.0f) * sat_makeup_;
    target_l_ = pan_l * level;                 // pan and level are one multiply, at control rate
    target_r_ = pan_r * level;
    send_a_gain_ = level * params.unit(fx + 2);   // post-fader: the fader is in the send gain
    send_b_gain_ = level * params.unit(fx + 3);
    send_c_gain_ = level * ed::clamp(mix.chorus, 0.0f, 1.0f);   // a kit setting, not a parameter

    // --- width: a mono track's highs, spread (process) ---------------------------------------
    const float width = width_allocated_ ? ed::clamp(mix.width, 0.0f, 1.0f) * kWidthSideMax : 0.0f;
    // From off: the line and the split start from silence, not from whenever it last ran.
    if (width > 0.0f && !width_on()) clear_width();
    width_target_ = width;

    // --- SLAP ---------------------------------------------------------------------------------
    const float slap = slap_allocated_ ? ed::clamp(mix.slap, 0.0f, 1.0f) : 0.0f;
    if (slap > 0.0f) {
        // Whole frames: once the glide has arrived, the line is read without interpolating.
        slap_delay_target_ =
            float(ed::floor_int(ed::clamp(mix.slap_frames, float(kChainFrames), slap_max_frames_) + 0.5f));
        slap_feedback_ = ed::clamp(mix.slap_feedback, 0.0f, kSlapFeedbackMax);
        // Q 1: the band's peak is unity, so feedback below 1 always dies away.
        slap_band_ = ed::SvfCoefficients::from_g(
            ed::tan_pi(ed::clamp(mix.slap_tone_hz, 40.0f, 0.45f * rate_) * ed::reciprocal(rate_)),
            1.0f);
        // How long the echoes ring once the track stops: to -60 dB, one pass a delay time.
        const float passes =
            slap_feedback_ < 0.001f
                ? 1.0f
                : ed::clamp(-9.966f * ed::reciprocal(ed::log2(slap_feedback_)), 1.0f, 64.0f);
        slap_tail_frames_ = int((passes + 1.0f) * slap_delay_target_);
        if (!slap_on()) {
            // From off: the line is let go if it was not yet (a quick re-toggle), and the time
            // starts where it is set rather than gliding in from the last one.
            if (slap_dirty_) {
                slap_dirty_ = false;
                slap_fresh_ = 0;
            }
            slap_delay_ = slap_delay_target_;
            slap_bp_.reset();
        }
    }
    slap_target_ = slap;
}

void InsertChain::process(float *mono, int frames, const ChainOut &out) {
    if (frames <= 0) return;
    pair_ = false;             // the next process_pair starts the right side from this state
    if (silent()) return;      // a muted track costs one compare, not a block

    // --- drive: an asymmetric soft clip ------------------------------------------------------
    if (drive_on_) {
        strata_chain_drive_bias(mono, frames, drive_gain_, kDriveBias, drive_scale_, drive_offset_,
                                kDcPole, dc_);
    } else if (dc_block_) {
        strata_chain_dc_block(mono, frames, kDcPole, dc_);
    }

    // --- filter: 24 dB is a cascade, two poles for about the price of one --------------------
    if (mode_ != FilterMode::off) {
        if (filter_24_) {
            strata_svf_cascade_inplace(&svf_a_.state_, &coefficients_, &svf_b_.state_,
                                       &coefficients_, svf_output_, mono, frames);
        } else {
            strata_svf_inplace(&svf_a_.state_, &coefficients_, svf_output_, mono, frames);
        }
    }

    // --- lo-fi: sample-and-hold, then the bit crush, in one pass -----------------------------
    if (lofi_on_) {
        // The phase wrap is the sample-and-hold's clock edge; lofi_step_ is 1 / lofi_levels_,
        // taken at control rate so the loop does not divide.
        strata_chain_lofi(mono, frames, lofi_increment_, lofi_levels_, lofi_step_, kLofiCeiling,
                          &lofi_phase_, &lofi_hold_);
    }

    // --- SLAP: the track's own echo, before the tap, so a bounce keeps it ------------------------
    if (slap_on()) {
        run_slap(mono, frames);
        slap_tail_ = slap_tail_frames_;
    } else {
        forget_slap();
    }

    // --- a bounce's tap: one copy, on one track, only while a take records it ------------------
    if (out.tap != nullptr) {
        // SAT's makeup (kSatMakeup), which the fader carries, applies to the bounce too; 1 elsewhere.
        for (int i = 0; i < frames; i++) out.tap[i] = mono[i] * sat_makeup_;
    }

    // --- duck: the mixer's one curve, this track's depth -------------------------------------
    if (duck_depth_ > 0.0f && out.duck != nullptr) {
        strata_chain_duck(mono, out.duck, frames, duck_depth_);
    }

    // --- pan, level and the add into the bus, in one block function --------------------------
    // The gains ramp across the block so that an edit or a parameter lock never clicks
    // (docs/SPEC.md, "Parameters"). One reciprocal per block, cached: nothing divides here.
    if (frames != ramp_frames_) {
        ramp_frames_ = frames;
        inv_frames_ = ed::reciprocal(float(frames));
    }
    const float step_l = (target_l_ - gain_l_) * inv_frames_;
    const float step_r = (target_r_ - gain_r_) * inv_frames_;
    if (width_on()) {
        // WIDTH: the highs, delayed, as a side added left and taken right; the side's gain ramps
        // with the pan's, so turning WID never clicks, and back at 0 the stage drops out.
        for (int i = 0; i < frames; i++) width_highs_[i] = mono[i];
        strata_svf_inplace(&width_hp_.state_, &width_split_, ed::Svf::high_pass, width_highs_, frames);
        width_line_.read(uint32_t(width_delay_), width_side_, frames);
        width_line_.write(width_highs_, frames);
        width_dirty_ = true;
        const float step_w = (width_target_ - width_gain_) * inv_frames_;
        strata_ramp_width_add(mono, width_side_, out.dry_l, out.dry_r, frames, &gain_l_, &gain_r_,
                              &width_gain_, step_l, step_r, step_w);
        width_gain_ = width_target_;
    } else {
        enaga_ramp_stereo_add(mono, out.dry_l, out.dry_r, frames, &gain_l_, &gain_r_, step_l, step_r);
    }
    gain_l_ = target_l_;   // snap, so a block with unchanged parameters ramps by exactly nothing
    gain_r_ = target_r_;

    // --- sends: mono, post-fader -------------------------------------------------------------
    // The send gain steps once per block rather than ramping: a step inside a delay or reverb
    // tail is inaudible, and this way a send costs one pass.
    if (send_a_gain_ > 0.0f && out.send_a != nullptr) {
        enaga_mix(out.send_a, mono, frames, send_a_gain_);
    }
    if (send_b_gain_ > 0.0f && out.send_b != nullptr) {
        enaga_mix(out.send_b, mono, frames, send_b_gain_);
    }
    if (send_c_gain_ > 0.0f && out.send_c != nullptr) {
        enaga_mix(out.send_c, mono, frames, send_c_gain_);
    }
}

void InsertChain::run_slap(float *mono, int frames) {
    if (frames != ramp_frames_) {
        ramp_frames_ = frames;
        inv_frames_ = ed::reciprocal(float(frames));
    }
    if (slap_delay_ == slap_delay_target_) {
        // Settled, which is nearly always: a plain block read at the whole delay.
        slap_line_.read(uint32_t(slap_delay_target_), slap_taps_, frames);
        // Every tap of the block is fresh once the frames written since the line was let go
        // pass the delay (strata_slap_fresh's test at the block's first frame): from there the
        // mask is skipped, not run on until the whole line is written through.
        if (slap_fresh_ <= int(slap_delay_target_)) {
            strata_slap_fresh(slap_taps_, nullptr, int(slap_delay_target_), slap_fresh_, frames);
        }
    } else {
        strata_slap_glide(slap_delays_, frames, &slap_delay_, slap_delay_target_, kSlapGlide);
        slap_line_.read_linear(slap_delays_, slap_taps_, frames);
        if (slap_fresh_ < int(slap_line_.capacity())) {
            strata_slap_fresh(slap_taps_, slap_delays_, 0, slap_fresh_, frames);
        }
        const float gap = slap_delay_ - slap_delay_target_;
        if (gap < 0.25f && gap > -0.25f) slap_delay_ = slap_delay_target_;   // arrived
    }
    strata_svf_inplace(&slap_bp_.state_, &slap_band_, ed::Svf::band_pass, slap_taps_, frames);
    const float step = (slap_target_ - slap_gain_) * inv_frames_;
    strata_slap_mix(mono, slap_taps_, frames, slap_feedback_, &slap_gain_, step);
    slap_gain_ = slap_target_;
    slap_line_.write(slap_taps_, frames);
    slap_dirty_ = true;
    const int cap = int(slap_line_.capacity());
    slap_fresh_ = slap_fresh_ < cap - frames ? slap_fresh_ + frames : cap;
}

void InsertChain::process_tail(float *silence, int frames, const ChainOut &out) {
    // The machine is idle: its block is silence, and the echoes run on through the rest of the
    // chain as if it played. Counted down here, started again by process().
    const int tail = slap_tail_ - frames;
    process(silence, frames, out);
    slap_tail_ = tail > 0 ? tail : 0;
}

void InsertChain::process_pair(float *left, float *right, int frames, const ChainOut &out) {
    if (frames <= 0) return;
    if (!pair_) {
        // From mono (or after a stretch of mono): the right side carries on from the left, as a
        // centred voice's two sides are the mono block it was (core/width.hpp), so turning WID
        // up from 0 under a ringing filter does not click.
        dc_r_[0] = dc_[0];
        dc_r_[1] = dc_[1];
        svf_r_a_ = svf_a_;
        svf_r_b_ = svf_b_;
        lofi_hold_r_ = lofi_hold_;
        pair_ = true;
    }
    if (silent()) return;

    if (drive_on_) {
        strata_chain_drive_bias(left, frames, drive_gain_, kDriveBias, drive_scale_, drive_offset_,
                                kDcPole, dc_);
        strata_chain_drive_bias(right, frames, drive_gain_, kDriveBias, drive_scale_,
                                drive_offset_, kDcPole, dc_r_);
    } else if (dc_block_) {
        strata_chain_dc_block(left, frames, kDcPole, dc_);
        strata_chain_dc_block(right, frames, kDcPole, dc_r_);
    }
    if (mode_ != FilterMode::off) {
        // Both sides in one loop: two independent recurrences side by side, which is what
        // fills this core's units (filterloops.h). Bit-identical to one side and then the other.
        if (filter_24_) {
            strata_svf_cascade_stereo_inplace(&svf_a_.state_, &svf_b_.state_, &svf_r_a_.state_,
                                              &svf_r_b_.state_, &coefficients_, &coefficients_,
                                              svf_output_, left, right, frames);
        } else {
            strata_svf_pair_inplace(&svf_a_.state_, &coefficients_, left, &svf_r_a_.state_,
                                    &coefficients_, right, svf_output_, frames);
        }
    }
    if (lofi_on_) {
        // One clock for both sides, so they hold on the same samples: the right runs from where
        // the left started.
        uint32_t phase_r = lofi_phase_;
        strata_chain_lofi(left, frames, lofi_increment_, lofi_levels_, lofi_step_, kLofiCeiling,
                          &lofi_phase_, &lofi_hold_);
        strata_chain_lofi(right, frames, lofi_increment_, lofi_levels_, lofi_step_, kLofiCeiling,
                          &phase_r, &lofi_hold_r_);
    }
    // SLAP on a stereo track: the pair's middle into the one line, its echo onto both sides.
    if (slap_on()) {
        for (int i = 0; i < frames; i++) {
            width_highs_[i] = 0.5f * (left[i] + right[i]);
            width_side_[i] = width_highs_[i];
        }
        run_slap(width_highs_, frames);
        slap_tail_ = slap_tail_frames_;
        for (int i = 0; i < frames; i++) {
            const float echo = width_highs_[i] - width_side_[i];
            left[i] += echo;
            right[i] += echo;
        }
    } else {
        forget_slap();
    }
    // A bounce's tap: the pair's middle before the duck, as process() takes it.
    if (out.tap != nullptr) {
        for (int i = 0; i < frames; i++) out.tap[i] = 0.5f * (left[i] + right[i]) * sat_makeup_;
    }
    if (duck_depth_ > 0.0f && out.duck != nullptr) {
        strata_chain_duck(left, out.duck, frames, duck_depth_);
        strata_chain_duck(right, out.duck, frames, duck_depth_);
    }

    // PAN as a balance: the left side at the left gain, the right at the right. In the middle
    // both are 0.707, as a mono track's.
    if (frames != ramp_frames_) {
        ramp_frames_ = frames;
        inv_frames_ = ed::reciprocal(float(frames));
    }
    const float step_l = (target_l_ - gain_l_) * inv_frames_;
    const float step_r = (target_r_ - gain_r_) * inv_frames_;
    strata_ramp_pair_add(left, right, out.dry_l, out.dry_r, frames, &gain_l_, &gain_r_, step_l,
                         step_r);
    gain_l_ = target_l_;
    gain_r_ = target_r_;

    // The middle, for the sends: they are mono, as every track's are.
    strata_pair_mid(left, right, frames);
    if (send_a_gain_ > 0.0f && out.send_a != nullptr) enaga_mix(out.send_a, left, frames, send_a_gain_);
    if (send_b_gain_ > 0.0f && out.send_b != nullptr) enaga_mix(out.send_b, left, frames, send_b_gain_);
    if (send_c_gain_ > 0.0f && out.send_c != nullptr) enaga_mix(out.send_c, left, frames, send_c_gain_);
}

}  // namespace strata
