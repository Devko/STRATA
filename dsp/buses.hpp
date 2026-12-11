// The mixer: eight insert chains into a stereo bus, two send effects, a master chain, and the
// one interleaved stereo buffer audio() has to fill.
//
// docs/SPEC.md, "Mixer and buses":
//   Send A   a tempo-syncable stereo delay with ping-pong and filtered feedback, which can also
//            feed the reverb. Times arrive in SECONDS: the app owns the tempo (CLAUDE.md), so
//            it converts the division, not this file.
//   Send B   a reverb with a high-pass on its input.
//   Send C   a stereo chorus (enaga::dsp::Chorus): each side a delay of about 8 ms swept by a sine,
//            the sides a quarter turn apart, so a mono feed comes back wide. Its return can feed
//            the reverb. Each track's amount is a kit setting (KitTrack::chorus), not a
//            parameter, turned on MIXER's CHO 1-4 / 5-8.
//   Master   a one-knob DJ filter (left of centre low-pass, right high-pass, flat in the
//            middle), a three-band kill EQ (a DJ isolator: LOW, MID and HIGH from kill to
//            +6 dB, flat and bypassed in the middle, each with a kill switch), a glue
//            compressor, a soft limiter and an output level.
//   Duck     one trigger-based duck envelope for the whole mixer (dsp/chain.hpp); which track
//            fires it is the app's business.
//
// How a block is mixed:
//
//     mixer.prepare(sends, master);              // control rate, once per block
//     for each track: mixer.chain(t).prepare(params, mix);
//     mixer.begin_block(frames);                 // clears the buses, renders the duck
//     for each sounding track:
//         float *mono = mixer.scratch();
//         enaga_clear(mono, frames);
//         machine.render_add(mono, frames);      // machines are MONO (dsp/track.hpp)
//         mixer.add_track(t, mono);              // insert chain, dry bus, both sends
//     mixer.finish_block(out, frames);           // sends, master, interleave into audio()'s out
//
// Planes, not interleaved samples, everywhere inside: every Enaga block function works on one
// plane, so the mixer keeps L and R apart and interleaves once, in finish_block. The whole cost
// of that choice is one pass over the output at the very end, and it buys all of
// enaga_ramp_stereo_add, Svf::process, StereoDelay and Reverb working on their natural layout.
//
// The three send buses are MONO (docs/archive/PLAN_MILESTONES.md, M0.5 lists mono sends as the first cheapening):
// stereo sends would triple a track's bus traffic, the reverb sums its inputs to mono anyway,
// and the delay's ping-pong makes its own stereo out of a mono feed.
//
// Allocation: StereoDelay::init and the reverbs' rings take memory from the pool, so Mixer::init()
// belongs in App::init() and nowhere else. Nothing below it allocates.
#pragma once

#include <cstddef>
#include <cstdint>

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "ambient.hpp"
#include "chain.hpp"
#include "freeze.hpp"
#include "project.hpp"
#include "sendloops.h"
#include "track.hpp"

