// The per-track insert chain: one machine's MONO block in, a stereo contribution to the mix bus
// and three mono send amounts out (send C, the chorus, since 2026-11-27).
//
// Fixed order (docs/SPEC.md, "Sound architecture"):
//
//     drive -> multimode filter -> lo-fi -> sidechain duck -> pan -> level
//
// SPEC also lists an amplitude envelope between lo-fi and the duck. The machines own their
// amplitude envelopes (dsp/track.hpp: the AMP page is theirs), and an envelope, the duck, pan
// and level are all gains, which commute, so nothing audible moves by leaving it out here.
// There is deliberately no second envelope in this file.
//
// Parameters. dsp/track.hpp is the contract: the chain reads FLTR and FX, the machine reads SRC
// and AMP, and neither needs the other's.
//
//     FLTR  4 DRV  drive       0 bypasses; else +0 to +24 dB into an asymmetric soft clip
//           (on a VA or WAVE track, FLTR is the machine's and this chain reads TON, slot 5, alone:
//           see prepare)
//           5 CUT  cutoff      20 Hz to 18 kHz, exponential
//           6 RES  resonance   0 to 0.95 (0.85 in the 24 dB modes, where it compounds)
//           7 MOD  mode        OFF | LP12 | LP24 | BP12 | BP24 | HP12 | HP24
//     FX   12 LOF  lo-fi       0 is OFF and genuinely skipped; else bits 16->3, rate 1 -> 1/32
//          13 PAN  pan         0 hard left, 64 centre, 127 hard right
//          14 SNA  send A      delay, post-fader
//          15 SNB  send B      reverb, post-fader
//
// Drive sits on the FLTR page rather than the FX page track.hpp's comment suggests, so that the
// four knobs of one page are the whole filter section in signal order (drive, cutoff, resonance,
// mode) and both sends get a lockable parameter of their own. Nothing else reads these slots.
//
// Level and sidechain depth are NOT kit parameters. The machine's AMP page owns its own level
// (track.hpp), and docs/SPEC.md puts the sidechain duck in the mixer, not the track. Both reach
// the chain in ChainMix, which the mixer fills from the performance mixer each block.
#pragma once

#include <cstddef>
#include <cstdint>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "track.hpp"

namespace strata {

// --- the shared sidechain duck -------------------------------------------------------------
//
// Trigger-based, not an envelope follower: an attack / hold / release envelope fired by an
// explicit call, which is both tighter and far cheaper than detecting a kick in the audio.
// There is ONE of these for the whole mixer, rendered once per block, and each chain applies it
// with its own depth; eight tracks therefore cost eight multiply-adds a sample, not eight
// envelopes. Which track fires it is the app's business, not this file's.
class Duck {
public:
    // Control rate. attack/hold/release in seconds; the segments are linear.
    void init(float sample_rate);
    void set(float attack_s, float hold_s, float release_s);

    // Fire the duck, at a frame of the block for sample accuracy. At most one trigger per block
    // is remembered: at 1.33 ms a second one inside the same block is not a musical event.
    void trigger(uint32_t frame = 0);

    // This block's duck amount: 0 open, 1 fully ducked. Returns false and leaves `out` alone
    // when the duck is idle and nothing is pending, so an idle duck costs nothing at all.
    bool render(float *out, int frames);

    bool active() const { return stage_ != Stage::idle || pending_ != kNoTrigger; }
    float amount() const { return amount_; }
    void reset();

private:
    enum class Stage : uint8_t { idle, attack, hold, release };
    static constexpr uint32_t kNoTrigger = 0xFFFFFFFFu;