namespace strata {

// Send A and send B. Physical units; the app maps its FX page onto these at control rate.
struct SendSettings {
    // Send A: the delay.
    float delay_seconds = 0.375f;     // the app converts from the tempo; clamped to kMaxDelay
    float delay_feedback = 0.40f;     // 0 to 0.95
    float delay_tone = 0.5f;          // the feedback's low-pass: 0 dark, 1 bright
    bool delay_ping_pong = true;
    float delay_level = 1.0f;         // the delay's return into the mix
    float delay_to_reverb = 0.0f;     // the delay feeding the reverb
    // Send B: the reverb.
    float reverb_decay_s = 2.0f;      // 0.2 to 30
    float reverb_damping = 0.5f;      // 0 bright, 1 dark
    float reverb_high_pass_hz = 180.0f;   // the high-pass on the reverb's input
    float reverb_level = 1.0f;        // the reverb's return into the mix
    // The ambient modes (dsp/ambient.hpp). Every field below is read only in its mode, so the
    // classic modes, the defaults, render exactly as they did before these existed.
    bool delay_long = false;          // send A: false the classic delay, true the LONG delay
    float delay_multiplier = 2.0f;    // LONG: the division times this, 1 to 8
    float delay_wow = 0.45f;           // LONG: tape wow, 0 to 1
    float delay_diffusion = 0.5f;     // LONG: the feedback's smear, 0 to 1
    float delay_low_cut_hz = 120.0f;  // LONG: the feedback's high-pass, 20 to 1000
    bool reverb_hall = false;         // send B: false the classic reverb, true the HALL
    float reverb_size = 1.2f;         // HALL: line length scale, 0.35 to 1.8
    float reverb_mod = 0.4f;          // HALL: the lines' sweep, 0 to 1
    float reverb_shimmer = 0.0f;      // HALL: the tail fed back an octave up, 0 to 1
    // Send C: the chorus.
    float chorus_rate_hz = 0.6f;      // the sweep, 0.05 to 5 Hz
    float chorus_depth = 0.5f;        // 0 to 1: up to +-5 ms around the 8 ms delay
    float chorus_level = 1.0f;        // the chorus's return into the mix
    float chorus_to_reverb = 0.0f;    // the chorus feeding the reverb
    // The reverb's return ducked by the kit's sidechain duck, 0 (never, as before) to 1: the
    // rumble-techno move, a kick into a long dark reverb that breathes with the kick.
    float reverb_duck = 0.0f;
    // The return's rumble stage (RDR RLP, 2026-11-29): the reverb summed to mono, driven into a
    // soft clip and low-passed at 24 dB before it meets the duck. The techno rumble chain is
    // kick -> reverb -> distortion -> low-pass -> mono -> sidechain; RDK was its last link.
    // Drive 1 (off) to 16, linear; low-pass in Hz, 0 for off. Both off is the return as before.
    float reverb_drive = 1.0f;
    float reverb_low_pass_hz = 0.0f;

    bool operator==(const SendSettings &) const = default;
};

// Which field `Cmd::set_sends` is carrying. Next to the struct on purpose: a field list and the
// indices that name it drift apart the moment they live in different files.
//
// **These numbers reach PROJECT.BIN**, so they are permanent in the same way core/scale's scale
// ids and core/project's MachineId are: new fields go on the END. An index this build does not
// have is refused and counted rather than writing somewhere unintended.
enum class SendField : uint8_t {
    delay_seconds = 0,
    delay_feedback,
    delay_tone,
    delay_ping_pong,
    delay_level,
    delay_to_reverb,
    reverb_decay_s,
    reverb_damping,
    reverb_high_pass_hz,
    reverb_level,
    // The ambient modes, appended (2026-11-22). Written to PROJECT.BIN after the master's bytes,
    // so an older build reading a newer file still finds every byte it knows where it was.
    delay_mode,
    delay_multiplier,
    delay_wow,
    delay_diffusion,
    delay_low_cut_hz,
    reverb_mode,
    reverb_size,
    reverb_mod,
    reverb_shimmer,
    // The chorus, send C, appended (2026-11-27), after the ambient modes' bytes in PROJECT.BIN.
    chorus_rate,
    chorus_depth,
    chorus_level,
    chorus_to_reverb,
    // The reverb return's duck, appended (2026-11-28), after the chorus's bytes in PROJECT.BIN.
    reverb_duck,
    // The return's rumble stage, appended (2026-11-29), at the END of PROJECT.BIN's mixer section.
    reverb_drive,
    reverb_low_pass,
    count
};

// The LONG delay's multipliers, as an encoder byte, shortest first.
constexpr int kDelayMultipliers = 6;
int delay_multiplier_index(uint8_t byte);
uint8_t delay_multiplier_byte(int index);
int delay_multiplier_value(uint8_t byte);   // 1, 2, 3, 4, 6 or 8

// Write one field, clamped to the range its comment above states. False for an index this build
// does not have, so the caller can count the refusal.
bool send_field_set(SendSettings &settings, uint8_t field, float value);

// What it currently holds, for the screen. 0 for an unknown index.
float send_field_get(const SendSettings &settings, uint8_t field);

// Three upper-case characters, for the screen; "---" for an unknown index.
const char *send_field_name(uint8_t field);

// The master chain.
struct MasterSettings {
    float dj = 0.0f;            // -1 full low-pass ... 0 flat (and bypassed) ... +1 full high-pass
    float compressor = 0.3f;    // the glue compressor, 0 off (and bypassed)
    float limit = 0.80f;        // the soft limiter's threshold; the ceiling is always +-1
    float level = 1.0f;         // output level, 0 to 1
    // The kill EQ's three bands, as linear gains: 0 is a kill, 1 flat, 2 is +6 dB. All three
    // at exactly 1 with no kill switch on bypasses the stage, so a master that never touches it
    // pays nothing and stays bit-exact.
    float eq_low = 1.0f;
    float eq_mid = 1.0f;
    float eq_high = 1.0f;
    // The kill switches, bit 0 LOW, bit 1 MID, bit 2 HIGH. A switched band is silent whatever
    // its knob says, and coming back puts it where the knob is.
    uint8_t kills = 0;
    // PSH: gain into the limiter, linear, 1 (0 dB, as before) to 4 (+12 dB). The mastered
    // density commercial techno has (crest about 8 dB where a STRATA mix sits near 12): LVL tops
    // out at unity and the glue compressor has no make-up, so nothing else drives the limiter.
    float push = 1.0f;
    // CLP: the soft clipper after PSH, before the limiter (2026-11-29). Drive 1 (off) to 4
    // (+12 dB) into enaga_soft_clip's curve and back down by the same, so a quiet signal passes
    // at unity and only the peaks are rounded: the crest a limiter alone cannot take off without
    // pumping. Anti-aliased (masterloops.h).
    float clip = 1.0f;
    // MNO: below this the master is mono (the side's low end folded into the middle), 0 off,
    // else 40-200 Hz. A club plays its lows mono; a wide pad or a chorus in the lows phases out.
    float mono_low_hz = 0.0f;
    // The drum bus (2026-11-29): every KICK, SNARE, HAT and PERC track's dry sound summed, then
    // driven, boomed and glued as one instrument before it joins the mix. All three at 0 is no
    // bus at all: the drums go straight to the mix as before.
    //   DRV  an asymmetric soft clip, 0 to +12 dB, with half that back as makeup
    //   BOM  a resonance at the first KICK track's note, added back, 0 to 1
    //   GLU  a glue compressor, 0 off, up to 4:1 from -18 dB (10 ms attack, 120 ms release)
    // With the bus on, a 12 dB high-pass at 27 Hz keeps the sub's rumble out of the clip.
    float drum_drive = 0.0f;
    float drum_boom = 0.0f;
    float drum_glue = 0.0f;
    //   OTT  upward compression of the bus's low band (under 120 Hz), 0 off to 1: a quiet low end
    //        (the kick's tail, its rumble) lifted towards -18 dB, up to +12 dB, a loud one left
    //        alone. The fat, held low end of a layered techno kick.
    float drum_low = 0.0f;