    float rate_ = 48000.0f;
    float attack_step_ = 1.0f, release_step_ = 1.0f;
    int hold_samples_ = 0;
    float amount_ = 0.0f;
    int held_ = 0;
    Stage stage_ = Stage::idle;
    uint32_t pending_ = kNoTrigger;
};

// --- what the mixer owns, per track ---------------------------------------------------------

// Gains the mixer sets, not the kit: the track fader and the sidechain depth.
struct ChainMix {
    float level = 1.0f;   // 0 silences the track (and its sends: the sends are post-fader)
    float duck = 0.0f;    // 0 bypasses the duck for this track, 1 ducks it fully
    float chorus = 0.0f;  // send C, the chorus: 0 none, 1 all (KitTrack::chorus), post-fader
    // WID on a MONO track (KitTrack::width, 2026-11-29): 0 off, 1 the widest. Only the highs
    // widen (InsertChain::process), and L + R is the track as it was. A POLY track's WID is its
    // voices' (core/width.hpp), so the engine leaves this 0 there.
    float width = 0.0f;
    // SLAP, the track's own echo (KitTrack::slap*): the level 0 off ... 1, the echo time in
    // frames (the engine turns the division into frames at the tempo), the feedback 0 ... 0.9
    // and the band-pass every echo goes through, in Hz.
    float slap = 0.0f;
    float slap_frames = 0.0f;
    float slap_feedback = 0.0f;
    float slap_tone_hz = 1000.0f;
};

// Where one chain adds its block. The mixer clears these, hands the same set to all eight
// chains, and processes them afterwards.
struct ChainOut {
    float *dry_l = nullptr;      // the stereo mix bus
    float *dry_r = nullptr;
    float *send_a = nullptr;     // send A, mono (delay)
    float *send_b = nullptr;     // send B, mono (reverb)
    float *send_c = nullptr;     // send C, mono (chorus)
    const float *duck = nullptr; // this block's duck amount, or nullptr while the duck is idle
    // A bounce's tap (RESAMPLE from a track): the track after drive, filter and lo-fi, before the
    // duck, the fader, the pan and the sends -- the track's own sound, which a sample of it should
    // be. Not ducked, because the duck's source keeps playing and would duck it a second time.
    // nullptr on every track but the one a take records.
    float *tap = nullptr;
};

enum class FilterMode : uint8_t { off = 0, lp12, lp24, bp12, bp24, hp12, hp24, count };

class InsertChain {
public:
    // No allocation: init() only latches the sample rate.
    void init(float sample_rate);
    // App::init() ONLY (through Mixer::init): the width's short delay line, from the pool. A
    // chain never given one (the line input's) ignores ChainMix::width.
    void allocate_width();
    // And SLAP's line (kSlapMaxSeconds), the same way. 128 KiB a track.
    void allocate_slap();

    // Control rate, once per block, before process(). Every coefficient, gain and reciprocal
    // this chain needs is computed here; the hot loops below only multiply and add.
    //
    // `tone`: the track's machine has a filter of its own (the VAs and the WAVE pair, D8), so
    // the FLTR page is not this chain's. Then the drive is SAT, slot 6 (0 off), and the filter
    // is TON alone, slot 5: 64 skips it, below 64 a 12 dB low-pass from 18 kHz down to 250 Hz,
    // above it a 12 dB high-pass from 20 Hz up to 1.5 kHz (core/project.hpp has the curves).
    // Slots 4 and 7 are the machine's (FDE, and ACC on the monos).
    //
    // `block_dc`: the machine's voice can leave DC (a synth's own clips: the engine passes it with
    // `tone` on a track), so with the drive off its DC blocker still runs. Not on the line input,
    // which keeps its unity path.
    void prepare(const TrackParams &params, const ChainMix &mix, bool tone = false,
                 bool block_dc = false);

    // Runs the chain over the machine's mono block IN PLACE (the caller's buffer is scratch) and
    // adds the result into `out`. Call prepare() first.
    //
    // WIDTH (ChainMix::width), after the duck: the highs above kWidthSplitHz, delayed by
    // kWidthDelayMs, are a side signal added to the left and taken from the right, so
    //     L = pan_l (x + w s)    R = pan_r (x - w s)
    // which is wide above the split and exactly x in a mono sum (L + R at the middle). The sends
    // and a bounce's tap take x, the track as it was.
    void process(float *mono, int frames, const ChainOut &out);