    bool operator==(const MasterSettings &) const = default;
};

// Which field `Cmd::set_master` is carrying. Permanent, and on disk, for the same reason as
// SendField above: the kill EQ's bands were added at the END.
enum class MasterField : uint8_t {
    dj = 0, compressor, limit, level, eq_low, eq_mid, eq_high, push, clip, mono_low,
    drum_drive, drum_boom, drum_glue, drum_low, count
};

// The kill EQ's bands, in `MasterSettings::kills` bit order and MasterField order.
constexpr int kKillBands = 3;
constexpr uint8_t kKillAll = 0x7;

// Where the bands split. Fixed, as on a DJ mixer's isolator: a performer reaches for LOW to take
// the kick and bass out, and the knob has to mean the same thing in every project.
constexpr float kKillLowHz = 250.0f;
constexpr float kKillHighHz = 2500.0f;

bool master_field_set(MasterSettings &settings, uint8_t field, float value);
float master_field_get(const MasterSettings &settings, uint8_t field);
const char *master_field_name(uint8_t field);

// --- the encoder domain, and the file's ----------------------------------------------------
//
// Every field above is a BYTE under the encoder and in PROJECT.BIN, and a float only once it
// reaches the mixer. core/project.hpp holds the bytes; this is the only place that knows what
// one means. The asserts are what stop a field being added to one side alone.
static_assert(kSendFields == int(SendField::count),
              "core/project.hpp's send byte count and SendField have diverged");
static_assert(kMasterFields == int(MasterField::count),
              "core/project.hpp's master byte count and MasterField have diverged");

// The delay is TEMPO-SYNCED (docs/SPEC.md), so its byte is a division of the beat and not a
// time: the same project at 128 and at 140 BPM must give a delay that still lands on the grid.
// Seconds arrive in `SendSettings` because dsp/ does not own the tempo (CLAUDE.md).
constexpr int kDelayDivisions = 10;

// Which division a byte names, and the byte an encoder sitting on that division produces.
int delay_division_index(uint8_t byte);
uint8_t delay_division_byte(int index);

// Four characters at most, for the screen: "1/16", "1/8D", "1/1". "----" out of range.
const char *delay_division_name(uint8_t byte);

// The division as a time. `beat_seconds` is 60 / BPM, which only `app/` knows.
float delay_division_seconds(uint8_t byte, float beat_seconds);

// Move a field's byte by `delta` of ITS OWN UNITS, clamped to 0-127. For almost every field a
// unit is one count of the byte; for the delay's time it is one DIVISION, and for the ping-pong
// switch only the sign is read.
//
// A delta rather than a value because the UI must not compute the next byte itself. The byte
// lives in the project, on the audio side, and the audio side applies a command on its next
// block -- so a hand turning the encoder sixteen times in one pass would read the same stale
// byte sixteen times and the last post would win, moving the knob by one click instead of
// sixteen. app/commands.hpp states the rule for every encoder gesture; these are no different.
uint8_t send_byte_step(uint8_t field, uint8_t byte, int delta);
uint8_t master_byte_step(uint8_t field, uint8_t byte, int delta);

// How many of those units one encoder CLICK is worth. Two for a knob, so its whole range is 64
// clicks -- the same feel as a macro -- and one for the two fields whose unit is already a
// click's worth. The UI scales by this; the engine does not, so that any byte can be reached in
// one command and a test can ask for an exact value.
int send_field_click(uint8_t field);
constexpr int kMasterFieldClick = 2;

// One field's physical value from its byte. `beat_seconds` is read for
// `SendField::delay_seconds` and ignored for every other field.
float send_value_from_byte(uint8_t field, uint8_t byte, float beat_seconds);
float master_value_from_byte(uint8_t field, uint8_t byte);

// And the whole struct from the bytes a project holds -- `kSendFields` / `kMasterFields` of
// them. This is how a loaded file, and a fresh project, reach the mixer.
void sends_from_bytes(SendSettings &settings, const uint8_t *bytes, float beat_seconds);

// The echo period the delay actually runs at: the division clamped to 2 s in the classic mode,
// the division times the multiplier clamped to 12 s in LONG.
float effective_delay_seconds(const SendSettings &settings);
void master_from_bytes(MasterSettings &settings, const uint8_t *bytes);

class Mixer {
public:
    static constexpr int kTracks = 8;
    static constexpr int kMaxFrames = int(ENAGA_BLOCK_FRAMES);
    // 2 s covers a bar at 120 BPM and every useful division below it; 1 MiB of the 2 MiB
    // docs/SPEC.md budgets for delay and reverb buffers.
    static constexpr float kMaxDelaySeconds = 2.0f;
    // The LONG delay's echo period: four bars of 4/4 down to 80 BPM (dsp/ambient.hpp).
    static constexpr float kMaxLongDelaySeconds = LongDelay::kMaxSeconds;
    // The longest a send keeps running unfed: feedback 0.95 on a 2 s delay needs 272 s to fall
    // 60 dB. Bounded only so a damaged setting cannot make the count overflow.
    static constexpr float kMaxTailSeconds = 300.0f;
    // The kill EQ's filter state per channel: 7 SVFs of two floats (dsp/masterloops.h).
    static constexpr int kKillEqStates = 14;

    Mixer() = default;
    Mixer(const Mixer &) = delete;
    Mixer &operator=(const Mixer &) = delete;

    // App::init() ONLY: this is where the delay and reverb take their buffers from the pool.
    void init(float sample_rate);

    // Control rate, once per block. Every coefficient, reciprocal and tail length lives here.
    void prepare(const SendSettings &sends, const MasterSettings &master);

    // The sidechain duck. The app fires it from its trigger track; this file does not care which.
    void set_duck(float attack_s, float hold_s, float release_s) { duck_.set(attack_s, hold_s, release_s); }
    void trigger_duck(uint32_t frame = 0) { duck_.trigger(frame); }

    // The drum bus's members, one bit a track (the app's: KICK, SNARE, HAT and PERC tracks), and
    // the frequency its BOM rings at (the first KICK track's note). Control rate, before prepare.
    void set_drum_bus(uint8_t tracks, float boom_hz) {
        drum_tracks_ = tracks;
        boom_hz_ = boom_hz;
    }
    bool drum_bus_on() const { return drum_on_; }
    float drum_glue_gain() const { return drum_glue_gain_; }
    const Duck &duck() const { return duck_; }

    // The delay freeze (dsp/freeze.hpp): held, the echoes now in the delay loop for as long as it
    // is held and nothing new goes in. The loop is one delay time, two with ping-pong.
    // In LONG mode the freeze is the long delay's own, in place (dsp/ambient.hpp); a release
    // goes to whichever took the press, whatever the mode is by then.
    void freeze_delay(bool held);
    const DelayFreeze &freeze() const { return freeze_; }
    bool delay_frozen() const { return freeze_.held() || long_delay_.held(); }

    InsertChain &chain(int track) { return chains_[track]; }
    const InsertChain &chain(int track) const { return chains_[track]; }
    // The line input's strip (core/project.hpp, InputField): a ninth chain, prepared by the app
    // like a track's with TON alone, PAN, the sends and the duck.
    InsertChain &input_chain() { return input_chain_; }
    const InsertChain &input_chain() const { return input_chain_; }

    // A mono scratch block for a machine to render into, big enough for kMaxFrames. The caller
    // clears it, the machine adds into it, add_track() consumes it in place.
    float *scratch() { return scratch_; }
    // And the right side's, for a stereo track (WID): the machine renders into scratch() and
    // scratch_right(), add_pair() consumes both.
    float *scratch_right() { return scratch_r_; }

    // Clears the dry bus and the three sends and renders this block's duck curve.
    void begin_block(int frames);
    // One track's mono block through its insert chain and into the buses. Consumes `mono`.
    void add_track(int track, float *mono);
    // The same, also copying the track's own sound into `tap` (ChainOut::tap): `frames` floats,
    // before the duck, the fader, the pan and the sends. A silent track writes nothing there, so
    // the caller clears it first.
    void add_track_tapped(int track, float *mono, float *tap);
    // A stereo track's pair (InsertChain::process_pair); `tap` as add_track_tapped's, or nullptr.
    void add_pair(int track, float *left, float *right, float *tap);
    // A track whose machine is idle but whose chain still rings (InsertChain::tail, SLAP's
    // echoes): `silence`, a cleared mono block, through the chain's process_tail.
    void add_tail(int track, float *silence);
    // The audio input's interleaved L R L R block (audio()'s `in`) through the input chain and
    // into the buses, as a stereo track's pair. Uses both scratch blocks, so call it between
    // tracks, never with a track's block still in them.
    void add_input(const float *interleaved, int frames);
    // The three sends, the master chain, and the interleaved L R L R result for audio().
    void finish_block(float *out, int frames);