    // The same over a STEREO track's pair (WID, core/width.hpp; a POLY machine's
    // render_add_stereo): drive, filter and lo-fi on each side with its own state, the duck on
    // both, PAN as a balance at the same constant-power gains, and the sends and a bounce's tap
    // from the pair's middle. Both buffers are consumed. A pair with the same block on both sides
    // gives what process() gives that block, to the rounding of the middle.
    void process_pair(float *left, float *right, int frames, const ChainOut &out);

    // Filter state, lo-fi hold and gain ramps back to zero. init()-time and kit changes.
    void reset();
    // Filter state and lo-fi hold only, leaving the gain ramps where they are: for a track whose
    // voices were just killed, so the next note neither inherits stored energy nor fades in.
    void clear_state();
    // The width stage's split and delay line back to silence (clear_state does this too).
    void clear_width();
    // A block in which the engine does not run this chain (the machine is idle or muted): what
    // the width's line still holds would otherwise sound under the next note's first 12 ms.
    // Clears it once, then costs a compare.
    void idle() {
        if (width_dirty_) clear_width();
        forget_slap();
    }

    // SLAP's echoes outlive the notes that made them. While tail() is true the engine keeps the
    // chain running on silence through process_tail(), which counts the tail down; process()
    // starts it again on every block the machine plays.
    bool tail() const { return slap_tail_ > 0 && slap_on(); }
    void process_tail(float *silence, int frames, const ChainOut &out);

    // The width stage's constants (process): where the highs start, the side's delay, and the
    // side's gain at full width (below 1, so neither channel can cancel to silence).
    static constexpr float kWidthSplitHz = 150.0f;
    static constexpr float kWidthDelayMs = 12.0f;
    static constexpr float kWidthSideMax = 0.8f;
    bool width_on() const { return width_target_ > 0.0f || width_gain_ > 0.0f; }

    // SLAP (process, after the lo-fi): each echo read off the line through a band-pass at the
    // tone, added to the block at the level, and fed back into the line with the block. The
    // time glides (kSlapGlide a frame) so a tempo or division change bends like tape instead of
    // clicking. The line holds kSlapMaxSeconds; a longer division at a slow tempo is clamped.
    static constexpr float kSlapMaxSeconds = 0.66f;
    static constexpr float kSlapGlide = 0.0005f;
    static constexpr float kSlapFeedbackMax = 0.9f;
    bool slap_on() const { return slap_target_ > 0.0f || slap_gain_ > 0.0f; }
    // What the two lines took from the pool, for tests/test_memory.cpp.
    uint32_t line_bytes() const {
        return uint32_t(sizeof(float)) * ((width_allocated_ ? width_line_.capacity() : 0u) +
                                          (slap_allocated_ ? slap_line_.capacity() : 0u));
    }
    float slap_delay() const { return slap_delay_; }
    // The frames written since SLAP's line was let go, and the line itself, for the tests: a
    // tail that ends leaves the line as it was (tests/test_chain.cpp).
    int slap_fresh() const { return slap_fresh_; }
    const float *slap_line() const { return slap_line_.state_.buffer; }
    uint32_t slap_line_frames() const { return slap_line_.capacity(); }

    // The three-letter encoder label for one of the 16 slots; "---" for the ones a machine owns.
    static const char *param_name(int index);

    // Introspection for the mixer, the UI and the tests.
    FilterMode mode() const { return mode_; }
    float cutoff_hz() const { return cutoff_hz_; }
    bool lofi_on() const { return lofi_on_; }
    float send_a_gain() const { return send_a_gain_; }
    float send_b_gain() const { return send_b_gain_; }
    float send_c_gain() const { return send_c_gain_; }
    // True when the chain would add nothing anywhere, so process() returns immediately.
    bool silent() const;
    // How far into the chain the fields an idle chain reads every block reach, in bytes
    // (tests/test_chain.cpp): within one cache line of its start.
    size_t idle_bytes() const;

private:
    // What every block reads, a chain that is idle or muted too (idle, tail, forget_slap,
    // width_on, slap_on): together at the front, so an idle track's chain costs one cache line
    // a block, not two, and a playing one a line less. Each is described with its stage below.
    bool width_dirty_ = false;                  // the width's line holds sound (idle)
    bool slap_dirty_ = false;                   // SLAP's line holds sound
    int slap_tail_ = 0;
    float slap_target_ = 0.0f, slap_gain_ = 0.0f;
    float width_target_ = 0.0f, width_gain_ = 0.0f;