    // STEMS (the second review's proposal 12, option A): while on, every track's dry sound after
    // its insert chain, fader and pan -- what it adds to the mix, before the drum bus and the
    // master -- is also kept in a plane pair of its own, and the three send returns together in
    // a ninth (kStemReturns): the mix after the returns less the mix before them, so the nine
    // add up to what the master is fed. Off, nothing is kept and nothing costs.
    static constexpr int kStemReturns = kTracks;
    static constexpr int kStems = kTracks + 1;
    // Cleared on the way on, so a stem never starts with what an earlier take left in it,
    // whichever side of begin_block this lands on.
    void set_stems(bool on) {
        if (on && !stems_on_) {
            for (int s = 0; s < kStems; s++)
                for (int side = 0; side < 2; side++)
                    for (int i = 0; i < kMaxFrames; i++) stems_[s][side][i] = 0.0f;
        }
        stems_on_ = on;
        stems_added_ = 0;
        stems_to_bus_ = 0;
        stems_sounding_ = 0;
    }
    bool stems_on() const { return stems_on_; }
    // Whether the returns' plane (kStemReturns) is made too: the card's STEMS want it, USB's
    // Out 1-8 alone do not, and it costs six passes a block. Cleared on the way on like the rest.
    void set_stem_returns(bool on) {
        if (on && !stem_returns_)
            for (int side = 0; side < 2; side++)
                for (int i = 0; i < kMaxFrames; i++) stems_[kStemReturns][side][i] = 0.0f;
        stem_returns_ = on;
    }
    // The tracks that added to their stem in the block finish_block made, one bit a track: a
    // track with its bit clear has a silent stem (muted, idle or not rendered), which USB's
    // Out 1-8 (Engine::send_usb) skip.
    uint8_t stems_sounding() const { return stems_sounding_; }
    // USB's Out 1-8: while on, finish_block also lays each sounding track's stem out as
    // interleaved L R L R (stem_frames), in the pass that adds it to its bus.
    void set_stem_frames(bool on) { stem_frames_on_ = on; }
    // Track `track`'s stem for the block finish_block made, interleaved: valid while
    // set_stem_frames is on and the track's bit is in stems_sounding().
    const float *stem_frames(int track) const { return stem_frames_[track]; }
    // Stem `stem`'s left (side 0) or right (side 1) plane for the block finish_block made.
    const float *stem(int stem, int side) const { return stems_[stem][side]; }

    // Introspection for the UI and the tests.
    float compressor_gain() const { return compressor_gain_; }
    // What CMP takes, without its makeup: the MST page's GR.
    float compressor_reduction() const { return compressor_gain_ * compressor_inv_makeup_; }
    float peak() const { return peak_; }
    bool delay_running() const { return delay_tail_ > 0 || long_tail_ > 0; }
    bool reverb_running() const { return reverb_tail_ > 0 || hall_tail_ > 0; }
    bool chorus_running() const { return chorus_tail_ > 0; }
    // Each mode's own, for the tests: a mode switched away from rings out its tail unfed.
    bool classic_delay_running() const { return delay_tail_ > 0; }
    bool long_delay_running() const { return long_tail_ > 0; }
    bool classic_reverb_running() const { return reverb_tail_ > 0; }
    bool hall_running() const { return hall_tail_ > 0; }
    const LongDelay &long_delay() const { return long_delay_; }
    // The classic reverb's twelve rings, for the memory test; 0 if they could not be had.
    std::size_t reverb_bytes() const { return reverb_bytes_; }
    // Where the classic reverb's first ring starts (init_reverb puts it on a 128-byte line).
    const void *reverb_rings() const { return reverb_.line[0]; }
    // Is the kill EQ running this block, and how far in it is faded (0 bypassed ... 1 in)?
    bool kill_eq_running() const { return eq_wet_ > 0.0f; }
    float kill_eq_wet() const { return eq_wet_; }

private:
    // add_track_tapped and add_pair: `right` nullptr for a mono track.
    void add_any(int track, float *mono, float *right, float *tap, bool tail = false);
    // Any chain's block into the buses: the tails it feeds, then the chain itself.
    // `dry_l` / `dry_r` are where its dry sound goes: the mix, or the drum bus.
    void add_through(InsertChain &insert, float *mono, float *right, float *tap, float *dry_l,
                     float *dry_r, bool tail = false);

    // Settings to coefficients, only when the settings have actually changed.
    void resolve_sends(const SendSettings &sends);
    void resolve_master(const MasterSettings &master_settings);

    // The master chain, in place on mix_l_ / mix_r_: DJ filter, peak, glue compressor and
    // output level as one ramp, then the soft limiter.
    void master(int frames);

    // The kill EQ, in place on mix_l_ / mix_r_, after the DJ filter. Per block it moves each
    // band's gain halfway to its target and fades the stage in or out; it runs only while a
    // band is off flat or a fade is still going.
    void kill_eq(int frames);

    float rate_ = 48000.0f;
    int frames_ = 0;

    InsertChain chains_[kTracks];
    InsertChain input_chain_;
    Duck duck_;
    bool duck_active_ = false;

    enaga::dsp::StereoDelay delay_;
    DelayFreeze freeze_;
    int delay_loop_frames_ = 2;   // one echo period, for a freeze pressed now
    // Send B's classic reverb: Enaga's design on rings of 16-bit samples (sendloops.h).
    strata_reverb reverb_{};
    void init_reverb(float sample_rate);
    void set_reverb(float decay_s, float damping);
    std::size_t reverb_bytes_ = 0;
    LongDelay long_delay_;
    HallReverb hall_;
    float delay_hp_[2] = {};       // the classic delay's feedback low-cut (sendloops.h)
    float delay_cut_ = 0.0f;
    strata_bbd bbd_{};               // send C, the BBD ensemble
    strata_bbd_block bbd_block_{};
    float chorus_level_ = 1.0f, chorus_to_reverb_ = 0.0f;
    bool long_mode_ = false, hall_mode_ = false;
    bool freeze_on_long_ = false;    // which delay took the freeze press
    enaga::dsp::Biquad reverb_high_pass_;
    enaga::dsp::BiquadCoefficients reverb_high_pass_coefficients_{};

    // The master's DJ filter: a cascade per channel, so 24 dB for about the price of 12.
    enaga::dsp::Svf dj_l_a_{}, dj_l_b_{}, dj_r_a_{}, dj_r_b_{};
    enaga::dsp::SvfCoefficients dj_coefficients_{};
    bool dj_on_ = false;
    enaga::dsp::Svf::Output dj_output_ = enaga::dsp::Svf::low_pass;

    // Settings resolved at control rate, and the inputs they were resolved from: nothing below
    // is recomputed while a knob is still. set_reverb alone is eight exp2 calls.
    SendSettings last_sends_{};
    MasterSettings last_master_{};
    bool resolved_ = false;
    float delay_level_ = 1.0f, delay_to_reverb_ = 0.0f, reverb_level_ = 1.0f;
    bool compressor_on_ = false;
    float compressor_slope_ = 0.0f, compressor_threshold_db_ = 0.0f, compressor_makeup_db_ = 0.0f;
    float compressor_rms_rate_ = 1.0f, compressor_power_ = 0.0f;   // the detector's mean square
    float compressor_inv_makeup_ = 1.0f;
    // CMP's reduction in dB at a level in dB: the slope above the threshold, over a soft knee.
    float compressor_curve_db(float level_db) const;
    float compressor_attack_ = 0.5f, compressor_release_ = 0.05f;
    float limit_threshold_ = 0.8f, limit_inv_headroom_ = 5.0f, limit_headroom_ = 0.2f;
    float out_level_ = 1.0f;

    // The kill EQ. Two Linkwitz-Riley crossovers (24 dB, two Butterworth SVF stages a side),
    // so LOW + MID + HIGH at unity is an all-pass rather than a comb, and the LOW band through
    // the upper crossover's all-pass so the three stay in phase. 7 SVFs a channel; see
    // dsp/masterloops.h for the loop.
    enaga::dsp::SvfCoefficients eq_low_split_{}, eq_high_split_{};
    float eq_state_l_[kKillEqStates] = {};
    float eq_state_r_[kKillEqStates] = {};
    float eq_target_[kKillBands] = {1.0f, 1.0f, 1.0f};   // after the kill switches
    float eq_gain_[kKillBands] = {1.0f, 1.0f, 1.0f};     // where the smoothed gains are
    float eq_wet_ = 0.0f;                                  // 0 bypassed ... 1 fully in

    // Running state.
    float compressor_gain_ = 1.0f;   // smoothed, one update per block
    float master_gain_ = 1.0f;       // where the master's gain ramp is now
    float peak_ = 0.0f;              // this block's peak, after the DJ filter
    int delay_tail_ = 0, reverb_tail_ = 0;     // blocks of tail left to render once unfed
    int delay_tail_blocks_ = 1, reverb_tail_blocks_ = 1;
    int long_tail_ = 0, hall_tail_ = 0;
    int long_tail_blocks_ = 1, hall_tail_blocks_ = 1;
    // The chorus holds at most 13 ms, so once unfed it runs on for kChorusTailBlocks and stops.
    int chorus_tail_ = 0;