    float rate_ = 48000.0f;

    // drive
    bool drive_on_ = false;
    // The DC blocker without the drive: a synth track (prepare's tone) with SAT at 0. Its state
    // is dc_ and dc_r_, the drive's, as the two never run together.
    bool dc_block_ = false;
    float sat_makeup_ = 1.0f;          // SAT's gain back, on the fader (chain.cpp, kSatMakeup)
    float drive_gain_ = 1.0f, drive_scale_ = 1.0f, drive_offset_ = 0.0f;   // chainloops.h
    float dc_[2] = {0.0f, 0.0f};   // the DC blocker after the clip: last input, last output
    float dc_r_[2] = {0.0f, 0.0f};  // and the right side's, for process_pair

    // filter
    FilterMode mode_ = FilterMode::off;
    bool filter_24_ = false;
    float cutoff_hz_ = 18000.0f;
    enaga::dsp::Svf::Output svf_output_ = enaga::dsp::Svf::low_pass;
    enaga::dsp::SvfCoefficients coefficients_{};
    enaga::dsp::Svf svf_a_{}, svf_b_{};
    enaga::dsp::Svf svf_r_a_{}, svf_r_b_{};   // the right side's, for process_pair

    // lo-fi
    bool lofi_on_ = false;
    float lofi_step_ = 1.0f, lofi_levels_ = 1.0f;
    uint32_t lofi_increment_ = 0xFFFFFFFFu, lofi_phase_ = 0xFFFFFFFFu;
    float lofi_hold_ = 0.0f;
    float lofi_hold_r_ = 0.0f;    // the right side's held sample; the clock is shared
    // Whether the last block went through process_pair. A track goes stereo when WID leaves 0,
    // often with a note sounding: the right side then takes over the left's state, which is what
    // the mono chain was holding, instead of starting cold or from the last time it was wide.
    bool pair_ = false;

    // duck
    float duck_depth_ = 0.0f;

    // pan, level and the sends
    float target_l_ = 0.0f, target_r_ = 0.0f;   // pan x level, this block's destination
    float gain_l_ = 0.0f, gain_r_ = 0.0f;       // where the ramp is now
    float send_a_gain_ = 0.0f, send_b_gain_ = 0.0f, send_c_gain_ = 0.0f;

    // 1 / frames, cached: a block's gain ramp needs it and nothing may divide in a loop.
    int ramp_frames_ = 0;
    float inv_frames_ = 1.0f;

    // width (mono tracks): the split's high-pass, the side's delay line, the side gain's ramp
    enaga::dsp::DelayLine width_line_{};
    bool width_allocated_ = false;
    int width_delay_ = 0;                       // kWidthDelayMs in frames
    enaga::dsp::SvfCoefficients width_split_{};
    enaga::dsp::Svf width_hp_{};
    static constexpr int kChainFrames = int(ENAGA_BLOCK_FRAMES);
    float width_highs_[kChainFrames] = {};
    float width_side_[kChainFrames] = {};

    // slap
    void run_slap(float *mono, int frames);
    // A tail that is over, or SLAP turned off: the line is let go. Nothing is cleared (128 KiB of
    // stores, which on the unit are a DDR fill and a write-back each): the reads ignore what was
    // written before (strata_slap_fresh), so the next echo starts from silence all the same.
    void forget_slap();
    enaga::dsp::DelayLine slap_line_{};
    bool slap_allocated_ = false;
    int slap_fresh_ = 0;                        // frames written since the line was let go
    float slap_max_frames_ = 0.0f;
    float slap_delay_target_ = 0.0f, slap_delay_ = 0.0f;
    float slap_feedback_ = 0.0f;
    int slap_tail_frames_ = 0;
    enaga::dsp::SvfCoefficients slap_band_{};
    enaga::dsp::Svf slap_bp_{};
    float slap_taps_[kChainFrames] = {};
    float slap_delays_[kChainFrames] = {};
};

}  // namespace strata