    // 1 / frames, cached: the master's gain ramp needs it and nothing may divide in a loop.
    int ramp_frames_ = 0;
    float inv_frames_ = 1.0f;

    float mix_l_[kMaxFrames] = {};
    float mix_r_[kMaxFrames] = {};
    bool stems_on_ = false;
    float stems_[kStems][2][kMaxFrames] = {};
    uint8_t stems_added_ = 0;            // the tracks that added to their stems this block
    uint8_t stems_to_bus_ = 0;           // ... and of those, the ones going to the drum bus
    uint8_t stems_sounding_ = 0;         // stems_added_ as the last finish_block left it
    bool stem_returns_ = true;           // set_stem_returns
    bool stem_frames_on_ = false;        // set_stem_frames
    float stem_frames_[kTracks][2 * kMaxFrames] = {};
    float send_a_[kMaxFrames] = {};
    float send_a_right_[kMaxFrames] = {};
    float send_b_[kMaxFrames] = {};
    float send_c_[kMaxFrames] = {};
    float wet_l_[kMaxFrames] = {};
    float wet_r_[kMaxFrames] = {};
    float duck_curve_[kMaxFrames] = {};
    float reverb_duck_ = 0.0f;   // SendSettings::reverb_duck, clamped
    float push_ = 1.0f;          // MasterSettings::push, clamped
    // RDR RLP: the return's rumble stage. Off (drive 1, no low-pass), the return adds as before.
    bool return_shaped_ = false;
    float return_drive_ = 1.0f, return_makeup_ = 1.0f;
    bool return_lp_on_ = false;
    enaga::dsp::Svf return_lp_a_{}, return_lp_b_{};
    enaga::dsp::SvfCoefficients return_lp_coefficients_{};
    // The drum bus.
    void drum_bus(int frames);
    float inv_frames_for(int frames);   // 1 / frames, cached in inv_frames_
    uint8_t drum_tracks_ = 0;
    float boom_hz_ = 55.0f, boom_hz_made_ = 0.0f;
    bool drum_on_ = false, drum_drive_on_ = false, drum_boom_on_ = false, drum_glue_on_ = false;
    float drum_drive_pos_ = 1.0f, drum_drive_neg_ = 1.0f, drum_makeup_ = 1.0f;
    float drum_dc_l_[2] = {0.0f, 0.0f}, drum_dc_r_[2] = {0.0f, 0.0f};
    float drum_boom_ = 0.0f;
    enaga::dsp::Svf drum_boom_svf_{};
    enaga::dsp::SvfCoefficients drum_boom_coefficients_{};
    enaga::dsp::Svf drum_hp_l_{}, drum_hp_r_{};
    enaga::dsp::SvfCoefficients drum_hp_coefficients_{};
    float drum_glue_slope_ = 0.0f, drum_glue_gain_ = 1.0f, drum_gain_ = 1.0f;
    float drum_glue_attack_ = 0.5f, drum_glue_release_ = 0.05f;
    bool drum_low_on_ = false;
    float drum_low_amount_ = 0.0f, drum_low_gain_ = 1.0f;
    float drum_low_rise_ = 0.05f, drum_low_fall_ = 0.5f, drum_low_detect_ = 0.04f;
    float drum_low_env_ = 0.0f;   // the band's smoothed mean square
    float drum_low_state_[2] = {0.0f, 0.0f};
    enaga::dsp::SvfCoefficients drum_low_coefficients_{};
    float drum_low_[kMaxFrames] = {};
    float drum_l_[kMaxFrames] = {};
    float drum_r_[kMaxFrames] = {};
    // CLP and MNO.
    bool clip_on_ = false;
    float clip_drive_ = 1.0f, clip_gain_ = 1.0f;   // the most CLP can raise a sample
    float clip_prev_[2] = {0.0f, 0.0f};
    bool mono_low_on_ = false;
    enaga::dsp::SvfCoefficients mono_low_coefficients_{};
    float mono_low_state_[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float scratch_[kMaxFrames] = {};
    float scratch_r_[kMaxFrames] = {};
};

}  // namespace strata
