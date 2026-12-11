#include "engine.hpp"

#include "arp.hpp"       // the arpeggiator's notes; the engine schedules them
#include "factory.hpp"
#include "liverand.hpp"    // LIVE RND: the unit held to its range
#include "energy.hpp"      // ENERGY: the amount held to its range, the tiers
#include "transpose.hpp"   // TRANSPOSE: which tracks move, and the note moved
#include "autorec.hpp"     // AUTO REC: the threshold steps
#include "loud.hpp"        // LOUD: the master's four bytes along one curve
#include "chainloops.h"    // strata_choke_fade, a choke group's fade
#include "masterloops.h"   // strata_master_peak, for the input meter
#include "pcm.hpp"         // a streamed file's bytes to int16, in top_up_streams
#include "sounds.hpp"      // Cmd::sound_preset: the factory sounds
#include "usersounds.hpp"  // Cmd::sound_bytes: saved and copied sounds
#include "arppresets.hpp"  // Cmd::arp_preset: the factory arps
#include "stepnotes.hpp"   // a step's played-in extra notes, as locks
#include "tuning.hpp"      // a knob click in NOTE view: tune_step

#include <enaga/app.hpp>
#include <enaga/clock.hpp>
#include <enaga/dsp.hpp>
#include <enaga/midi.hpp>

namespace strata {

namespace {

// Whether two runs of bytes are equal, four at a time. The per-block prepare skips below compare
// a track's parameters every block on every track; `__builtin_memcmp` became a call to the
// runtime's byte loop on the C674x, 1.2% of the guest's samples on scenario_stack (cl6x profile,
// 2026-11-30). Equality only: no order, so the words need no byte swap.
bool same_bytes(const uint8_t *a, const uint8_t *b, int n) {
    uint32_t diff = 0;
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        uint32_t x, y;
        __builtin_memcpy(&x, a + i, 4);
        __builtin_memcpy(&y, b + i, 4);
        diff |= x ^ y;
    }
    for (; i < n; i++) diff |= uint32_t(a[i] ^ b[i]);
    return diff == 0;
}

// How many of a step's locks can change a parameter before a trig. Locks are applied to the
// track's working parameters just before the machine is prepared, then reverted, so a lock never
// leaks into the next step.
constexpr int kMaxLocksApplied = kLocksPerStep;

// Middle C. The pattern's root is a pitch class (core/pattern.hpp), so turning it into a note
// needs an octave, and this is the one the key command uses.
constexpr uint8_t kDefaultOctaveNote = 60;
// The mixer page's fader ceiling, which an encoder delta stops at (Cmd::set_track_level).
constexpr float kFaderDeltaMax = 1.5f;
// MIDI out's gate for a note with none of its own: core/timing.hpp's index 8, one step.
constexpr uint8_t kMidiDefaultLength = 8;

// A MIDI data byte, 0-127. (Not core/clamp.hpp's clamp_u8, which takes its limits.)
uint8_t clamp_7bit(int value) {
    return uint8_t(value < 0 ? 0 : (value > 127 ? 127 : value));
}

// The notes a step plays, `notes[0..count)`, with its extra notes (core/stepnotes.hpp) merged
// in: ascending, none doubled, at most `max`. Most steps have none, and then this is one walk
// of the step's lock run.
int with_extra_notes(const Pattern &pattern, int track, int step, uint8_t *notes, int count,
                     uint8_t key, int scale, bool fold, int max) {
    uint8_t extras[kStepExtraNotes];
    const int extra = step_extra_notes(pattern, track, step, extras);
    if (extra == 0) return count;
    return notes_merge(notes, count, extras, extra, key, scale, fold, max);
}

// A level for Status in thousandths, saturating at what a uint16_t holds (the meters' unit).
uint16_t to_milli(float level) {
    const float scaled = level * 1000.0f;
    return uint16_t(scaled > 65535.0f ? 65535.0f : scaled);
}

}  // namespace

// The kit on disk and the kit the machines read have to agree about how many parameters a track
// has. core/project.hpp cannot say so itself: core/ does not depend on dsp/ (core/pattern.hpp
// explains why), so the two constants are declared apart and checked here, in the one file that
// includes both.
// core/factory.cpp writes the kit by index, because core/ cannot see dsp/track.hpp's pages.
static_assert(kFactorySrc == page_first(Page::src) && kFactoryFltr == page_first(Page::fltr) &&
                  kFactoryAmp == page_first(Page::amp) && kFactoryFx == page_first(Page::fx) &&
                  kFactoryAsr == page_first(Page::asr),
              "core/factory.hpp's page layout and dsp/track.hpp's have diverged");
static_assert(kSoundAsrFirst == kAsrFirst, "core/sounds.hpp's ASR page and dsp/track.hpp's have diverged");
static_assert(kSoundOscFirst == kOscFirst && kFactoryOsc == kOscFirst,
              "core/'s OSC page and dsp/track.hpp's have diverged");
static_assert(kSoundScnFirst == kScnFirst && kKitScnFirst == kScnFirst && kKitOscEnd == kOscEnd,
              "core/'s SCN page and dsp/track.hpp's have diverged");
static_assert(kKitMixFirst == kMixFirst && kKitMixParams == kMixParams && kKitMixDuckIndex == kMixDuck,
              "core/'s MIX page and dsp/track.hpp's have diverged");

static_assert(kLfoTrigFree == uint8_t(LfoTrig::free) && kLfoTrigRetrig == uint8_t(LfoTrig::retrig) &&
                  kLfoTrigOneShot == uint8_t(LfoTrig::one_shot) &&
                  kLfoTrigs == uint8_t(LfoTrig::count),
              "core/project.hpp's LFO TRIG values and dsp/lfo.hpp's have diverged");
static_assert(kKitParams == kTrackParams && kKitSoundParams == kParams &&
                  kKitLfoParams == kLfoParams && kKitArpParams == kArpParams &&
                  kKitLfoEnd == kArpFirst && kArpBytes == kArpParams &&
                  kKitAsrParams == kAsrParams && kKitArpEnd == kAsrFirst &&
                  kKitOscParams == kOscParams && kKitAsrEnd == kOscFirst,
              "core/project.hpp's kit record and dsp/track.hpp's TrackParams have diverged; a "
              "saved project would come back with the wrong number of parameters per track");

bool Engine::init(float sample_rate) {
    rate_ = sample_rate;

    // Every allocation in the signal path happens here and nowhere else. The machines are
    // initialised below, where the pool is: every track owns one of every machine.
    mixer_.init(rate_);
    click_.init(rate_);

    // Beat repeat's 2-bar ring, 2.93 MiB, here with every other buffer in the signal path.
    if (!repeat_.init(rate_)) return false;
    if (!tape_stop_.init(rate_)) return false;
    if (!capture_.init(rate_)) return false;
    // The looper records into RESAMPLE's buffer (dsp/looper.hpp): no RAM of its own.
    looper_.attach(capture_.lend(), capture_.capacity());
    master_fx_.init(rate_);
    // LOCK's states: one per pattern, the swap-back and the compare's scratch.
    if (lock_memory_ == nullptr) lock_memory_ = new LiveState[LockStore::kStates + 1];
    locks_.attach(lock_memory_);

    perform_init(scenes_, macros_);

    // Sample memory is NOT taken here. The region and the SamplePool that carves it up belong
    // to the main context: App::init allocates the region and hands the base over with
    // set_sample_region before the first audio block, which keeps every byte of pool state on
    // one side of the ring (app/engine.hpp's `sample_region_`). It is still allocated once, at
    // init, as CLAUDE.md requires -- just one level up.

    build_placeholder_sample();

    // The WAVE pair's tables (dsp/wavetable.hpp): built here, from their recipes, rather than
    // read from the card, so they need no file and cannot be missing. If the 1.25 MiB of slots
    // is not there the WAVE machines play their sub and noise alone, which is recoverable;
    // refusing to boot over one machine would not be.
    // Only the slots here: a table is built when a WAVE track first sounds it, a piece at a
    // time from App::update (step_waves). Building all sixteen at boot outlasted Enaga's 1 s
    // watchdog on the C6748, and cost every project 2.5 MiB whether it used WAVE or not.
    if (waves_.reserve(kWaveSlots)) set_wave_library(&waves_);

    // The default techno kit of docs/SPEC.md. Every slot is filled now that VA POLY exists;
    // GRAIN has no track in the default kit and arrives with machine switching. An empty slot
    // would be silent, not a crash.
    // Every machine of every track, once, here -- so a kit change later is a pointer swap and
    // not an allocation (CLAUDE.md: everything is taken in init()).
    for (int t = 0; t < kTracks; t++) {
        pool_[t].kick.init(rate_);
        pool_[t].snare.init(rate_);
        pool_[t].hat.init(rate_);
        pool_[t].perc.init(rate_);
        pool_[t].mono.init(rate_);
        pool_[t].poly.init(rate_);
        pool_[t].wave_mono.set_wave(true);
        pool_[t].wave_mono.init(rate_);
        pool_[t].wave_poly.set_wave(true);
        pool_[t].wave_poly.init(rate_);
        pool_[t].fm.init(rate_);
        pool_[t].sampler.init(rate_);
        pool_[t].sampler.share_clock(&sampler_clock_);
        pool_[t].grain.init(rate_);
        pool_[t].midi.init(rate_);
        // A seed per track, so eight S&H LFOs do not move together. Fixed, so a render is
        // repeatable.
        lfo_[t].init(0x9E3779B9u * uint32_t(t + 1));
        // ENV and RND, seeded apart from the LFO so a slot's S+H shape and RND do not follow it.
        mod_env_[t].init(0x85EBCA6Bu * uint32_t(t + 1));
        mod_dice_[t] = enaga::dsp::Random(0xC2B2AE35u * uint32_t(t + 1));
    }
    inv_rate_ = enaga::dsp::reciprocal(rate_);
    midi_out_.clear();

    // The sidechain duck comes from the kit (core/project.hpp, KitDuck), by apply_duck in
    // params_from_kit below. Its factory values are the ones it was fixed at in v0.1.0.

    // The factory project (core/factory.hpp): the same kit, mixer, patterns, scenes and macros
    // a NEW project gets, so the instrument with no card and a new project are one thing.
    // params_from_kit assigns the machines, rewires them and copies the kit into `params_` and
    // `effective_`; then the sends and the master from the project's bytes, so `sends_` does not
    // hold dsp/buses.hpp's struct defaults until the first knob move.
    factory_project(project_, scenes_, macros_);
    params_from_kit();
    apply_mixer_bytes();
    apply_performance();

    scheduler_.configure(live());
    scheduler_.reset(true);

    // Status's view of what each track sounds, before the first block: step_waves reads it, and
    // an all-zero Status would ask every track for table 0.
    publish_heard();

    ready_ = true;
    return true;
}

// Main context, from App::update (engine.hpp).
bool Engine::step_waves() {
    // The tables the WAVE tracks are sounding now: the kit's TBL with the scene, macro, lock and
    // LFO over it, as the machines are prepared from. A lock or an LFO on TBL asks for each
    // table it reaches while it is there; a table no longer asked for stays in its slot until
    // the slot is needed. From Status (publish_heard), never from `machine_id_` or `sounding`:
    // those are the audio side's, rewritten every block.
    uint32_t wanted = 0;
    for (int t = 0; t < kTracks; t++) {
        const uint8_t table = status_.heard_table[t].load(std::memory_order_relaxed);
        if (table != Status::kNotHeard) wanted |= 1u << (table & (kWaveTables - 1));
    }
    // The tables the tracks sound first; once they are all in, the rest of the library, a piece
    // at a time in the same 2 ms of a pass (engine review, 2026-12-09: a table took 0.3 s or more
    // to build while its track played the sub alone, at every TBL lock, scene or LFO on TBL that
    // reached one not yet built). A project with no WAVE track still builds nothing.
    bool heard_in = true;
    for (int t = 0; t < kWaveTables; t++) {
        if (((wanted >> t) & 1u) && !waves_.resident(t)) heard_in = false;
    }
    if (wanted != 0 && heard_in) wanted = (1u << kWaveTables) - 1u;
    waves_.want(wanted);
    return waves_.step();
}

// Audio context, every block (process), and once from init.
void Engine::publish_heard() {
    // Some 32 relaxed byte stores: the UI wants the newest, and each byte stands alone.
    for (int t = 0; t < kTracks; t++) {
        const TrackParams &heard = sounding(t);
        const bool wave = machine_is_wave(machine_id_[t]);
        status_.heard_table[t].store(wave ? uint8_t(va_wave_table(heard.get(0))) : Status::kNotHeard,
                                     std::memory_order_relaxed);
        status_.heard_pos[t].store(heard.get(1), std::memory_order_relaxed);
        status_.heard_sus[t].store(heard.v[kAsrFirst + 1], std::memory_order_relaxed);
        for (int k = 0; k < 3; k++) {
            status_.heard_filter[t][k].store(heard.get(5 + k), std::memory_order_relaxed);
        }
        status_.lfo_shown[t].store(lfo_running_[t] ? lfo_shown_[t] : Status::kNotHeard,
                                   std::memory_order_relaxed);
        for (int s = 0; s < kModSlots; s++) {
            const KitModSlot &slot = project_.kit.tracks[t].mod[s];
            status_.mod_heard[t][s].store(slot.on() ? heard.v[slot.dest] : Status::kNotHeard,
                                          std::memory_order_relaxed);
        }
    }
}

// Main context, App::init only. Nothing is read through `sample_region_` until a `Cmd::set_sample`
// arrives, and that command cannot arrive before App::init has returned, so this needs no
// synchronisation with the audio side.
void Engine::set_sample_region(const int16_t *base, uint32_t bytes) {
    sample_region_ = base;
    sample_region_bytes_ = bytes;
}

uint32_t Engine::step_warm_groups() const {
    uint32_t groups = 1u << StepWarm::kEngine;
    for (int t = 0; t < kTracks; t++) {
        switch (MachineId(machine_id_[t])) {
            case MachineId::kick:      groups |= 1u << StepWarm::kKick; break;
            case MachineId::snare:     groups |= 1u << StepWarm::kSnare; break;
            case MachineId::hat:       groups |= 1u << StepWarm::kHat; break;
            case MachineId::perc:      groups |= 1u << StepWarm::kPerc; break;
            case MachineId::sample:    groups |= 1u << StepWarm::kSample; break;
            case MachineId::grain:     groups |= 1u << StepWarm::kGrain; break;
            case MachineId::va_mono:
            case MachineId::va_poly:
            case MachineId::wave_mono:
            case MachineId::wave_poly: groups |= 1u << StepWarm::kVa; break;
            case MachineId::fm:        groups |= 1u << StepWarm::kFm; break;
            default: break;
        }
    }
    return groups;
}

void Engine::rewire_machines() {
    for (int t = 0; t < kTracks; t++) {
        TrackMachines &own = pool_[t];
        polys_[t] = nullptr;

        switch (MachineId(machine_id_[t])) {
            case MachineId::kick:    machines_[t] = &own.kick; break;
            case MachineId::snare:   machines_[t] = &own.snare; break;
            case MachineId::hat:     machines_[t] = &own.hat; break;
            case MachineId::perc:    machines_[t] = &own.perc; break;
            case MachineId::sample:  machines_[t] = &own.sampler; break;
            case MachineId::grain:   machines_[t] = &own.grain; break;
            case MachineId::va_mono: machines_[t] = &own.mono; break;
            case MachineId::midi:    machines_[t] = &own.midi; break;
            case MachineId::va_poly:
                machines_[t] = &own.poly;
                polys_[t] = &own.poly;
                break;
            case MachineId::wave_mono: machines_[t] = &own.wave_mono; break;
            case MachineId::wave_poly:
                machines_[t] = &own.wave_poly;
                polys_[t] = &own.wave_poly;
                break;
            case MachineId::fm:
                machines_[t] = &own.fm;
                polys_[t] = &own.fm;
                break;
            default:
                // Defensive only: kit_read and params_from_kit both map an id this build does
                // not have to KICK (core/project.cpp says why), so no kit reaches this. If one
                // ever did, a silent track is recoverable where a reinterpreted index is not.
                machines_[t] = nullptr;
                break;
        }
    }

    // The hat choke, re-derived rather than wired once. docs/SPEC.md's default kit puts a closed
    // hat on track 3 and an open one on track 4, and a closed hat cuts an open one -- but that is
    // a fact about the DEFAULT KIT, not about the tracks, and machine switching can take either
    // of them away; the factory kit itself plays both hats on track 3 (core/factory.cpp,
    // open_hat), so this joins a project that has two hat tracks. The pair is only joined while
    // both tracks still host a Hat, and every Hat in the pool has its target cleared first.
    for (int t = 0; t < kTracks; t++) pool_[t].hat.set_choke_target(nullptr);
    if (MachineId(machine_id_[2]) == MachineId::hat &&
        MachineId(machine_id_[3]) == MachineId::hat) {
        pool_[2].hat.set_choke_target(&pool_[3].hat);
    }
}

// A sliced test loop, so track 8 has something to play before M4 can load a WAV from the card.
//
// Eight slices of a short decaying blip, each a fourth apart, which makes the slice feature
// audible and gives the 8-track load measurement real work to do. A static buffer, not an
// allocation: the platform's rule is that large buffers go in statics or on the heap, and the
// Sampler never copies what it is handed.
void Engine::build_placeholder_sample() {
    static constexpr int kSlices = 8;
    static constexpr int kSliceFrames = 2400;                  // 50 ms at 48 kHz
    static constexpr int kTotalFrames = kSlices * kSliceFrames;
    static int16_t pcm[kTotalFrames];

    for (int slice = 0; slice < kSlices; slice++) {
        // A fourth per slice, from 220 Hz up: distinguishable without being musical clutter.
        const float hz = 220.0f * enaga::dsp::semitones(float(slice) * 5.0f);
        const float dt = hz / rate_;
        float phase = 0.0f;

        for (int i = 0; i < kSliceFrames; i++) {
            // An exponential decay over the slice, computed without libm.
            const float t = float(i) * (1.0f / float(kSliceFrames));
            const float gain = enaga::dsp::exp2(-7.0f * t);
            const float s = enaga::dsp::sin_turns(phase) * gain * 0.7f;
            phase += dt;
            if (phase >= 1.0f) phase -= 1.0f;
            pcm[slice * kSliceFrames + i] = int16_t(s * 32000.0f);
        }
    }

    // Into EVERY track's Sampler and Granular, not just the one the default kit uses. A track
    // switched to SAMPLE or GRAIN before any card has been read should make a sound rather than
    // silence, and this is the only PCM the app owns before a load: eight pointers to one static
    // array, which costs nothing.
    placeholder_ = pcm;
    placeholder_frames_ = uint32_t(kTotalFrames);
    for (int t = 0; t < kTracks; t++) {
        pool_[t].sampler.set_sample(placeholder_, placeholder_frames_, 1, rate_);
        pool_[t].grain.set_sample(placeholder_, placeholder_frames_, 1, rate_);
    }
}

// --- commands -------------------------------------------------------------

// Cmd::set_machine's work, and AS WAS's when a paste had switched the machine (Cmd::sound_preset).
void Engine::switch_machine(int track, uint8_t id) {
    // The machine being LEFT is silenced first. It will not be rendered again, so it
    // cannot release its own tail -- and a voice left sounding in an object nothing
    // calls is a note that never ends and never ends up in the voice count either.
    silence_track(track);

    machine_id_[track] = id;
    project_.kit.tracks[track].machine = id;
    // GEN offers the new machine's type: a KICK chosen for a kick is no choice for a pad.
    project_.settings.gen_type[track] = kGenTypeMachine;
    cc_known_[track] = false;     // a MID track's CCs start from what they are now
    rewire_machines();

    // The new machine reads this track's parameters, which mean different things to it:
    // slot 10 is GLD on VA MONO and DET on VA POLY, and the FLTR page is the insert
    // chain's on both. Until 2026-11-23 the knobs kept their positions across a switch.
    //
    // Since then (Roland) a switch loads the new machine's default sound
    // (core/sounds.hpp, machine_defaults_apply) into its sound pages, so nothing the old
    // machine left there leaks into the new one: a VA's knobs made a new SAMPLE start
    // half way into the file, sliced, and fade early. The mix, LFO and ARP stay. A lock on
    // the current step still wins until the next step, as for a knob or a preset.
    if (machine_defaults_apply(id, params_[track].v)) {
        const uint64_t locked = locked_[track];
        for (int p = 0; p < kTrackParams; p++) {
            if ((locked >> p & 1u) == 0) effective_[track].v[p] = params_[track].v[p];
        }
    }
    if (machines_[track] != nullptr) machines_[track]->prepare(effective_[track]);

    // And the sample, if the new machine plays one. The loader's path is in the kit; a
    // track switched to SAMPLE or GRAIN before any card has been read falls back to the
    // placeholder every machine in the pool was given at init.
    perform_dirty_ = true;
}

// A command that writes only the live pattern's steps and lock pool, the undo history or GEN's
// slot (and a lock's sounding copy, an argument the memo compares), or one that plays the
// project live (the second group below): none of the inputs a prepare() reads beyond its parameters (the resident sample, which
// machine a track hosts, the kit, the line input's scale), so the memo stands. Forgetting it on
// one of these re-prepared all eight machines and chains in the edit's block, about 60 KiB of
// code the block otherwise does not run: on the unit, a GEN press or a step tap cost a block
// most of the way to full (docs/BUDGET.md, "GEN off the audio path"). Undo and redo put a
// pattern back and rebuild the scheduler's timing from it (reconfigure), which no prepare reads.
namespace {

bool leaves_prepares(Cmd cmd) {
    switch (cmd) {
        case Cmd::undo_mark:
        case Cmd::undo:
        case Cmd::redo:
        case Cmd::toggle_trig:
        // A lock written or cleared (and a motion-recorded knob is one each detent): the step's
        // bytes, and on the step playing the sounding copy, which the memo compares.
        case Cmd::lock_delta:
        case Cmd::clear_lock:
        case Cmd::lock_range_delta:
        case Cmd::lock_slide:
        case Cmd::step_field_delta:
        case Cmd::record_hit:
        case Cmd::record_length:
        case Cmd::set_step_length:
        case Cmd::euclid:
        case Cmd::mutate:
        case Cmd::generate:
        case Cmd::generate_all:
        // Playing live: notes from the pads, KEYS and MIDI IN; mutes, fills and their slots;
        // the scenes, the morph and the macros, which move what `sounding()` reads and nothing
        // else, so the memo's compare sees them; the performance mixer, throws and repeats; a
        // queued pattern or launch (a pattern switch reads no prepare input); a fader, whose
        // level the chain's memo compares; ENERGY and TRANSPOSE. These are the presses of a
        // performance, each of which re-prepared every track in its block.
        case Cmd::trigger_note:
        case Cmd::release_note:
        case Cmd::set_mute:
        case Cmd::mute_store:
        case Cmd::mute_recall:
        case Cmd::set_fill:
        case Cmd::set_auto_fill:
        case Cmd::scene_select:
        case Cmd::scene_erase:
        case Cmd::set_morph:
        case Cmd::set_macro:
        case Cmd::perf_fx:
        case Cmd::set_throw:
        case Cmd::set_repeat:
        case Cmd::note_repeat:
        case Cmd::step_stutter:
        case Cmd::queue_pattern:
        case Cmd::cancel_queue:
        case Cmd::launch:
        case Cmd::launch_cancel:
        case Cmd::set_track_level:
        case Cmd::set_energy:
        case Cmd::set_transpose:
        // The rest of the pattern edits: ranges, a track's or the pattern's steps, lengths, speeds,
        // play modes, swing and feel, other patterns' slots, EVOLVE's settings and its HOME, the
        // key and scale the notes are read in.
        case Cmd::range_copy:
        case Cmd::range_paste:
        case Cmd::range_erase:
        case Cmd::range_transpose:
        case Cmd::range_nudge:
        case Cmd::track_erase:
        case Cmd::pattern_erase:
        case Cmd::pattern_copy:
        case Cmd::pattern_clear:
        case Cmd::pattern_double:
        case Cmd::set_track_length:
        case Cmd::set_track_speed:
        case Cmd::set_track_play:
        case Cmd::set_track_swing:
        case Cmd::set_pattern_swing:
        case Cmd::set_pattern_feel:
        case Cmd::set_master_length:
        case Cmd::evolve_set:
        case Cmd::evolve_config:
        case Cmd::evolve_keep:
        case Cmd::evolve_home:
        case Cmd::gen_type:
        case Cmd::set_root:
        case Cmd::set_scale:
        // The transport and the tempo: STOP silences voices (Machine::kill_all) and clears the
        // chains' filter state, neither of which a prepare wrote; the tempo reaches a machine
        // through set_tick_frames every block, and SLAP's delay through the chain's mix, which
        // the memo compares.
        case Cmd::play:
        case Cmd::stop:
        case Cmd::restart:
        case Cmd::locate:
        case Cmd::set_tempo:
        case Cmd::set_varispeed:
        // Settings no prepare reads: the click, the count-in, quantize and REC MODE, MIDI's
        // routing, the tempo guard, the KEYS layout.
        case Cmd::set_click:
        case Cmd::count_in:
        case Cmd::set_quantize:
        case Cmd::set_rec_mode:
        case Cmd::set_midi_out:
        case Cmd::set_program_out:
        case Cmd::set_midi_channel:
        case Cmd::set_tempo_guard:
        case Cmd::set_keys_layout:
        // More of a performance: the looper, the kill EQ, LIVE RND, MOVE ALL, the lock, a pin,
        // pad pressure, the sends' and master's bytes (the mixer's, not a track's prepare), the
        // macros' targets, and the line input, whose strip keeps a memo of its own.
        case Cmd::looper:
        case Cmd::eq_kill:
        case Cmd::set_live_rnd:
        case Cmd::set_move_all:
        case Cmd::lock_store:
        case Cmd::lock_tap:
        case Cmd::launch_pin:
        case Cmd::set_pressure:
        case Cmd::set_sends:
        case Cmd::set_master:
        case Cmd::set_loud:
        case Cmd::set_input:
        case Cmd::macro_assign:
        case Cmd::macro_clear:
            return true;
        default:
            return false;
    }
}

// A command that writes one track's sound or kit settings, and nothing another track's prepare
// reads: a factory or user sound, an arp, the kit fields beside the parameters (CHOKE, the
// chorus, WID, SLAP, the LFO's trigger and SLOW, the mod slots, the slice mode). It forgets that
// track's memo alone, as a knob's turn does, since a hidden input of its own may move (a sound
// can switch the machine; SLC moves the slice points a SAMPLE prepare reads).
bool forgets_its_track(Cmd cmd) {
    switch (cmd) {
        case Cmd::set_param:
        case Cmd::sound_preset:
        case Cmd::sound_bytes:
        case Cmd::arp_preset:
        case Cmd::set_arp_ext:
        case Cmd::set_choke:
        case Cmd::set_chorus:
        case Cmd::set_width:
        case Cmd::set_slap:
        case Cmd::set_lfo_trig:
        case Cmd::set_lfo_slow:
        case Cmd::set_mod_slot:
        case Cmd::set_slice_mode:
            return true;
        default:
            return false;
    }
}

}  // namespace

void Engine::apply_commands() {
    Command command;
    // The spec's limit: a burst of edits must not be able to break the deadline.
    for (uint32_t i = 0; i < Commands::kMaxPerBlock; i++) {
        if (!commands_.take(command)) break;
        // A switch's EVOLVE bookkeeping still waiting is finished before any command reads or
        // changes a pattern or EVOLVE (evolve_switch_step).
        evolve_switch_settle();
        // Before apply(), not after: some commands prepare a machine themselves (a machine
        // switch), and that prepare must not be mistaken for one made with today's inputs.
        // Any command but those above (the pattern edits, a performance's presses, the
        // transport and the settings no prepare reads; one track's sound and kit fields forget
        // that track alone), because the inputs a prepare() reads beyond
        // its parameters -- the resident sample, which machine the track hosts, the kit --
        // change only here. A knob's turn (set_param) writes one track's parameter and, on a
        // MIX byte, that track's kit field and the mixer's duck depths, which the chains' memo
        // compares: it forgets that track's memo alone, not all eight. Forgetting all of them
        // made every detent's block prepare every track again, about 60 KiB of cold code.
        if (forgets_its_track(command.cmd)) {
            forget_prepared(int(command.track));
        } else if (!leaves_prepares(command.cmd)) {
            forget_prepared();
        }
        apply(command);
        gen_hand_back(command);
    }
}

// --- prepare only on change -------------------------------------------------------------------
//
// Every sounding track's machine and insert chain used to be prepared every block, and a trig
// prepared its machine once more. Each prepare() is a handful of exp2, exp, tan_pi and float
// divisions (EnvelopeShape::make alone is three of each), all scalar GCC code in either build,
// because only *.ti.c files go to cl6x. Parameters move only on a knob, a lock, a scene or a
// macro, so most blocks were recomputing the numbers they already had. docs/BUDGET.md has what
// it was worth.
//
// Bit-exact by construction: a prepare() is a pure function of its arguments and of state only
// a command changes, and the memo holds the arguments and is cleared by every command.

// --- the shared voice budget ------------------------------------------------------------------

// Before a VA POLY trig on `track`: true if it may go ahead. See kPolyVoiceBudget (engine.hpp).
bool Engine::make_room_for_poly_voice(int track, uint8_t note) {
    // A frozen track's machine plays nothing: it is the loop that sounds (dsp/frozen.hpp). Every
    // note to a machine asks here first, so this is the one place that holds it back.
    if (frozen_[track].on()) return false;
    PolyMachine *target = polys_[track];
    if (target == nullptr) return true;
    // WID as this step sounds it, a lock on it included: the note is laid out at this width.
    target->set_width(width_sanitized(sounding(track).v[kMixWidth]));
    if (!target->would_add_voice(note)) return true;

    // A unison note (WID, core/width.hpp) takes two voices, so it makes room for two. The first
    // decides whether the note plays; past it, the machine steals one of its own if it must.
    const int need = target->voices_per_note();
    for (int k = 0; k < need; k++) {
        int used = 0;
        for (int t = 0; t < kTracks; t++) {
            if (polys_[t] != nullptr) used += polys_[t]->budget_voices();
        }
        if (used + k < poly_budget_) continue;

        // The quietest started voice anywhere, this track included. Ties go to the lowest
        // track, so the choice is deterministic.
        int pick_track = -1;
        int pick_slot = -1;
        float quietest = 0.0f;
        for (int t = 0; t < kTracks; t++) {
            if (polys_[t] == nullptr) continue;
            float level = 0.0f;
            const int slot = polys_[t]->quietest_voice(level);
            if (slot >= 0 && (pick_track < 0 || level < quietest)) {
                pick_track = t;
                pick_slot = slot;
                quietest = level;
            }
        }
        // Everything counted is still waiting: drop this note, or play it with what it has.
        if (pick_track < 0) return k > 0;
        polys_[pick_track]->choke(pick_slot);
    }
    return true;
}

void Engine::sync_widths() {
    for (int t = 0; t < kTracks; t++) {
        if (machines_[t] != nullptr) machines_[t]->set_width(width_sanitized(sounding(t).v[kMixWidth]));
    }
}

// The kit's width, chorus, slap and duck fields into MIX's parameter bytes, after a MIXER turn:
// the base the knobs turn, and the sounding copy unless a lock holds it, as Cmd::set_param does.
void Engine::mix_params_from_kit(int track) {
    for (int k = 0; k < kMixParams; k++) {
        const int p = kMixFirst + k;
        params_[track].v[p] = kit_mix_field(project_.kit.tracks[track], k);
        if ((locked_[track] >> p & 1u) == 0) effective_[track].v[p] = params_[track].v[p];
    }
    perform_dirty_ = true;
    sync_widths();
}

// --- the CPU guard ----------------------------------------------------------------------------

void Engine::run_cpu_guard() {
    // The PREVIOUS block's cost, per mille. Enaga's own unit check app reads it from audio() the
    // same way; core/cpuguard.hpp says why it averages rather than reacting to one block.
    const uint32_t load = enaga::audio_load();
    // And the overruns Enaga counted since the last block (0.6.0): each one was heard as a click.
    // A running count since the app started, so the difference is what is new; unsigned, so a
    // wrap after four billion blocks still subtracts right.
    const uint32_t overruns = enaga::audio_overruns();
    const uint32_t new_overruns = overruns - overruns_seen_;
    overruns_seen_ = overruns;
    const int level = cpu_guard_.update(load, new_overruns);
    if (level != guard_applied_) apply_cpu_guard(level);
    shed_poly_voices();
    run_bench(load, new_overruns);
}

void Engine::run_bench(uint32_t load, uint32_t new_overruns) {
    // BENCH (Engine::bench_arm): a new generation empties the meter when it arms and is
    // acknowledged when it disarms; in between, every block is counted. The meter is written
    // here only, and the acknowledgement is what lets the main context read it.
    const uint32_t g = bench_gen_.load(std::memory_order_acquire);
    if (g != bench_seen_.load(std::memory_order_relaxed)) {
        if ((g & 1u) != 0) bench_meter_.reset();
        bench_seen_.store(g, std::memory_order_release);
        if ((g & 1u) == 0) return;
    }
    if ((g & 1u) != 0) bench_meter_.add(load, guard_applied_, new_overruns);
}

void Engine::apply_cpu_guard(int level) {
    guard_applied_ = level;
    poly_budget_ = CpuGuard::poly_budget(level, kPolyVoiceBudget);
    const int grains = CpuGuard::grain_limit(level, Granular::kPoolSize);
    for (int t = 0; t < kTracks; t++) pool_[t].grain.set_grain_limit(grains);
    status_.cpu_guard.store(uint8_t(level), std::memory_order_relaxed);
}

// While more POLY voices are counted than the budget allows -- the guard has just lowered it --
// choke the quietest started one: the same 64-frame fade a new note past the budget uses, so a
// shed voice is the voice least likely to be heard. One a block, so even a drop of several voices
// spreads its fades over a few milliseconds rather than landing in one.
void Engine::shed_poly_voices() {
    if (poly_budget_ >= kPolyVoiceBudget) return;
    int used = 0;
    for (int t = 0; t < kTracks; t++) {
        if (polys_[t] != nullptr) used += polys_[t]->budget_voices();
    }
    if (used <= poly_budget_) return;
    int pick_track = -1;
    int pick_slot = -1;
    float quietest = 0.0f;
    for (int t = 0; t < kTracks; t++) {
        if (polys_[t] == nullptr) continue;
        float level = 0.0f;
        const int slot = polys_[t]->quietest_voice(level);
        if (slot >= 0 && (pick_track < 0 || level < quietest)) {
            pick_track = t;
            pick_slot = slot;
            quietest = level;
        }
    }
    if (pick_track >= 0) polys_[pick_track]->choke(pick_slot);
}

void Engine::forget_prepared() {
    for (int t = 0; t < kTracks; t++) forget_prepared(t);
    input_prepared_scale_ = -1.0f;
}

void Engine::forget_prepared(int track) {
    if (track < 0 || track >= kTracks) return;
    machine_prepared_for_[track] = nullptr;
    chain_prepared_valid_[track] = false;
}

void Engine::prepare_machine(int track) {
    Machine *machine = machines_[track];
    if (machine == nullptr) return;
    const TrackParams &params = sounding(track);
    // The sound's 16, the ASR and OSC pages' 8 and SCN's 4: a WAVE reads all of them (dsp/track.hpp). The
    // LFO and arp bytes between them are not compared, so turning an LFO knob does not re-prepare
    // a machine.
    static_assert(kOscFirst == kAsrFirst + kAsrParams && kScnEnd == kScnFirst + kScnParams,
                  "ASR and OSC are eight bytes compared as one run, SCN four more; MIX is the chain's");
    if (prepare_memo_ && machine_prepared_for_[track] == machine &&
        same_bytes(machine_prepared_[track].v, params.v, kParams) &&
        same_bytes(machine_prepared_[track].v + kAsrFirst, params.v + kAsrFirst,
                   kAsrParams + kOscParams) &&
        same_bytes(machine_prepared_[track].v + kScnFirst, params.v + kScnFirst, kScnParams)) {
        return;
    }
    machine->prepare(params);
    machine_prepared_[track] = params;
    machine_prepared_for_[track] = machine;
}

void Engine::prepare_chain(int track) {
    const TrackParams &params = sounding(track);
    // The mixer's MUTE BUS scales every fader (core/perffx.hpp); 1 leaves the fader as set, so
    // a dry plan prepares exactly what it did before.
    ChainMix mix = mix_[track];
    mix.level *= perf_plan_.tracks;
    // MIX (WID CHO SLP DCK) from the sounding bytes, so a lock, a scene or a macro on one is
    // heard; unmoved they are the kit's fields (mix_params_from_kit).
    // Send C, the chorus.
    mix.chorus = float(chorus_send_sanitized(params.v[kMixChorus])) * (1.0f / float(kChorusSendMax));
    // WID on a mono track widens its highs in the chain; a POLY track's WID is its voices', a
    // GRAIN track's its grains' (machine_plays_width) and a SAMPLE track's playing a stereo file
    // the file's own side (Sampler::stereo).
    if (machines_[track] != nullptr) machines_[track]->set_width(width_sanitized(params.v[kMixWidth]));
    const bool plays_width = machine_plays_width(machine_id_[track]) ||
                             (machines_[track] != nullptr && machines_[track]->stereo());
    mix.width = plays_width
                    ? 0.0f
                    : float(width_sanitized(params.v[kMixWidth])) * (1.0f / float(kWidthMax));
    // DCK, in percent as the kit holds it; the source track never ducks under itself.
    const uint8_t depth = params.v[kMixDuck];
    mix.duck = track == duck_source_ ? 0.0f
                                     : float(depth > kDuckDepthMax ? kDuckDepthMax : depth) / 100.0f;
    // SLAP: its level from the bytes, the other three the kit's, the division at the tempo. Off,
    // the chain reads none of the other three, so they stay 0: a tempo change then does not
    // prepare the chain again.
    const KitTrack &kt = project_.kit.tracks[track];
    mix.slap = float(slap_sanitized(params.v[kMixSlap])) * (1.0f / float(kSlapMax));
    mix.slap_frames = 0.0f;
    mix.slap_feedback = 0.0f;
    mix.slap_tone_hz = 0.0f;
    if (mix.slap > 0.0f) {
        mix.slap_frames = float(kSlapTicks[slap_time_sanitized(kt.slap_time)]) * samples_per_tick_;
        mix.slap_feedback = float(slap_sanitized(kt.slap_feedback)) * (InsertChain::kSlapFeedbackMax / float(kSlapMax));
        mix.slap_tone_hz = kSlapToneLowHz * enaga::dsp::exp2(float(slap_sanitized(kt.slap_tone)) * (kSlapToneOctaves / float(kSlapMax)));
    }
    // A VA or WAVE track's chain is TON alone (D8): its FLTR page is the machine's filter.
    const bool tone = machine_has_voice_filter(machine_id(track));
    if (prepare_memo_ && chain_prepared_valid_[track] && chain_prepared_tone_[track] == tone &&
        chain_prepared_mix_[track].level == mix.level &&
        chain_prepared_mix_[track].duck == mix.duck &&
        chain_prepared_mix_[track].chorus == mix.chorus &&
        chain_prepared_mix_[track].width == mix.width &&
        chain_prepared_mix_[track].slap == mix.slap &&
        chain_prepared_mix_[track].slap_frames == mix.slap_frames &&
        chain_prepared_mix_[track].slap_feedback == mix.slap_feedback &&
        chain_prepared_mix_[track].slap_tone_hz == mix.slap_tone_hz &&
        same_bytes(chain_prepared_[track].v, params.v, kParams)) {
        return;
    }
    mixer_.chain(track).prepare(params, mix, tone, tone);   // a synth's clips: block its DC
    chain_prepared_[track] = params;
    chain_prepared_mix_[track] = mix;
    chain_prepared_valid_[track] = true;
    chain_prepared_tone_[track] = tone;
}

// The line input's strip as an insert chain: TON alone (D8, the chain's `tone` mode, so drive is
// off and the filter is one knob, flat at 64), PAN, the delay and reverb sends from the same
// slots a track's are read from, and the fader, the duck and the chorus in the ChainMix. Only
// when a byte or the MUTE BUS moved: the tone's exp2 and the pan's sine are not per block work.
void Engine::prepare_input(bool on) {
    const uint8_t *bytes = project_.settings.input;
    const float scale = on ? perf_plan_.tracks : 0.0f;
    if (prepare_memo_ && input_prepared_on_ == on && input_prepared_scale_ == scale &&
        same_bytes(input_prepared_, bytes, int(sizeof input_prepared_))) {
        return;
    }
    TrackParams params{};
    const int fltr = page_first(Page::fltr);
    const int fx = page_first(Page::fx);
    params.v[fltr + 1] = bytes[int(InputField::tone)];
    params.v[fx + 1] = bytes[int(InputField::pan)];
    params.v[fx + 2] = bytes[int(InputField::delay)];
    params.v[fx + 3] = bytes[int(InputField::reverb)];
    // The fader: square law on the byte over kInputLevelUnity, so 100 is 0 dB, 127 about +4 dB
    // and the bottom of the travel thins out as a fader's does.
    const float u = float(bytes[int(InputField::level)]) * (1.0f / float(kInputLevelUnity));
    ChainMix mix;
    mix.level = u * u * scale;
    const uint8_t depth = bytes[int(InputField::duck)];
    mix.duck = float(depth > kDuckDepthMax ? kDuckDepthMax : depth) / 100.0f;
    mix.chorus = float(bytes[int(InputField::chorus)] > 127 ? 127 : bytes[int(InputField::chorus)]) *
                 (1.0f / 127.0f);
    mixer_.input_chain().prepare(params, mix, true);
    __builtin_memcpy(input_prepared_, bytes, sizeof input_prepared_);
    input_prepared_scale_ = scale;
    input_prepared_on_ = on;
}

void Engine::run_input(const float *in, uint32_t frames) {
    const bool on = project_.settings.input[int(InputField::on)] != 0;
    if (!on && !input_live_) return;
    if (on && !input_live_) {
        // From rest: no filter state from the last time, and the gain ramps from 0, so turning
        // the input on fades it in over one block instead of clicking.
        mixer_.input_chain().reset();
        input_prepared_scale_ = -1.0f;
        input_live_ = true;
    }
    // Off: one more block, prepared at level 0, so the ramp takes it down to silence.
    prepare_input(on);
    if (in != nullptr) mixer_.add_input(in, int(frames));
    if (!on) input_live_ = false;
}

void Engine::apply(const Command &command) {
    // REFUSED, not clamped. These used to fall back to 0, so a command naming track 9 edited
    // track 1 and step 64 edited step 1 -- a UI bug would corrupt a pattern silently, where
    // every other out-of-range field in this function refuses and counts (queue_pattern,
    // set_sample, macro_assign, the param guards). A refusal the screen can show is recoverable;
    // an edit on the wrong step is someone's pattern.
    if (command.track >= kTracks || command.step >= kStepsPerTrack) {
        status_.bump_refused();
        return;
    }
    const int track = int(command.track);
    const int step = int(command.step);
    if (launch_refuses(command, track)) return;

    // Every command belongs to exactly one family below; the first that knows it applies
    // it. The order is only the likeliest first (an encoder sweep is set_param or a delta).
    // Cmd::none and an unknown value fall through all of them and do nothing, as before.
    const bool handled = apply_sound(command, track, step) ||
                         apply_step_edit(command, track, step) ||
                         apply_perform(command, track, step) ||
                         apply_notes(command, track, step) ||
                         apply_mixer(command, track, step) ||
                         apply_track_timing(command, track, step) ||
                         apply_bulk_edit(command, track, step) ||
                         apply_transport(command, track, step) ||
                         apply_arrangement(command, track, step) ||
                         apply_project(command, track, step) ||
                         apply_samples(command, track, step) ||
                         apply_capture(command, track, step);
    (void)handled;
}

// A track's sound: its parameters, presets, LFO TRIG, MOD slots, slices and machine.
bool Engine::apply_sound(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::set_param:
            if (track_param_real(command.a)) {
                uint8_t value = command.b;
                if (command.c == kSemitoneFlag && tune_param(machine_id_[track]) == command.a) {
                    value = tune_step(machine_id_[track], params_[track].v[command.a],
                                      int(int8_t(command.b)));
                } else if (command.c == kDeltaFlag || command.c == kSemitoneFlag) {
                    const int next = int(params_[track].v[command.a]) + int(int8_t(command.b));
                    value = uint8_t(next < 0 ? 0 : (next > 127 ? 127 : next));
                }
                // WAV and DST stop at their last shape and destination (core/project.hpp).
                const uint8_t top = kit_param_max(machine_id_[track], command.a);
                value = value > top ? top : value;
                params_[track].v[command.a] = clamp_7bit(value);
                // `performed_` is built FROM `params_`, and the per-block copy in process()
                // writes it over every unlocked parameter of `effective_`. So a kit change that
                // does not set this flag is reverted within the same block: `apply_performance`
                // returns early, `performed_` still holds the old value, and the copy puts it
                // back. Turning a knob in EDIT mode was inaudible until some unrelated
                // performance control happened to set the flag.
                perform_dirty_ = true;
                // Mirror into the effective set as well, so the turn is heard in THIS block even
                // before the copy runs. The next step rebuilds effective_ from the kit anyway,
                // so a lock on this parameter still wins from then on.
                effective_[track].v[command.a] = clamp_7bit(value);
                // MIX's bytes are the kit's width, chorus, slap and duck fields as well.
                if (command.a >= kMixFirst) {
                    kit_mix_from_param(project_.kit.tracks[track], command.a, params_[track].v[command.a]);
                    if (command.a == kMixDuck) apply_duck();
                }
            }
            break;

        case Cmd::sound_preset: {
            // core/sounds.hpp. Main context picks, the audio side writes, as for set_param --
            // into the kit's copy here, mirrored into effective_ so the sound changes in this
            // block, with perform_dirty_ so the per-block copy does not put the old one back.
            if (command.b == kSoundPresetKeep) {
                sound_back_ = params_[track];
                sound_back_track_ = track;
                sound_back_machine_ = machine_id_[track];
                sound_back_extras_ = user_sound_extras_of(project_.kit.tracks[track]);
                sound_back_all_ = false;
                break;
            }
            if (command.b == kSoundPresetBack && sound_back_track_ == track &&
                machine_id_[track] != sound_back_machine_) {
                // A paste switched the machine since the list opened: switch it back. The
                // paste wrote every parameter, so everything is put back below.
                switch_machine(track, sound_back_machine_);
                sound_back_all_ = true;
            }
            const uint8_t machine = machine_id_[track];
            uint8_t *bytes = params_[track].v;
            if (command.b == kSoundPresetBack) {
                if (sound_back_track_ != track) {
                    status_.bump_refused();
                    break;
                }
                // After a user sound or a paste, which write every parameter and the LFO and
                // ARP pages' kit settings (Cmd::sound_bytes), all of it goes back. After factory
                // sounds only, just the bytes they write: a pan move made meanwhile is the
                // user's and stays.
                const uint64_t factory = sound_preset_writes(machine);
                for (int p = 0; p < kTrackParams; p++) {
                    if (sound_back_all_ || (factory >> p & 1u) != 0) bytes[p] = sound_back_.v[p];
                }
                if (sound_back_all_) {
                    KitTrack &kit = project_.kit.tracks[track];
                    kit.lfo_trig = sound_back_extras_.lfo_trig;
                    for (int m = 0; m < kModSlots; m++) kit.mod[m] = sound_back_extras_.mod[m];
                    kit.arp = sound_back_extras_.arp;
                    lfo_[track].rest();          // as Cmd::set_lfo_trig
                }
            } else if (command.a != machine || !sound_preset_apply(machine, command.b, bytes)) {
                // Picked for a machine the track no longer hosts, or no such preset.
                status_.bump_refused();
                break;
            }
            const uint64_t locked = locked_[track];
            for (int p = 0; p < kTrackParams; p++) {
                // A lock on the current step still wins until the next step, as for a knob.
                if ((locked >> p & 1u) == 0) effective_[track].v[p] = bytes[p];
            }
            perform_dirty_ = true;
            break;
        }

        case Cmd::sound_bytes: {
            // core/usersounds.hpp: a saved or copied sound, eight bytes at a time, written as
            // sound_preset writes a factory one -- every parameter a sound owns, into the kit
            // and, where no lock holds them, effective_. Its kit settings follow by their own
            // commands (set_lfo_trig, set_mod_slot, set_arp_ext).
            const uint8_t machine = machine_id_[track];
            if (command.a != machine || !user_sounds_supported(machine)) {
                status_.bump_refused();
                break;
            }
            const uint8_t bytes[8] = {command.b, command.c, command.d, command.e,
                                      uint8_t(command.u), uint8_t(command.u >> 8),
                                      uint8_t(command.u >> 16), uint8_t(command.u >> 24)};
            const uint64_t locked = locked_[track];
            for (int i = 0; i < 8; i++) {
                const int p = int(command.step) + i;
                if (p >= kTrackParams || !user_sound_owns(machine, p)) continue;
                const uint8_t top = kit_param_max(machine_id_[track], p);
                params_[track].v[p] = bytes[i] > top ? top : bytes[i];
                if ((locked >> p & 1u) == 0) effective_[track].v[p] = params_[track].v[p];
            }
            if (sound_back_track_ == track) sound_back_all_ = true;   // AS WAS puts it all back
            perform_dirty_ = true;
            break;
        }

        case Cmd::arp_preset: {
            // core/arppresets.hpp, as sound_preset: the four ARP bytes into the kit and, where no
            // lock holds them, effective_; the kit's arp settings beside them.
            uint8_t *bytes = &params_[track].v[kArpFirst];
            KitArp &ext = project_.kit.tracks[track].arp;
            if (command.b == kSoundPresetKeep) {
                for (int i = 0; i < kArpBytes; i++) arp_back_[i] = bytes[i];
                arp_back_ext_ = ext;
                arp_back_track_ = track;
                break;
            }
            if (command.b == kSoundPresetBack) {
                if (arp_back_track_ != track) {
                    status_.bump_refused();
                    break;
                }
                for (int i = 0; i < kArpBytes; i++) bytes[i] = arp_back_[i];
                ext = arp_back_ext_;
            } else if (!arp_preset_apply(command.b, bytes, ext)) {
                status_.bump_refused();
                break;
            }
            const uint64_t locked = locked_[track];
            for (int p = kArpFirst; p < kArpFirst + kArpBytes; p++) {
                if ((locked >> p & 1u) == 0) effective_[track].v[p] = params_[track].v[p];
            }
            perform_dirty_ = true;
            break;
        }

        case Cmd::set_arp_ext:
            // A held run picks a new VAR up at its next tick (arp_follow); RHYTHM, ACCENT and
            // RATCHET are read hit by hit.
            arp_ext_set(project_.kit.tracks[track].arp, command.a, command.b);
            break;

        case Cmd::set_lfo_slow:
            // LFO SLOW (KitTrack::lfo_slow): run_lfos remakes the settings on its next block.
            project_.kit.tracks[track].lfo_slow = lfo_slow_sanitized(command.a);
            break;

        case Cmd::set_lfo_trig: {
            // LFO TRIG (KitTrack::lfo_trig): the next note starts the cycle; a change to FREE
            // carries on from wherever the cycle is.
            project_.kit.tracks[track].lfo_trig =
                command.a < kLfoTrigs ? command.a : kLfoTrigFree;
            lfo_[track].rest();          // a new ONE-SHOT waits for its first note, at rest
            break;
        }

        case Cmd::set_mod_slot: {
            if (command.a >= kModSlots) break;
            project_.kit.tracks[track].mod[command.a] =
                mod_slot_sanitized(command.b, command.c, command.d);
            break;
        }

        case Cmd::zone_set:
            // ZONES (app/ui_zones.hpp): the kit's record is already written by the main context,
            // which owns the zone list; the sampler takes the one field. A track not on SAMPLE
            // keeps it for when it is: the sampler is there either way.
            if (command.track < kTracks && command.a < uint8_t(ZoneField::count)) {
                pool_[command.track].sampler.set_zone_field(int(command.step),
                                                            ZoneField(command.a), command.u);
            }
            break;

        case Cmd::set_choke: {
            const uint8_t now = project_.kit.tracks[track].choke;
            const uint8_t next = now >= kChokeGroups ? uint8_t(0) : uint8_t(now + 1);
            project_.kit.tracks[track].choke =
                command.c == 1 ? next : choke_group_sanitized(command.a);
            break;
        }

        case Cmd::set_chorus: {
            if (command.c == 1) {
                uint8_t &send = project_.kit.tracks[track].chorus;
                send = send == 0 ? kChorusSendToggle : uint8_t(0);
                mix_params_from_kit(track);
                break;
            }
            const int next = int(project_.kit.tracks[track].chorus) + int(int8_t(command.b));
            project_.kit.tracks[track].chorus =
                uint8_t(next < 0 ? 0 : (next > int(kChorusSendMax) ? int(kChorusSendMax) : next));
            mix_params_from_kit(track);
            break;
        }

        case Cmd::set_slap: {
            // a: which of the four (0 level, 1 time, 2 feedback, 3 tone); b: an int8 delta, or
            // c = 1: a push, level OFF to kSlapToggle and back, time one division on round.
            KitTrack &kt = project_.kit.tracks[track];
            uint8_t *field = command.a == 0 ? &kt.slap
                             : command.a == 1 ? &kt.slap_time
                             : command.a == 2 ? &kt.slap_feedback
                                              : &kt.slap_tone;
            const int top = command.a == 1 ? kSlapDivisions - 1 : int(kSlapMax);
            if (command.c == 1) {
                if (command.a == 0) *field = *field == 0 ? kSlapToggle : uint8_t(0);
                else if (command.a == 1) *field = uint8_t(*field >= top ? 0 : *field + 1);
            } else {
                const int next = int(*field) + int(int8_t(command.b));
                *field = uint8_t(next < 0 ? 0 : (next > top ? top : next));
            }
            if (command.a == 0) mix_params_from_kit(track);
            break;
        }

        case Cmd::set_width: {
            uint8_t &width = project_.kit.tracks[track].width;
            if (command.c == 1) {
                // A push: OFF, SPREAD at kWidthSpreadStep, UNISON at kWidthUnisonStep, OFF.
                width = width < kWidthSpreadStep ? kWidthSpreadStep
                                                 : (width < kWidthUnisonStep ? kWidthUnisonStep : 0);
            } else {
                const int next = int(width) + int(int8_t(command.b));
                width = uint8_t(next < 0 ? 0 : (next > int(kWidthMax) ? int(kWidthMax) : next));
            }
            mix_params_from_kit(track);
            break;
        }

        case Cmd::set_pressure:
            mod_pressure_[track] = float(command.a > 127 ? 127 : command.a) * (1.0f / 127.0f);
            break;

        case Cmd::set_slice_mode: {
            const uint8_t mode = command.a == kSliceAuto || command.a == kSliceMan ? command.a
                                                                                : kSliceEqual;
            project_.kit.tracks[track].slice_mode = mode;
            apply_slices(track);
            break;
        }

        case Cmd::slice_man_point: {
            KitSliceMan &man = project_.kit.tracks[track].slice_man;
            if (command.step >= kSliceManMax) break;
            man.at[command.step] = command.u;
            apply_slices(track);
            break;
        }

        case Cmd::slice_man_count: {
            KitSliceMan &man = project_.kit.tracks[track].slice_man;
            man.count = command.a > kSliceManMax ? uint8_t(kSliceManMax) : command.a;
            man.file_frames = command.u;
            for (int i = man.count; i < kSliceManMax; i++) man.at[i] = 0;
            apply_slices(track);
            break;
        }

        case Cmd::set_machine: {
            if (command.a >= uint8_t(MachineId::count)) {
                status_.bump_refused();
                break;
            }
            if (machine_id_[track] == command.a) break;      // already hosting it
            switch_machine(track, command.a);
            break;
        }

        default:
            return false;
    }
    return true;
}

// One step: trigs, locks, ranges, slides, its fields, live-recorded hits, Euclid.
bool Engine::apply_step_edit(const Command &command, int track, int step) {
    switch (command.cmd) {
        case Cmd::toggle_trig: {
            // a = 2: hold FILL + tap a STEP (backlog [5]). A trig whose condition is FILL comes
            // off; anything else becomes a trig with COND FILL, so a fill is one tap to write.
            if (command.a == 2) {
                Step &s = live().tracks[track].steps[step];
                const bool is_fill = (s.flags & kStepTrig) != 0 &&
                                     condition_kind(s.condition) == Condition::FILL;
                if (is_fill) {
                    s.flags = uint8_t(s.flags & ~kStepTrig);
                    s.condition = condition_pack(Condition::NONE);
                } else {
                    s.flags = uint8_t((s.flags | kStepTrig) & ~kStepTrigless);
                    s.condition = condition_pack(Condition::FILL);
                    if (s.velocity == 0) s.velocity = 100;
                    if (!length_valid(s.length)) s.length = 8;
                }
                break;
            }
            // a selects which bit: the trig, or the trigless bit that applies a step's locks
            // without sounding a note. They are mutually exclusive -- a step that is both would
            // be a trig, so letting both bits stand would make the trigless flag look broken.
            Step &s = live().tracks[track].steps[step];
            const uint8_t bit = command.a ? uint8_t(kStepTrigless) : uint8_t(kStepTrig);
            const uint8_t other = command.a ? uint8_t(kStepTrig) : uint8_t(kStepTrigless);
            const int flags = (int(s.flags) ^ int(bit)) & ~int(other);
            s.flags = uint8_t(flags);
            if ((s.flags & kStepTrig) && s.velocity == 0) s.velocity = 100;
            if ((s.flags & kStepTrig) && !length_valid(s.length)) s.length = 8;
            break;
        }

        case Cmd::clear_lock:
            // The whole parameter: its value, its slide and its random range (hold STEP + push).
            pattern_clear_param(live(), track, step, command.a);
            break;

        case Cmd::lock_range_delta: {
            if (!track_param_real(command.a)) break;
            const int width =
                int(pattern_get_range(live(), track, step, command.a)) + int(int8_t(command.b));
            const uint8_t wanted = uint8_t(width < 0 ? 0 : (width > 127 ? 127 : width));
            if (!pattern_set_range(live(), track, step, command.a, wanted)) {
                pattern_compact_locks(live());   // as lock_delta: abandoned slots first
                if (!pattern_set_range(live(), track, step, command.a, wanted)) {
                    status_.bump_refused();
                }
            }
            break;
        }

        case Cmd::lock_slide: {
            if (!track_param_real(command.a)) break;
            const uint8_t param = command.a;
            uint8_t value = 0;
            if (!pattern_get_lock(live(), track, step, param, value)) {
                // Nothing to glide from yet: lock the kit value, which is what the step plays.
                if (!pattern_set_lock(live(), track, step, param, params_[track].v[param])) {
                    pattern_compact_locks(live());
                    if (!pattern_set_lock(live(), track, step, param, params_[track].v[param])) {
                        status_.bump_refused();
                        break;
                    }
                }
            }
            pattern_set_slide(live(), track, step, param,
                              !pattern_get_slide(live(), track, step, param));
            break;
        }

        case Cmd::step_field_delta:
            if (command.a < uint8_t(StepField::count)) {
                Step &s = live().tracks[track].steps[step];
                const int was = int(s.note);
                step_field_apply(s, StepField(command.a), int(int8_t(command.b)));
                // NOTE moves a chord played into the step with it (core/stepnotes.hpp).
                step_shift_extra_notes(live(), track, step, int(s.note) - was);
            }
            break;

        case Cmd::lock_delta: {
            if (!track_param_real(command.a)) break;
            const uint8_t param = command.a;

            // The base is the step's own lock if it has one, and the kit value if it does not --
            // so the first click of an encoder on an unlocked step moves away from what you are
            // currently hearing rather than from zero.
            uint8_t base = params_[track].v[param];
            pattern_get_lock(live(), track, step, param, base);
            uint8_t value = command.c == kSemitoneFlag && tune_param(machine_id_[track]) == param
                                      ? tune_step(machine_id_[track], base, int(int8_t(command.b)))
                                      : clamp_7bit(int(base) + int(int8_t(command.b)));
            const uint8_t top = kit_param_max(machine_id_[track], param);
            if (value > top) value = top;          // WAV and DST stop at their last one

            if (!pattern_set_lock(live(), track, step, param, value)) {
                // "Full" usually means slots abandoned by relocation rather than 1,024 real
                // locks: growing a step's run moves it to the top of the pool and leaves the old
                // one behind (core/pattern.hpp). Compacting reclaims those, so try once more
                // before refusing -- otherwise locks start failing long before the pool is
                // actually full, and an undo level gets burned on an edit that did nothing.
                pattern_compact_locks(live());
                if (!pattern_set_lock(live(), track, step, param, value)) {
                    status_.bump_refused();  // genuinely full; saying nothing would be a lie
                    break;
                }
            }

            // Heard immediately if this is the step that is playing. Without this a
            // motion-recorded knob is silent until the next pass of the loop, because fire()
            // built this track's effective parameters for the current step before the lock
            // existed -- which would read as "motion recording does nothing".
            if (scheduler_.playhead(track) == uint8_t(step)) {
                effective_[track].v[param] = value;
                // And mark it LOCKED, or the per-block copy in process() -- which rewrites every
                // parameter this mask does not claim -- undoes the line above before a sample is
                // rendered, leaving exactly the silence the comment says it prevents. fire()
                // rebuilds the mask for the next step, so this only has to hold until then.
                locked_[track] = locked_[track] | (uint64_t(1) << param);
            }
            break;
        }

        case Cmd::record_hit: {
            // The step and the micro-timing were resolved in the main context by core/record,
            // from the clock state at the moment the hit arrived. Nothing here re-decides them.
            // `d` is how the note meets what the step holds (RecWrite, app/commands.hpp).
            Step &s = live().tracks[track].steps[step];
            const uint8_t note = clamp_7bit(command.a);
            const uint8_t velocity =
                uint8_t(command.b < 1 ? 1 : (command.b > 127 ? 127 : command.b));
            const bool on = (s.flags & kStepTrig) != 0;
            if (command.d == uint8_t(RecWrite::join) && on) {
                // Another note of a chord on a step that already plays: it joins, and the
                // step's note, LEN and micro stay. The loudest note sets the velocity, and the
                // same note again is played again, so its velocity is the new one.
                NoteAdd added = step_add_note(live(), track, step, note);
                if (added == NoteAdd::full && s.lock_count < kLocksPerStep) {
                    pattern_compact_locks(live());     // abandoned slots, as lock_delta does
                    added = step_add_note(live(), track, step, note);
                }
                if (added == NoteAdd::full) {
                    status_.bump_refused();            // six notes, or no lock slot left
                    break;
                }
                s.velocity = added == NoteAdd::present
                                 ? velocity
                                 : (velocity > s.velocity ? velocity : s.velocity);
                // A held NOTE RPT pad joining the chord makes the step roll, as it does on a
                // step it takes over (below): the roll is what was played.
                if (command.e != 0) s.ratchet = command.e;
                break;
            }
            const int flags = (int(s.flags) | int(kStepTrig)) & ~int(kStepTrigless);
            s.flags = uint8_t(flags);
            s.note = note;
            s.velocity = velocity;
            s.micro = int8_t(command.c);
            if (!length_valid(s.length)) s.length = 8;
            // A note repeat recorded (CyDrums P3): the roll, at its rate, for the LEN its pad's
            // release gives (Cmd::record_length). 0 leaves the step's ratchet as it was.
            if (command.e != 0) s.ratchet = command.e;
            if (command.d != uint8_t(RecWrite::note)) {
                // A chord track's first note of a pass on this step: what was played is what
                // the step holds, so the notes and the chord type that were there go. (A join
                // onto a step that was off lands here too, and starts the chord.)
                step_clear_extra_notes(live(), track, step);
                s.chord = 0;
            }
            // The step's locks are deliberately left alone. Overdubbing onto a programmed part
            // should keep the sound it was programmed with; a hit replaces the note, not the
            // step's whole character.
            break;
        }

        case Cmd::record_length: {
            // The key that recorded this step came up. Only if the step still holds that note:
            // a later hit landing on the same step has replaced it, and its own key decides.
            // On a chord any of its notes counts, and the last key up gives the chord its LEN.
            Step &s = live().tracks[track].steps[step];
            if ((s.flags & kStepTrig) != 0 && step_has_note(live(), track, step, command.a) &&
                length_valid(command.b)) {
                s.length = command.b;
            }
            break;
        }

        case Cmd::set_step_length: {
            Step &s = live().tracks[track].steps[step];
            if ((s.flags & kStepTrig) != 0 && length_valid(command.a)) s.length = command.a;
            break;
        }

        case Cmd::euclid:
            // The whole track's rhythm, from hits, a cycle and a rotation. core/mutate clamps
            // all three, so an encoder cannot ask for anything it has to refuse -- but a
            // generate that produced what was already there is still worth reporting, so the UI
            // does not spend an undo level on it.
            if (!euclid_generate(live(), track, int(command.a), int(command.b),
                                 int(int8_t(command.c)))) {
                status_.bump_refused();
            }
            break;

        default:
            return false;
    }
    return true;
}

// The performance layer (M5): FILL, MUTATE, scenes, morph, macros, mute states, throws,
// repeat, the performance mixer and the looper.
bool Engine::apply_perform(const Command &command, int track, int step) {
    switch (command.cmd) {
        case Cmd::set_fill:
            // The pad. Auto-fill ORs into this per bar in resolve_tick, so holding FILL during
            // an auto-fill bar is not a contradiction.
            fill_held_ = command.a != 0;
            moves_fill_ = false;   // the hand takes FILL from a PERF lane move (core/perflane.hpp)
            // Also applied here, because resolve_tick is the only other place that sets it and
            // it does not run with the clock stopped. Without this, holding FILL while stopped
            // would do nothing and the pad would look broken.
            perform_.fill = fill_held_;
            break;

        case Cmd::mutate: {
            const int count = command.c == 0 ? kStepsPerTrack : int(command.c);
            if (!mutate_apply(live(), track, step, count, Mutation(command.a), command.u,
                              int(command.b))) {
                // Nothing changed, which is worth saying: the UI should not spend an undo level
                // on an edit that did nothing, and a press that looks like it did nothing had
                // better say so.
                status_.bump_refused();
                status_.bump_mutate_unchanged();
            }
            break;
        }

        case Cmd::generate: {
            // The track's TYPE: the user's, or the machine's while none is chosen. Written in
            // the main context when it could be (gen_write).
            const GenSettings settings = GenSettings::make(int(command.a), int(command.b),
                                                           int(command.c), int(command.d));
            if (gen_write(command, track, settings) == 0) {
                status_.bump_refused();
                status_.bump_mutate_unchanged();
            }
            break;
        }

        case Cmd::generate_all: {
            // GEN ALL (Fable review, 2026-11-29, proposal 3): an idea on every track from one
            // press. A muted track is left as it is -- muting is how a player says "not this
            // one" -- and so is a lane playing another pattern's part, which takes no edit
            // (launch_refuses); the rest of the pattern still gets its parts.
            const GenSettings settings = GenSettings::make(int(command.a), int(command.b),
                                                           int(command.c), int(command.d));
            if (gen_write(command, track, settings) == 0) status_.bump_refused();
            break;
        }

        case Cmd::gen_type:
            project_.settings.gen_type[track] =
                command.a <= uint8_t(GenType::count) ? command.a : kGenTypeMachine;
            break;

        // --- EVOLVE (core/evolve.hpp) ---
        case Cmd::evolve_set:
            evolve_set(evolve_[track], live(), track, int(command.a));
            evolve_to_settings();
            break;

        case Cmd::evolve_config:
            evolve_mode_ = command.a < uint8_t(EvolveMode::count) ? EvolveMode(command.a)
                                                                 : EvolveMode::orbit;
            evolve_kind_ = command.b < uint8_t(Mutation::count) ? Mutation(command.b)
                                                               : Mutation::velocity;
            evolve_amount_ = command.c > 100 ? uint8_t(100) : command.c;
            evolve_to_settings();
            break;

        case Cmd::evolve_keep:
            evolve_keep(evolve_[track]);
            evolve_to_settings();
            break;

        case Cmd::evolve_home:
            if (evolve_home(evolve_[track], live(), track)) status_.bump_evolve_turns();
            evolve_to_settings();
            break;

        case Cmd::scene_capture:
            if (command.a < kScenes) {
                // The kit as it is NOW, which means refreshing it from `params_` first.
                //
                // `project_.kit` is only written by `Cmd::kit_store`, and only a save (of the
                // project or of a kit) posts that -- while a knob turn writes `params_`. So a
                // capture read the kit
                // as of the last SAVE: pressing OK in PERFORM stored the sound the project had
                // when it was last written, not the sound in the room. Found independently by
                // two reviews, from opposite directions, and the comment that used to be here
                // claimed the opposite ("a capture takes the CURRENT kit").
                kit_from_params();

                // From the KIT, not from `performed_`: a scene is a sound to come back to, and
                // capturing the morph's own output would fold the performance into the thing
                // being performed.
                if (command.b != 0) scene_capture_track(scenes_.scenes[command.a], project_.kit,
                                                        track);
                else {
                    scene_capture(scenes_.scenes[command.a], project_.kit);
                    // A whole capture is the whole sound, so the master EQ's knobs too (not
                    // its kill switches, which are a hand on the panel). A one-track capture
                    // leaves the EQ out: it is not that track's.
                    scene_capture_master(scenes_.scenes[command.a],
                                         &project_.settings.master[kMasterEqFirst]);
                }
                perform_dirty_ = true;
            }
            break;

        case Cmd::scene_erase:
            if (command.a < kScenes) {
                scene_erase(scenes_.scenes[command.a]);
                perform_dirty_ = true;
            }
            break;

        case Cmd::scene_select:
            if (command.b < kScenes) {
                if (command.a == 0) scene_a_ = command.b;
                else scene_b_ = command.b;
                // And the project's copy, which is what a save writes.
                project_.settings.scene_a = scene_a_;
                project_.settings.scene_b = scene_b_;
                perform_dirty_ = true;
            }
            break;

        case Cmd::set_morph:
            // The hand takes over from a section's ride, as a knob does from a scene, and from a
            // PERF lane move's (core/perflane.hpp).
            morph_ride_stop();
            moves_ramp_[kPerfLaneRampMorph].on = false;
            morph_ = uint16_t(command.u > kMorphScale ? kMorphScale : command.u);
            perform_dirty_ = true;
            break;

        case Cmd::set_move_all: {
            const int8_t amount = all_turn(int8_t(command.b), 0);   // held to the range
            if (command.a == 0) {
                rel_all_ = amount;
                perform_dirty_ = true;
            } else if (command.a == 1) {
                len_all_ = amount;                                 // read by fire(), per trig
            }
            break;
        }

        case Cmd::set_live_rnd:
            // Read by the scheduler on the next tick: an armed track jumps to its random block
            // at the next slot, and OFF puts every slot back on its own step.
            perform_.rnd_unit = live_rnd_turn(command.a, 0);          // held to OFF .. RND16
            perform_.rnd_armed = command.b;
            break;

        case Cmd::set_energy:
            // Read by the scheduler on the next tick: a thinned hit drops, a ghost comes in.
            perform_.energy = energy_turn(int8_t(command.a), 0);    // held to the range
            moves_ramp_[kPerfLaneRampEnergy].on = false;            // the hand wins
            break;

        case Cmd::set_transpose:
            // Heard from the next note: a note already sounding keeps its pitch, as a key
            // change on a keyboard leaves the held keys alone.
            transpose_ = transpose_turn(int8_t(command.a), 0);      // held to the range
            transpose_semis_ = command.b != 0;
            break;

        case Cmd::set_varispeed:
            // The pitch half. The clock is the main context's (app/ has set Enaga's tempo); the
            // machines take the semitones on the next run_lfos, and the delay's beat follows the
            // clock from apply_mixer_bytes.
            vari_tenths_ = vari_turn(int8_t(command.a), 0);         // held to the range
            vari_semis_ = vari_semis(vari_tenths_);
            vari_inv_ratio_ = vari_ratio(int8_t(-vari_tenths_));
            apply_mixer_bytes();
            break;

        case Cmd::set_macro:
            if (command.a < kMacros) {
                macro_position_[command.a] = command.b > 127 ? uint8_t(127) : command.b;
                moves_ramp_[kPerfLaneRampMacro + command.a].on = false;   // the hand wins
                perform_dirty_ = true;
            }
            break;

        case Cmd::macro_assign:
            // `b` past the track parameters names a master EQ band: kTrackParams + 0-2. One in the hole
            // between OSC and SCN names nothing.
            // The track byte cannot carry it -- every command naming track 8 is refused at the top.
            if (command.a >= kMacros || command.b >= kTrackParams + kMasterBands ||
                (command.b < kTrackParams && !track_param_real(command.b))) {
                // Counted, like the "macro is full" refusal below it. Two refusals in one
                // command reported two different ways is how a user concludes the box is broken.
                status_.bump_refused();
                break;
            }
            {
                // The next free target. Which of the four it lands in is not something a
                // performer should have to think about; a macro that is full refuses, visibly.
                Macro &macro = macros_.macros[command.a];
                const bool to_master = command.b >= kTrackParams;
                const uint8_t want_track = to_master ? kMacroMasterTrack : uint8_t(track);
                const uint8_t want_param =
                    to_master ? uint8_t(command.b - kTrackParams) : command.b;
                // The same parameter again takes it OFF the macro: a second press undoes the
                // first, rather than filling a second of the four slots with a copy of it.
                bool removed = false;
                for (int i = 0; i < kMacroTargets; i++) {
                    MacroTarget &t = macro.targets[i];
                    if (t.enabled != 0 && t.track == want_track && t.param == want_param) {
                        t = MacroTarget{};
                        removed = true;
                    }
                }
                if (removed) {
                    perform_dirty_ = true;
                    break;
                }
                int slot = -1;
                for (int i = 0; i < kMacroTargets && slot < 0; i++) {
                    if (macro.targets[i].enabled == 0) slot = i;
                }
                if (slot < 0) {
                    status_.bump_refused();
                    break;
                }
                macro.targets[slot].enabled = 1;
                const bool on_master = command.b >= kTrackParams;
                macro.targets[slot].track = on_master ? kMacroMasterTrack : uint8_t(track);
                macro.targets[slot].param = on_master ? uint8_t(command.b - kTrackParams) : command.b;
                // From the parameter's value now to the end the macro heads for. `c` is that
                // value and `d` the end. A macro sweeps from the LIVE value (core/perform.hpp), so
                // `low` is a record for the screen; with the macro knob already up, the parameter
                // goes straight to where the knob puts it, which is the macro taking effect.
                macro.targets[slot].low = command.c > 127 ? uint8_t(127) : command.c;
                macro.targets[slot].high = command.d > 127 ? uint8_t(127) : command.d;
                perform_dirty_ = true;
            }
            break;

        case Cmd::macro_clear:
            if (command.a < kMacros) {
                for (int i = 0; i < kMacroTargets; i++) {
                    macros_.macros[command.a].targets[i] = MacroTarget{};
                }
                perform_dirty_ = true;
            }
            break;

        case Cmd::mute_store:
            if (command.a < 8) {
                project_.settings.mute_states[command.a] = mute_state_capture(muted_);
            }
            break;

        case Cmd::mute_recall:
            if (command.a < 8) {
                const uint8_t state = project_.settings.mute_states[command.a];
                if (command.b != 0) mute_latch_arm(mute_latch_, state);
                else apply_mutes(state);
            }
            break;

        case Cmd::set_auto_fill:
            auto_fill_ = command.a < uint8_t(AutoFill::count) ? AutoFill(command.a)
                                                             : AutoFill::off;
            break;

        case Cmd::set_throw:
            // Not a parameter edit: `params_` is untouched, so letting go puts the stored send
            // back by itself with nothing to remember.
            throw_bus_ = command.a > 2 ? 0 : int(command.a);
            throw_track_ = track;
            perform_dirty_ = true;
            break;

        case Cmd::set_repeat:
            repeat_length_ = command.a < uint8_t(RepeatLength::count) ? RepeatLength(command.a)
                                                                     : RepeatLength::sixteenth;
            repeat_pitch_ = command.c != 0;
            repeat_held_ = command.b != 0;
            moves_repeat_ = false;   // the hand takes REPEAT from a PERF lane move
            break;

        case Cmd::perf_fx: {
            // One effect at a time (core/perffx.hpp). The looper and the morph are not effects:
            // the looper's mix is Cmd::looper's and the morph Cmd::set_morph's, so an a naming
            // either, or past the end, is refused.
            if (command.a >= uint8_t(PerfFx::count) || perf_fx_is_control(PerfFx(command.a))) {
                status_.bump_refused();
                break;
            }
            perf_lane_set_fx(PerfFx(command.a),
                             command.b > kPerfAmountMax ? kPerfAmountMax : command.b);
            moves_ramp_[kPerfLaneRampFx].on = false;   // the hand wins over a PERF lane ride
            break;
        }

        case Cmd::looper:
            if (command.a == 0) {
                looper_mix_ = command.b > kPerfAmountMax ? kPerfAmountMax : command.b;
            } else if (command.a == 1) {
                // The buffer is RESAMPLE's: not while a take is armed, running or waiting.
                if (capture_.armed() || capture_.waiting() || capture_.recording() ||
                    capture_.done()) {
                    status_.bump_refused();
                    break;
                }
                // Bars into frames, as resample_arm does; halved until the take fits (8 bars
                // fit down to 64 BPM, 4 to 32).
                uint32_t bars = command.b >= 8 ? 8u : (command.b >= 4 ? 4u : (command.b >= 2 ? 2u : 1u));
                float frames = float(bars) * float(kTicksPerBar) * samples_per_tick_;
                while (bars > 1u && frames > float(looper_.capacity())) {
                    bars >>= 1;
                    frames *= 0.5f;
                }
                if (frames < 1.0f || !looper_.arm(uint32_t(frames), bars)) {
                    status_.bump_refused();
                }
            } else if (command.a == 2) {
                looper_.clear();
            } else {
                status_.bump_refused();
            }
            break;

        default:
            return false;
    }
    return true;
}

// Notes played live: pads and keys, note repeat, the step stutter, MIDI out.
bool Engine::apply_notes(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::trigger_note: {
            // A held KEYS key on a track whose arp is on joins the held notes instead: the arp
            // plays them (core/arp.hpp). A pad or MIDI note has no release to end a hold.
            if (command.c == 1 && arp_settings(track).on()) {
                const uint8_t note = clamp_7bit(command.a);
                uint8_t &count = held_count_[track];
                bool have = false;
                for (int i = 0; i < count; i++) have = have || held_notes_[track][i] == note;
                if (!have && count < kArpMaxInput) held_notes_[track][count++] = note;
                held_arp_[track].velocity =
                    uint8_t(command.b < 1 ? 1 : (command.b > 127 ? 127 : command.b));
                arp_held_changed(track);
                break;
            }
            // A pad hit, played live. It sounds now, at the start of the block: the main context
            // cannot know a frame offset, and the spec's latency stamping belongs to recording.
            // Not on a muted track: a muted track is not rendered, so the note would wait in the
            // machine and sound the moment the track was unmuted.
            if (machines_[track] && !muted_[track]) {
                Trig trig;
                // TRANSPOSE moves a played note as it moves a step's. A held key remembers the
                // shift it took, so its release lets go of that pitch (Cmd::release_note).
                const uint8_t played = clamp_7bit(command.a);
                trig.note = transposed(track, played);
                if (command.c == 1) key_shift_[track][played] = int8_t(int(trig.note) - int(played));
                trig.velocity = uint8_t(command.b < 1 ? 1 : (command.b > 127 ? 127 : command.b));
                trig.frame = 0;
                trig.held = command.c == 1;   // a key or MIDI IN note: its release comes
                // A pad hit (c = 0) has no release coming. On a VA whose ASR page holds notes
                // (SUS up) it would hold for ever, so it gets one step, as its MIDI note does. At
                // SUS 0 it keeps no gate: the envelope ends it, as it always has.
                if (command.c != 1 && sounding(track).v[kAsrFirst + 1] > 0) {
                    trig.gate_frames = gate_frames_for(track, kMidiDefaultLength);
                }
                // A pad on a POLY track counts against the shared budget like a step does.
                if (make_room_for_poly_voice(track, trig.note)) machines_[track]->trigger(trig);
                note_started(track, trig.velocity, 0);
                // And to MIDI OUT. A key or a MIDI IN note (c = 1) is held until its release; a
                // pad has none, so it lasts one step, as a step with no gate does.
                send_midi_notes(track, &trig.note, 1, trig.velocity, 0,
                                command.c == 1 ? kMidiHeld : midi_gate(track, 0));
            }
            break;
        }

        case Cmd::note_repeat: {
            Roll &roll = rolls_[track];
            const uint8_t velocity =
                uint8_t(command.b < 1 ? 1 : (command.b > 127 ? 127 : command.b));
            if (command.c == 0) {
                // Let go. The last hit keeps its gate and ends by itself.
                roll.on = false;
            } else if (command.c == 1) {
                roll.on = true;
                roll.note = clamp_7bit(command.a);
                roll.velocity = velocity;
                roll.last_tick = tick_;
                roll.countdown = roll_period_frames();
                roll_fire(track, 0);
            } else if (command.c == 2) {
                if (roll.on) roll.velocity = velocity;   // pressure on a pad that is not rolling
            } else {
                status_.bump_refused();
            }
            break;
        }

        case Cmd::step_stutter:
            if (command.b == 0) {
                stutter_step_ = -1;           // the last hits keep their gates
                break;
            }
            if (command.a >= kStepsPerTrack || command.c == 0) {
                status_.bump_refused();
                break;
            }
            stutter_step_ = int(command.a);
            stutter_tracks_ = command.c;
            stutter_last_tick_ = tick_;
            stutter_countdown_ = roll_period_frames();
            stutter_fire(0);
            break;

        case Cmd::release_note: {
            // A KEYS key coming up. Not refused on a muted track or with nothing holding the
            // note: a release with nothing to let go is the second half of a gesture whose
            // first half was swallowed, and it changes nothing (dsp/track.hpp, `release`).
            // At the pitch it sounded at: the transpose of its press, not of now.
            const uint8_t note = clamp_7bit(command.a);
            const uint8_t sounded = transpose_note(note, key_shift_[track][note]);
            key_shift_[track][note] = 0;
            if (machines_[track]) machines_[track]->release(sounded);
            midi_out_.release(midi_sink_, track, sounded);
            // And out of the arp's held notes, if it was one.
            uint8_t &count = held_count_[track];
            for (int i = 0; i < count; i++) {
                if (held_notes_[track][i] != note) continue;
                for (int j = i; j + 1 < count; j++) held_notes_[track][j] = held_notes_[track][j + 1];
                count--;
                arp_held_changed(track);
                break;
            }
            break;
        }

        case Cmd::set_midi_out: {
            int next = command.a;
            if (command.c == kDeltaFlag) {
                next = int(project_.settings.midi_out[track]) + int(int8_t(command.b));
            }
            next = next < 0 ? 0 : (next > kMidiChannels ? kMidiChannels : next);
            if (next == int(project_.settings.midi_out[track])) break;
            // The notes already sent end on the channel they went out on (each slot keeps its
            // own), and the CCs are sent afresh only when they next move.
            midi_out_.release_track(midi_sink_, track);
            project_.settings.midi_out[track] = uint8_t(next);
            cc_known_[track] = false;
            break;
        }

        case Cmd::set_program_out:
            project_.settings.program_out = command.a != 0;
            // Turned off, a change still waiting to leave stays behind.
            if (!project_.settings.program_out) program_pending_ = -1;
            break;

        case Cmd::set_tempo_guard:
            project_.settings.tempo_guard = command.a != 0;
            break;

        case Cmd::set_keys_layout:
            project_.settings.keys_scale = command.a != 0;
            break;

        case Cmd::set_midi_channel:
            midi_channel_ = uint8_t(command.a & 0x0Fu);
            break;

        case Cmd::locate:
            locate(command.u);
            break;

        default:
            return false;
    }
    return true;
}

// The mixer: duck, levels, mutes, sends, master and the kill EQ.
bool Engine::apply_mixer(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::set_duck: {
            // The sidechain duck (DuckField): an encoder delta onto the kit's byte, clamped into
            // the domain core/project.hpp gives it, then handed to the mixer.
            const int delta = int(int8_t(command.b));
            const auto moved = [delta](uint8_t now, int low, int high) {
                const int next = int(now) + delta;
                return uint8_t(next < low ? low : (next > high ? high : next));
            };
            KitDuck &duck = project_.kit.duck;
            switch (DuckField(command.a)) {
                case DuckField::depth:
                    project_.kit.tracks[track].duck =
                        moved(project_.kit.tracks[track].duck, 0, kDuckDepthMax);
                    break;
                case DuckField::source:
                    duck.source = moved(duck.source, 0, kTracks - 1);
                    break;
                case DuckField::attack:
                    duck.attack_ms = moved(duck.attack_ms, kDuckAttackMin, kDuckAttackMax);
                    break;
                case DuckField::hold:
                    duck.hold = moved(duck.hold, 0, kDuckHoldMax);
                    break;
                case DuckField::release:
                    duck.release = moved(duck.release, kDuckReleaseMin, kDuckReleaseMax);
                    break;
                default:
                    break;
            }
            apply_duck();
            if (DuckField(command.a) == DuckField::depth) mix_params_from_kit(track);
            break;
        }

        case Cmd::set_track_level: {
            // A NaN fails both comparisons and would pass straight through, so it is caught first.
            const float f = command.f == command.f ? command.f : 0.0f;
            if (command.c == kDeltaFlag) {
                const float next = mix_[track].level + f;
                mix_[track].level = next < 0.0f ? 0.0f : (next > kFaderDeltaMax ? kFaderDeltaMax : next);
            } else {
                mix_[track].level = f < 0.0f ? 0.0f : (f > 2.0f ? 2.0f : f);
            }
            break;
        }

        case Cmd::set_mute:
            if (command.b != 0) {
                // At the next bar. The latch holds a whole STATE rather than one toggle, so the
                // state to arm is this track flipped in what the bar will bring: the state
                // already armed if there is one, else the mutes as they are NOW -- which only
                // this side can know. From NOW alone, a second FUNC + pad in the same bar threw
                // the first one away (backlog [6]: "FUNC + pad mutes are unreliable").
                uint8_t state = mute_latch_.pending ? mute_latch_.state : mute_state_capture(muted_);
                state = uint8_t(state ^ uint8_t(1u << track));
                mute_latch_arm(mute_latch_, state);
            } else {
                uint8_t state = mute_state_capture(muted_);
                state = command.a != 0 ? uint8_t(state | (1u << track))
                                       : uint8_t(state & ~(1u << track));
                apply_mutes(state);
            }
            break;

        case Cmd::set_sends:
            // Both of these had NO HANDLER AT ALL until now: the two arms fell through `default`,
            // so every delay and reverb setting, and docs/SPEC.md's "Master DJ filter", was
            // frozen at its compile-time value for the life of the app -- unreachable from any
            // gesture and absent from every file.
            //
            // `a` is the field and `b` is an encoder DELTA, as a signed byte. The byte the
            // delta moves is what the project stores (core/project.hpp says why) and the float
            // the mixer runs on is derived from it, so the file and the sound cannot disagree --
            // and so a tempo change can re-derive the delay's time from the division the user
            // actually chose.
            //
            // A delta rather than a value for the reason app/commands.hpp gives for every
            // encoder gesture: the authoritative byte lives here, and a UI that computed the
            // next one would read the same stale byte for every click in a sweep.
            if (command.a >= uint8_t(SendField::count)) {
                status_.bump_refused();
                break;
            }
            project_.settings.sends[command.a] =
                send_byte_step(command.a, project_.settings.sends[command.a],
                               int(int8_t(command.b)));
            apply_mixer_bytes();
            break;

        case Cmd::set_master:
            if (command.a >= uint8_t(MasterField::count)) {
                status_.bump_refused();
                break;
            }
            project_.settings.master[command.a] =
                master_byte_step(command.a, project_.settings.master[command.a],
                                 int(int8_t(command.b)));
            apply_mixer_bytes();
            break;

        case Cmd::set_loud:
            // From the engine's own bytes, not the UI's reading of them: a sweep's clicks
            // arrive faster than the UI sees each land (edit_mixer_field says why).
            loud_apply(project_.settings.master,
                       loud_start(project_.settings.master) + int(int8_t(command.b)));
            apply_mixer_bytes();
            break;

        case Cmd::set_input: {
            if (command.a >= uint8_t(kInputFields)) {
                status_.bump_refused();
                break;
            }
            uint8_t &byte = project_.settings.input[command.a];
            const InputField field = InputField(command.a);
            if (command.c == 1) {
                // A push: ON over, SRC and GAIN one round on; nothing else has a push.
                if (field == InputField::on) {
                    byte = byte != 0 ? 0 : 1;
                } else if (field == InputField::source) {
                    byte = uint8_t(byte + 1 < kInputSources ? byte + 1 : 0);
                } else if (field == InputField::gain) {
                    byte = uint8_t(byte + 1 < kInputGains ? byte + 1 : 0);
                } else {
                    status_.bump_refused();
                }
                break;
            }
            int next = int(byte) + int(int8_t(command.b));
            // The two choices stop at their ends rather than wrap, as every encoder does here.
            const int top = field == InputField::on       ? 1
                            : field == InputField::duck   ? int(kDuckDepthMax)
                            : field == InputField::source ? int(kInputSources) - 1
                            : field == InputField::gain   ? int(kInputGains) - 1
                                                          : 127;
            next = next < 0 ? 0 : (next > top ? top : next);
            byte = input_field_sanitized(command.a, uint8_t(next));
            break;
        }

        case Cmd::eq_kill: {
            if (command.a >= uint8_t(kKillBands) || command.b > 2) {
                status_.bump_refused();
                break;
            }
            const uint8_t bit = uint8_t(1u << command.a);
            uint8_t &kills = project_.settings.eq_kills;
            kills = command.b == 0 ? uint8_t(kills & ~bit)
                                   : (command.b == 1 ? uint8_t(kills | bit) : uint8_t(kills ^ bit));
            apply_mixer_bytes();
            break;
        }

        default:
            return false;
    }
    return true;
}

// A track's or the pattern's timing: length, speed, play mode, swing, FEEL.
bool Engine::apply_track_timing(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::set_track_length: {
            const int wanted = command.c == kDeltaFlag
                                   ? int(live().tracks[track].length) + int(int8_t(command.b))
                                   : int(command.a);
            live().tracks[track].length =
                uint8_t(wanted < 1 ? 1 : (wanted > kStepsPerTrack ? kStepsPerTrack : wanted));
            reconfigure();
            break;
        }

        case Cmd::set_track_speed:
            if (command.a < uint8_t(Speed::count)) {
                live().tracks[track].speed = command.a;
                reconfigure();
            }
            break;

        case Cmd::set_track_play:
            // The scheduler reads the mode fresh every tick, so the next step already follows it.
            if (command.a < uint8_t(PlayMode::count)) live().tracks[track].play = command.a;
            break;

        case Cmd::set_pattern_swing: {
            const int wanted = command.c == kDeltaFlag
                                   ? int(live().swing) + int(int8_t(command.b))
                                   : int(command.a);
            live().swing = uint8_t(wanted < kSwingMin ? kSwingMin
                                                      : (wanted > kSwingMax ? kSwingMax : wanted));
            reconfigure();
            break;
        }

        case Cmd::set_pattern_feel: {
            // The scheduler reads the byte fresh every tick, so the next step already follows it.
            live().feel = command.c == kDeltaFlag ? feel_step(live().feel, int(int8_t(command.b)))
                          : command.a <= kFeelMax ? command.a
                                                  : uint8_t(0);
            break;
        }

        case Cmd::set_track_swing: {
            // A delta walks PAT, 50 .. 75; an absolute value is taken if it is PAT or in range
            // and clamped otherwise, so a damaged command cannot store a swing the scheduler
            // would have to clamp again. The scheduler already reads `TrackPattern::swing`
            // (core/scheduler.cpp), so all this has to do is store it and re-derive the timing.
            uint8_t &swing = live().tracks[track].swing;
            swing = command.c == kDeltaFlag ? track_swing_step(swing, int(int8_t(command.b)))
                    : command.a == kSwingInherit
                        ? kSwingInherit
                        : uint8_t(command.a < kSwingMin ? kSwingMin
                                                        : (command.a > kSwingMax ? kSwingMax
                                                                                 : command.a));
            reconfigure();
            break;
        }

        case Cmd::set_master_length: {
            const int wanted = command.c == kDeltaFlag
                                   ? int(live().master_length) + int(int8_t(command.b))
                                   : int(command.a);
            live().master_length = uint8_t(wanted < 1 ? 1
                                                      : (wanted > kStepsPerTrack ? kStepsPerTrack
                                                                                 : wanted));
            // The pass length moved, so the next boundary is measured again from the origin.
            boundary_known_ = false;
            break;
        }

        default:
            return false;
    }
    return true;
}

// Undo, and edits over a range, a track or a whole pattern.
bool Engine::apply_bulk_edit(const Command &command, int track, int step) {
    switch (command.cmd) {
        case Cmd::undo_mark: {
            Gesture gesture;
            gesture.kind = command.a;
            gesture.track = uint8_t(track);
            gesture.step = uint8_t(step);
            gesture.seq = command.b;
            undo_.mark(live(), gesture);
            // An edit to a slot ARR REC captured into: ARR UNDO keeps it now.
            arr_touched(arr_, arr_backup_, int(project_.bank), int(project_.slot));
            break;
        }

        case Cmd::undo:
            // A restored pattern may carry different track lengths, speeds or swing, so the
            // scheduler's derived timing has to be rebuilt. The PRE/NEI chain state is
            // deliberately NOT reset: an undo is an edit, not a pattern change, and restarting
            // the chain would make a conditional step somewhere else in the pattern fire
            // differently because of an edit that had nothing to do with it.
            // And the pass boundary: a restored pattern may carry a different master length,
            // and the boundary derived from the old one would end a chain entry or a song at it.
            if (undo_.undo(live())) {
                reconfigure();
                boundary_known_ = false;
            }
            break;

        case Cmd::redo:
            if (undo_.redo(live())) {
                reconfigure();
                boundary_known_ = false;
            }
            break;

        case Cmd::range_copy:
            // From what the lane plays: a launched lane copies the part it borrows (only a read,
            // so the read-only guard lets it through), the way to keep one lane's part when a
            // whole CAPTURE is more than wanted.
            range_copy(lane_pattern(project_, track), track, step, int(command.a), clip_);
            break;

        case Cmd::range_paste:
            // A refused paste means the lock pool had no room even after compaction. It leaves
            // the pattern untouched (core/editops.hpp), so the only thing to do is count it.
            if (!range_paste(live(), track, step, clip_)) status_.bump_refused();
            break;

        case Cmd::range_erase:
            range_erase(live(), track, step, int(command.a));
            break;

        case Cmd::track_erase:
            track_erase(live(), track);
            break;

        case Cmd::pattern_copy: {
            // About 8 KiB copied here, on the audio side, which owns pattern memory: a few
            // microseconds, once, on a key press.
            const int bank = int(command.track), slot = int(command.step);
            if (!project_index_valid(bank, slot) || !project_index_valid(command.a, command.b) ||
                (bank == int(command.a) && slot == int(command.b))) {
                status_.bump_refused();
                break;
            }
            project_.patterns[bank][slot] = project_.patterns[command.a][command.b];
            pattern_replaced(bank, slot);
            break;
        }

        case Cmd::pattern_double: {
            const int bank = int(command.track), slot = int(command.step);
            if (!project_index_valid(bank, slot)) {
                status_.bump_refused();
                break;
            }
            if (!pattern_double(project_.patterns[bank][slot], double_clip_)) {
                status_.bump_refused();
            }
            pattern_replaced(bank, slot);
            break;
        }

        case Cmd::pattern_clear: {
            const int bank = int(command.track), slot = int(command.step);
            if (!project_index_valid(bank, slot)) {
                status_.bump_refused();
                break;
            }
            pattern_init(project_.patterns[bank][slot]);
            pattern_replaced(bank, slot);
            break;
        }

        case Cmd::pattern_erase:
            // FUNC menu, CLEAR PATTERN. Lengths, speeds and swing stay (core/editops.hpp), so
            // the scheduler's derived timing is still right and nothing needs reconfiguring.
            pattern_erase_steps(live());
            break;

        case Cmd::range_transpose:
            range_transpose(live(), track, step, int(command.a), int(int8_t(command.b)));
            break;

        case Cmd::range_nudge:
            range_nudge(live(), track, step, int(command.a), int(int8_t(command.b)));
            break;

        default:
            return false;
    }
    return true;
}

// The transport and the tempo.
bool Engine::apply_transport(const Command &command, int, int) {
    switch (command.cmd) {
        case Cmd::play:
            // Nothing to do here. enaga::clock's transport calls are MAIN CONTEXT (see
            // <enaga/clock.hpp>), so app/ drives them directly; routing them through this ring
            // would call them from the audio context, where they silently do nothing. The
            // command still exists because the UI's intent is worth seeing in a trace. It does end
            // a finished song's silence, which matters under an outside clock that never stopped.
            song_over_ = false;
            break;

        case Cmd::stop:
            song_over_ = false;
            // Only the voice side of a stop belongs here; the clock itself was already stopped
            // by the main context.
            if (command.a) {
                for (int t = 0; t < kTracks; t++) {
                    silence_track(t);
                }
                // Nothing is sounding now, so what the guard measured says nothing about what
                // comes next: start it over at level 0 (core/cpuguard.hpp).
                cpu_guard_.reset();
                apply_cpu_guard(0);
            } else {
                for (int t = 0; t < kTracks; t++) {
                    if (machines_[t]) machines_[t]->release_all();
                }
            }
            // MIDI out ends with the transport on either stop: an outboard synth has no tail of
            // STRATA's to cut, only notes it will hold until told. The second press and FUNC+F6
            // (both `a` = 1) also send All Notes Off on every channel in use, for a synth that
            // missed a note-off -- a cable pulled mid-note, a queue that was full -- since a
            // hanging note is the one MIDI fault the panel could not otherwise clear.
            midi_out_.release_all(midi_sink_);
            if (command.a) midi_all_notes_off();
            // A PERF lane's rides and holds stop with the transport; the next PLAY starts the
            // entry's moves again (resolve_tick).
            perf_lane_let_go();
            // And the ratchet hits still waiting for their block, on EITHER stop. They are new
            // notes, not tails: a soft stop releases what is sounding, and a hit landing four
            // blocks later would be a note after the transport stopped.
            deferred_count_ = 0;
            span_clear();   // and the rolls of spanning ratchets
            scheduler_.reset(true);
            // And a sequenced arp, whose step is gone. A held KEYS arp keeps going.
            for (int t = 0; t < kTracks; t++) seq_arp_[t].on = false;
            // And the last step's locks. A lock lasts as long as its step, and with the transport
            // stopped no step is playing: left masked, every parameter that step locked was shut
            // out of the performance layer until the next PLAY, so a macro or the morph on it
            // did nothing and a pad played the dead step's value. The per-block copy in
            // process() puts the performed values back in this same block.
            for (int t = 0; t < kTracks; t++) locked_[t] = 0;
            clear_slides();
            break;

        case Cmd::set_tempo:
            // The clock itself is the main context's business, for the same reason as above, and
            // app/ has already set it. What the audio side owns is everything DERIVED from the
            // tempo -- which is the delay, because docs/SPEC.md makes send A tempo-synced: a
            // project moved from 128 to 140 BPM must keep its dotted eighth on the grid instead
            // of holding the seconds it happened to be at.
            //
            // `f` carries BPM (app/commands.hpp); the project stores centi-BPM, because that is
            // what Enaga's clock takes and what one PROJECT.BIN field holds. Clamped as an int
            // after the multiply, so a NaN or a wild float cannot come out the other side as a
            // tempo: a comparison against NaN is false, which is why the clamp is written as
            // "inside the range, or the default" rather than as two one-sided tests.
            {
                // Range-checked as a FLOAT, before the conversion: int() of a NaN or of a value
                // past INT_MAX is undefined behaviour, so testing the int afterwards was too late.
                const float centi = command.f * 100.0f;
                const bool sane =
                    centi >= float(kTempoCentiMin) - 0.5f && centi < float(kTempoCentiMax) + 0.5f;
                const int rounded = sane ? int(centi + 0.5f) : 0;
                project_.settings.tempo_centi_bpm =
                    sane ? uint16_t(rounded) : project_.settings.tempo_centi_bpm;
                if (!sane) status_.bump_refused();
                // The hand on VALUE wins over a section's BPM until the next one.
                if (sane) section_tempo_centi_ = 0;
            }
            apply_mixer_bytes();
            break;

        default:
            return false;
    }
    return true;
}

// Which pattern plays next: the queue, restart and the chain.
bool Engine::apply_arrangement(const Command &command, int, int) {
    switch (command.cmd) {
        case Cmd::queue_pattern: {
            const int bank = int(command.a);
            const int slot = int(command.b);
            const QueueMode mode = command.c < uint8_t(QueueMode::count)
                                       ? QueueMode(command.c)
                                       : QueueMode::end_of_pattern;
            if (!project_index_valid(bank, slot)) {
                status_.bump_refused();
                break;
            }
            // With the transport STOPPED there is no end of the current pass to wait for: no
            // tick will arrive to make the change due, so a queued change would simply never
            // happen and the UI would show a pending switch for ever. The only honest reading of
            // any mode with the clock still is "now". `immediate` is the same switch by request.
            if (mode == QueueMode::immediate || !enaga::clock::running()) {
                switch_pattern(bank, slot);
                queue_clear(queue_);
                break;
            }
            // Armed from `tick_`, the tick the sequencer is actually on. That is the whole
            // reason arming happens on this side (core/queue.hpp): the main context would have
            // to guess, and a guess one block out lands the switch on the wrong pass.
            if (!queue_arm(queue_, bank, slot, mode, tick_, master_loop_ticks(live()), origin_)) {
                status_.bump_refused();
            }
            break;
        }

        case Cmd::set_click:
            click_on_ = command.a != 0;
            if (!click_on_ && count_in_end_ == 0) click_.stop();
            break;

        case Cmd::count_in:
            // Posted just before the START it is for, so the clock may already read running
            // here: it is not asked. The UI posts it only from stop (app/ui_input.hpp, F5).
            count_in_end_ = uint32_t(command.a > 2 ? 2 : command.a) * kTicksPerBar;
            break;

        case Cmd::restart:
            // A restart is a jump to the pattern's start, not another count-in.
            count_in_end_ = 0;
            // The position is the clock's, and it was moved to 0 by the main context. What is
            // left is everything measured from it: the pattern starts again at tick 0 with a
            // fresh pass count, ratchet hits still waiting would land after the jump, and the bar
            // count resyncs on the next tick. The voices ring on: this is a restart, not a stop.
            deferred_count_ = 0;
            span_clear();   // and the rolls of spanning ratchets
            scheduler_.reset(true);
            // And a sequenced arp, whose step is gone. A held KEYS arp keeps going.
            for (int t = 0; t < kTracks; t++) seq_arp_[t].on = false;
            // Mutation-equivalent (docs/MUTATION.md): resolve_tick already sends an origin past
            // the new tick back to 0. Kept so that this case says everything a restart resets.
            origin_ = 0;
            for (int t = 0; t < kTracks; t++) lane_origin_[t] = 0;
            song_over_ = false;
            boundary_known_ = false;
            bar_known_ = false;
            bar_ = 0;       // what the next tick resyncs to, so PERFORM's BAR agrees until then
            break;

        case Cmd::chain_edit: {
            const int at = int(command.step);
            bool done = false;
            // During a take, an entry edited by hand is no longer the take's to extend.
            if (arr_.on) arr_chain_edited(arr_);
            // Entries may have moved or changed their KIT: the main context reads again.
            if (section_kit_entry_ >= 0) section_kit_let_go(0);
            switch (ChainEdit(command.a)) {
                case ChainEdit::set:
                    done = chain_set(project_, at, command.b, command.c, command.d, command.e);
                    break;
                case ChainEdit::insert:
                    done = chain_insert(project_, at, command.b, command.c, command.d, command.e);
                    // The player's entry is an index: keep it on the entry it is playing.
                    if (done) chain_player_inserted(chain_, at);
                    break;
                case ChainEdit::remove:
                    done = chain_remove(project_, at);
                    if (done) chain_player_removed(chain_, at);
                    break;
                case ChainEdit::song:
                    project_.settings.chain_song = command.b != 0;
                    done = true;
                    break;
                case ChainEdit::section: {
                    SectionExtra extra;
                    extra.cap = command.b;
                    extra.mask = command.c;
                    extra.scene = command.d;
                    extra.morph = command.e;
                    extra.energy = uint8_t(command.u & 0xFFu);
                    extra.bpm = uint16_t(command.u >> 8);
                    extra.transpose = uint8_t(command.u >> 24);
                    // The command has no room for KIT: the entry keeps its own.
                    if (at < kChainEntries) extra.kit = project_.chain_extra[at].kit;
                    done = chain_set_section(project_, at, extra);
                    break;
                }
                case ChainEdit::copy:
                    if (at >= chain_length(project_)) break;
                    {
                        const ChainEntry entry = project_.chain[at];
                        const SectionExtra extra = project_.chain_extra[at];
                        done = chain_insert(project_, at + 1, entry.bank, entry.slot,
                                            entry.repeats, entry.mutes, &extra);
                    }
                    if (done) chain_player_inserted(chain_, at + 1);
                    break;
                case ChainEdit::section_delta:
                    done = section_step(project_, at, SectionField(command.b),
                                        int(int8_t(command.c)), mute_state_capture(muted_),
                                        playing_tempo_centi());
                    break;
                case ChainEdit::section_clear:
                    done = section_clear(project_, at, SectionField(command.b));
                    break;
                case ChainEdit::fill: {
                    // What plays now, as the section's fields: the room by ear, then hold OK.
                    SectionExtra extra;
                    extra.cap = 1;
                    extra.mask = mute_state_capture(muted_);
                    extra.scene = uint8_t(scene_b_ + 1);
                    // The morph where it sits, to the nearer side: SNAP to B or SNAP A.
                    extra.morph = morph_ * 2u > kMorphScale ? kSectionMorphSnap
                                                            : kSectionMorphSnapA;
                    extra.energy = section_energy_byte(perform_.energy);
                    extra.transpose = section_transpose_byte(transpose_);
                    extra.bpm = playing_tempo_centi();
                    // What plays is not a stored kit, so KIT stays what the entry had.
                    if (at < kChainEntries) extra.kit = project_.chain_extra[at].kit;
                    done = chain_set_section(project_, at, extra);
                    break;
                }
                case ChainEdit::pattern_delta:
                case ChainEdit::repeats_delta:
                case ChainEdit::mutes_delta: {
                    if (at >= chain_length(project_)) break;
                    const ChainEntry entry = project_.chain[at];
                    const int delta = int(int8_t(command.b));
                    if (ChainEdit(command.a) == ChainEdit::pattern_delta) {
                        int index = int(entry.bank) * kPatternsPerBank + int(entry.slot) + delta;
                        const int last = kBanks * kPatternsPerBank - 1;
                        index = index < 0 ? 0 : (index > last ? last : index);
                        done = chain_set(project_, at, uint8_t(index / kPatternsPerBank),
                                         uint8_t(index % kPatternsPerBank), entry.repeats,
                                         entry.mutes);
                    } else if (ChainEdit(command.a) == ChainEdit::mutes_delta) {
                        int mutes = int(entry.mutes) + delta;
                        mutes = mutes < 0 ? 0 : (mutes > kChainMutesMax ? kChainMutesMax : mutes);
                        done = chain_set(project_, at, entry.bank, entry.slot, entry.repeats,
                                         uint8_t(mutes));
                    } else {
                        int repeats = int(entry.repeats) + delta;
                        repeats = repeats < 1 ? 1 : (repeats > kChainRepeatsMax ? kChainRepeatsMax
                                                                                : repeats);
                        done = chain_set(project_, at, entry.bank, entry.slot, uint8_t(repeats),
                                         entry.mutes);
                    }
                    break;
                }
            }
            if (!done) {
                status_.bump_refused();
                break;
            }
            // A chain emptied while it plays stops being followed; the pattern keeps playing.
            if (chain_length(project_) == 0) {
                chain_.active = false;
                project_.settings.chain_enabled = false;
            }
            perf_lane_chain_edited();   // the PERF lane's cursor follows the playing entry
            break;
        }

        case Cmd::arr_rec:
            if (command.a != 0) {
                if (arr_.on) break;                  // already on: nothing to start
                arr_start(project_, arr_, arr_backup_);
                arr_undone_ = false;
                status_.arr_capture_banks.store(0, std::memory_order_relaxed);
                // The chain is being written, so it is not followed: the jam plays on. Nor is its
                // PERF lane, which the take has just emptied.
                chain_.active = false;
                project_.settings.chain_enabled = false;
                perf_lane_off();
                // With the transport running the take starts here, mid-pass (the half rule
                // decides whether this pass is kept); stopped, it starts with the next PLAY.
                if (was_running_) {
                    arr_pass_begin(arr_, arr_now(), tick_, uint32_t(master_loop_ticks(live())));
                }
                arr_origin_ = origin_;
                arr_switched_ = false;
                arr_publish();
                status_.bump_arr_event(uint8_t(ArrEvent::started), 0);
            } else if (arr_.on) {
                arr_end(tick_, false);
            }
            break;

        case Cmd::arr_undo: {
            uint8_t emptied = 0;
            if (!arr_undo(project_, arr_, arr_backup_, &emptied)) {
                status_.bump_refused();
                status_.bump_arr_event(uint8_t(ArrEvent::no_undo), 0);
                break;
            }
            arr_undone_ = !arr_undone_;
            // The slots the take captured into were emptied: their banks are saved again.
            if (emptied != 0) {
                status_.arr_capture_banks.store(emptied, std::memory_order_relaxed);
                status_.arr_captures.store(
                    uint8_t(status_.arr_captures.load(std::memory_order_relaxed) + 1),
                    std::memory_order_release);
            }
            // The chain under a running player has been swapped: it stops being followed, as
            // an emptied chain does, and the pattern plays on. The lane that came back with it
            // waits for the chain too.
            chain_.active = false;
            project_.settings.chain_enabled = false;
            perf_lane_off();
            arr_publish();
            status_.bump_arr_event(uint8_t(arr_undone_ ? ArrEvent::undone : ArrEvent::redone),
                                   uint8_t(chain_length(project_)));
            break;
        }

        case Cmd::cancel_queue:
            // Unconditional: cancelling a queue that is not armed is what the UI does when the
            // user presses the same pattern twice, and it is not an error. Queued launches go
            // with it (FUNC + STOP, CLR on SLOT).
            queue_clear(queue_);
            for (int t = 0; t < kTracks; t++) lane_queue_clear(lane_queue_[t]);
            break;

        case Cmd::launch: {
            const uint8_t lanes = command.a;
            const uint8_t source = command.b;
            const QueueMode mode = command.c < uint8_t(QueueMode::count)
                                       ? QueueMode(command.c)
                                       : QueueMode::end_of_pattern;
            if (!lane_source_valid(source) || lanes == 0) {
                status_.bump_refused();
                break;
            }
            for (int t = 0; t < kTracks; t++) {
                if ((lanes >> t & 1u) == 0) continue;
                // Stopped, there is no boundary to wait for, as for a pattern change; the lane
                // then starts with the pattern on PLAY. NOW keeps the lane's place.
                if (!enaga::clock::running()) {
                    lane_queue_clear(lane_queue_[t]);
                    land_launch(t, source, false, tick_);
                    lane_follows_ = uint8_t(lane_follows_ | (1u << t));
                    continue;
                }
                if (mode == QueueMode::immediate) {
                    lane_queue_clear(lane_queue_[t]);
                    land_launch(t, source, false, tick_);
                    continue;
                }
                // The playing pattern's queue arithmetic: its master loop, from its start.
                if (!lane_queue_arm(lane_queue_[t], source, mode, tick_,
                                    master_loop_ticks(live()), origin_)) {
                    status_.bump_refused();
                }
            }
            break;
        }

        case Cmd::launch_cancel:
            for (int t = 0; t < kTracks; t++) {
                if ((command.a >> t & 1u) != 0) lane_queue_clear(lane_queue_[t]);
            }
            break;

        case Cmd::launch_pin:
            launch_toggle_pin(project_, int(command.track));
            break;

        case Cmd::launch_capture: {
            const int bank = int(command.track);   // as the slot edits, for the dirty bank
            const int slot = launch_capture_slot(project_, bank);
            if (slot < 0) {
                status_.bump_launch_event(uint8_t(LaunchEvent::no_slot), 0);
                break;
            }
            if (launch_capture(project_, bank, slot) != CaptureResult::ok) {
                status_.bump_launch_event(uint8_t(LaunchEvent::locks_full), 0);
                break;
            }
            // The captured slot plays, every lane on its own part, and nothing heard changes:
            // each lane keeps the start it counted from (so no scheduler reset), only its pattern
            // moves. Like a pattern change for what belonged to the pattern left: undo, LOCK's
            // swap-back and EVOLVE's HOME.
            project_.bank = uint8_t(bank);
            project_.slot = uint8_t(slot);
            launch_all_own(project_);
            for (int t = 0; t < kTracks; t++) {
                if ((lane_follows_ >> t & 1u) == 0) continue;
                lane_origin_[t] = origin_;
            }
            lane_follows_ = 0;
            undo_.clear();
            locks_.pattern_changed();
            for (int t = 0; t < kTracks; t++) {
                const int period = int(evolve_[t].period);
                evolve_keep(evolve_[t]);
                evolve_set(evolve_[t], live(), t, period);
            }
            reconfigure();
            status_.bump_launch_event(uint8_t(LaunchEvent::captured), uint8_t(slot));
            break;
        }

        case Cmd::set_chain:
            entry_start_due_ = false;   // starting or stopping the chain decides it now
            // Playing the chain ends a take: the chain cannot be recorded and followed at once.
            if (command.a != 0 && arr_.on) arr_end(tick_, false);
            if (command.a != 0) {
                // Starting a chain jumps to its first entry (app/commands.hpp). chain_start
                // leaves the player inactive for an empty chain, which is a refusal the UI
                // should see rather than a chain that is silently "on" and does nothing.
                if (chain_start(project_, chain_)) {
                    switch_pattern(int(project_.chain[chain_.entry].bank),
                                   int(project_.chain[chain_.entry].slot));
                    chain_entry_started();
                } else {
                    status_.bump_refused();
                }
            } else {
                // Stopping a chain leaves the pattern it reached playing, rather than jumping
                // back: a performer turning the chain off wants to stay where they are.
                chain_.active = false;
                // And a kit held for its next entry goes, with a file staged for it (review
                // 2026-11-30, proposal 9): that memory is the playing samples' until the chain
                // runs again and asks anew.
                if (section_kit_entry_ >= 0) section_kit_let_go(0);
                // And the PERF lane plays only with the chain.
                perf_lane_off();
            }
            song_over_ = false;
            // And record it, which nothing did: `ProjectSettings::chain_enabled` round-tripped
            // through the serializer while never being written, so a project saved with its
            // chain running reopened with it off. The player's own `active` is the live truth;
            // this is the copy a file holds.
            project_.settings.chain_enabled = chain_.active;
            break;

        default:
            return false;
    }
    return true;
}

// A kit from the card into `project_.kit` (the kit browser's recall, a section's KIT): everything
// a sound is -- the parameters, the machine, the fader -- but NOT the sample paths, which are the
// main context's (Cmd::kit_recall). The caller applies it with params_from_kit.
void Engine::take_kit(const Kit &from_kit) {
    for (int t = 0; t < kTracks; t++) {
        KitTrack &to = project_.kit.tracks[t];
        const KitTrack &from = from_kit.tracks[t];
        for (int i = 0; i < kKitParams; i++) to.params[i] = from.params[i];
        // GEN's TYPE goes back to the machine's, as switch_machine does: a KICK's
        // TYPE is no choice for the pad a recall puts on the track.
        if (to.machine != from.machine) project_.settings.gen_type[t] = kGenTypeMachine;
        to.machine = from.machine;
        to.level = from.level;
        to.duck = from.duck;
        // And the rest KIT.BIN holds, which each arrived in a later section and was
        // never added here: a kit saved with SLC AUTO, an LFO TRIG, MOD slots or a
        // choke group came back without them (app/storage.hpp: a kit is "exactly what
        // a project's KIT.BIN holds"). params_from_kit applies SLC below.
        to.slice_mode = from.slice_mode;
        to.slice_man = from.slice_man;
        to.lfo_trig = from.lfo_trig;
        for (int s = 0; s < kModSlots; s++) to.mod[s] = from.mod[s];
        to.choke = from.choke;
        to.chorus = from.chorus;
        to.width = from.width;
        to.slap = from.slap;
        to.slap_time = from.slap_time;
        to.slap_feedback = from.slap_feedback;
        to.slap_tone = from.slap_tone;
        to.lfo_slow = from.lfo_slow;
        lfo_[t].rest();          // a new TRIG starts as Cmd::set_lfo_trig's does
        mod_env_[t].rest();
        // The arp's kit settings go with the ARP bytes they shape.
        to.arp = from.arp;
        // The zones' sounds. Their files are the main context's: a track whose files
        // changed is reloaded after this (Storage::run_kit_load, section_kit_landed) and its
        // layout brings them again; one whose files are the same keeps its buffer and takes
        // these.
        const int zones = from.zone_count < kZonesMax ? from.zone_count : kZonesMax;
        for (int z = 0; z < zones; z++) {
            pool_[t].sampler.set_zone_sound(z, zone_sound(from.zones[z]));
        }
    }
    project_.kit.duck = from_kit.duck;
}

// The kit and the project as a whole: kit store and recall, LOCK, key, scale, quantize, a
// loaded project.
bool Engine::apply_project(const Command &command, int, int) {
    switch (command.cmd) {
        case Cmd::kit_store:
            kit_from_params();
            break;

        case Cmd::lock_store:
            lock_command(0);
            break;

        case Cmd::lock_tap:
            // A jump sets the knobs a PERF lane may be riding: the hand's jump wins.
            for (int i = 0; i < kPerfLaneRamps; i++) moves_ramp_[i].on = false;
            lock_command(1);
            break;

        case Cmd::kit_recall:
            // The kit browser (FUNC+EDIT twice, app/app.hpp). With `a` = 1 the kit comes from the
            // inbox the main context filled while the ring was empty (`kit_for_recall`); with
            // `a` = 0 it is `project_.kit` as it stands, re-applied.
            //
            // Everything a sound is -- the parameters, the machine, the fader -- but NOT the
            // sample path. Paths are the main context's: only the loader reads them and only the
            // main context writes them (a load, a resample, and this recall's own swap), so
            // Storage puts the recalled paths in place itself before it posts this.
            if (command.a == 1) take_kit(kit_inbox_);
            params_from_kit();
            // And the fourth member of the family tests/test_app.cpp has three tests for: the
            // per-block copy rewrites `effective_` from `performed_`, so without this flag the
            // recalled kit is drawn on screen and the previous one goes on playing.
            perform_dirty_ = true;
            break;

        case Cmd::section_kit:
            // A kit already held is stale: the main context asks again for the entry it wants.
            if (section_kit_entry_ >= 0) section_kit_let_go(0);
            section_kit_hand_ = command.c;
            section_kit_entry_ = int(command.a);
            if (!chain_.active) {
                section_kit_let_go(0);
            } else if (command.d != 0 || section_kit_wanted_ == section_kit_entry_) {
                // Late: for the entry playing now, which started without it, and only if that
                // entry still names this kit. A kit read ahead that arrives after its entry
                // started is late too (the entry asked for it, `section_kit_wanted_`), rather
                // than held for the entry's next start.
                const SectionExtra *now = chain_entry_section(project_, chain_);
                const bool here = now != nullptr && int(chain_.entry) == section_kit_entry_ &&
                                  now->kit == command.b;
                section_kit_let_go(here ? 2 : 0);
            }
            break;

        case Cmd::set_root:
            // A pitch class in both places, except that ProjectSettings::root is documented as a
            // MIDI note with a default of 60, so it keeps the middle octave while the pattern's
            // stays a pitch class. core/scale only ever reads `root % 12`, so the two name the
            // same key.
            if (command.a < 12) {
                live().root = command.a;
                project_.settings.root = uint8_t(kDefaultOctaveNote + command.a);
            }
            break;

        case Cmd::set_scale:
            // Not range-checked against kScaleCount, deliberately: core/project.cpp leaves the
            // scale byte unclamped so an id from a later build survives a round trip, and
            // core/scale plays an unknown id chromatically. Clamping here would be the one place
            // that threw it away.
            live().scale = command.a;
            project_.settings.scale = command.a;
            break;

        case Cmd::project_loaded:
            // A section kit read ahead belongs to the project that was replaced.
            if (section_kit_entry_ >= 0) section_kit_let_go(0);
            // And so do the PERF lane's place and rides (core/perflane.hpp).
            perf_lane_off();
            // Everything derived from the pattern that was just replaced. The kit first, because
            // the machines read `params_` and not `project_.kit`; then the undo history, which
            // belonged to a pattern that no longer exists (restoring it would write another
            // project's steps over this one); then the scheduler, whose track lengths, speeds and
            // swing all came from the old pattern.
            params_from_kit();
            // For the same reason as Cmd::set_param above: without this, `performed_` still
            // holds the PREVIOUS project's kit and the per-block copy plays it over the one just
            // loaded. The screen would show the new kit and the machines would sound the old.
            perform_dirty_ = true;
            undo_.clear();
            // Locks are RAM only and belong to the project they were taken in.
            locks_.clear();
            // As does what SOUNDS' AS WAS row keeps: that is a track of the old project.
            sound_back_track_ = -1;
            arp_back_track_ = -1;
            // And so do the live moves a lock holds, and VariSpeed: none is saved, so the
            // project opens at rest, as it was written. Left as they were, ENERGY -64 opened a
            // project nearly silent and VariSpeed +12.0 an octave up. The UI's copies follow
            // from Status::project_loads, bumped at the end of this case.
            rel_all_ = 0;
            len_all_ = 0;
            perform_.rnd_unit = kLiveRndOff;
            perform_.rnd_armed = kLiveRndAllTracks;
            perform_.energy = 0;
            transpose_ = 0;                 // the mode (SCALE or SEMI) is the user's, and stays
            vari_tenths_ = 0;
            vari_semis_ = 0.0f;
            vari_inv_ratio_ = 1.0f;
            // So is EVOLVE's HOME: each track the file says evolves takes the pattern as loaded
            // as its HOME, with the file's mode, mutation and amount.
            evolve_from_settings();
            queue_clear(queue_);
            // Track Launch: the file's lanes play from the pattern's start; nothing queued.
            for (int t = 0; t < kTracks; t++) {
                lane_queue_clear(lane_queue_[t]);
                lane_origin_[t] = 0;
            }
            lane_follows_ = 0xFF;
            chain_.active = false;
            // A mute armed for the next bar (FUNC + pad) was for the project just left: landing
            // on this one's mutes would flip a track nobody asked for.
            mute_latch_ = MuteLatch{};
            // ARR REC: a take and its undo belong to the project they were made in.
            arr_ = ArrRec{};
            arr_backup_.valid = false;
            arr_undone_ = false;
            arr_publish();
            // A project saved with its chain running reopens with it running. The flag was
            // written by every save and read by nothing, so the chain came back off while the
            // file -- and the next save -- said on. The saved live pattern still opens; the
            // chain takes over from its first entry at the end of that pass (chain_resume).
            if (project_.settings.chain_enabled && !chain_resume(project_, chain_)) {
                project_.settings.chain_enabled = false;
            }
            // On the first entry already (the live pattern is it): nothing has started that entry,
            // so its section fields and PERF lane moves were never applied until the chain came
            // round again. They are due on the next tick the transport plays (resolve_tick).
            entry_start_due_ = chain_.active && !chain_.orphaned;
            deferred_count_ = 0;                 // hits of a pattern that no longer exists
            span_clear();   // and the rolls of spanning ratchets
            scheduler_.reset(true);
            // And both arps: the step is gone, and so is the kit whose ARP page the held run
            // followed. Keys still down play plainly until they come up.
            for (int t = 0; t < kTracks; t++) {
                seq_arp_[t].on = false;
                held_arp_[t].on = false;
                held_count_[t] = 0;
                // A one-shot LFO waits for this project's first note, at rest.
                lfo_[t].rest();
                mod_env_[t].rest();
                lfo_restart_[t] = false;
            }
            song_over_ = false;
            // The lock mask of a step of a pattern that no longer exists (Cmd::stop says why).
            for (int t = 0; t < kTracks; t++) locked_[t] = 0;
            clear_slides();
            reconfigure();
            section_tempo_centi_ = 0;        // a section of the project just left
            // The sends and the master, which arrived with the file as fourteen bytes. Without
            // this the mixer would keep running the PREVIOUS project's delay and reverb while
            // the screen drew the new project's numbers.
            apply_mixer_bytes();
            boundary_known_ = false;
            // The set as it was left: the live mutes and the scenes in slots A and B. A scene id
            // this build does not have falls back to the default pair rather than indexing past
            // the scene table.
            apply_mutes(project_.settings.live_mutes);
            {
                const ProjectSettings defaults;
                scene_a_ = project_.settings.scene_a < kScenes ? project_.settings.scene_a
                                                               : defaults.scene_a;
                scene_b_ = project_.settings.scene_b < kScenes ? project_.settings.scene_b
                                                               : defaults.scene_b;
                project_.settings.scene_a = scene_a_;
                project_.settings.scene_b = scene_b_;
            }
            // Last: the UI reads the loaded project's tempo when it sees this.
            status_.bump_project_loads();
            break;

        case Cmd::set_rec_mode:
            project_.settings.rec_add = command.a != 0;
            break;

        case Cmd::set_quantize: {
            // The live-record quantize amount, 0-100. It lived in `app/` alone, so it was lost
            // on every restart and absent from the file even though PROJECT.BIN has a field for
            // it. Here instead, so the project is the single copy and `app/` reads it back.
            //
            // A DELTA in `b`, like every other encoder gesture: the value lives here, so a UI
            // computing the next one would read the same stale number for every click of a
            // sweep and only the last would land (app/commands.hpp).
            const int next = int(project_.settings.quantize) + int(int8_t(command.b));
            project_.settings.quantize = uint8_t(next < 0 ? 0 : (next > 100 ? 100 : next));
            break;
        }

        default:
            return false;
    }
    return true;
}


// Cmd::set_sample's body: a range of the region to both of the track's readers, with the slice
// points and zones of its inboxes.
void Engine::apply_set_sample(int track, uint32_t offset, uint32_t frames, int channels) {
    // At most 2^26 int16, so the product cannot overflow a uint32_t.
    const uint32_t bytes = frames * uint32_t(channels) * uint32_t(sizeof(int16_t));

    // Every field is checked against the region BEFORE a pointer is formed. The offset
    // comes from the other side of the ring, and one past the end would be a read into
    // whatever follows 64 MiB of DDR. The subtraction is written to avoid a wrap, as
    // core/project.cpp's section bounds are. The even-offset test is not pedantry: a
    // misaligned 16-bit read on the C674x does not fault, it silently reads the wrong
    // address (core/pattern.hpp).
    const bool usable = sample_region_ != nullptr && frames != 0 &&
                        offset % sizeof(int16_t) == 0 &&
                        offset <= sample_region_bytes_ &&
                        bytes <= sample_region_bytes_ - offset;
    if (!usable) {
        status_.bump_refused();
        return;
    }
    const int16_t *data = sample_region_ + offset / sizeof(int16_t);
    stop_stream(track);
    pool_[track].sampler.set_sample(data, frames, channels, rate_);
    pool_[track].sampler.set_slice_points(slice_inbox_[track]);
    status_.slice_points[track].store(uint8_t(pool_[track].sampler.point_count()),
                                      std::memory_order_relaxed);
    // Zones (core/zones.hpp): the sampler checks the layout against the buffer itself.
    // GRAIN plays zone 1, the track's `sample`, so a zone track hands it that file alone.
    pool_[track].sampler.set_zones(zone_inbox_[track]);
    const ZoneLayout &zones = zone_inbox_[track];
    if (pool_[track].sampler.zone_count() > 0 && zones.frames[0] >= 4u) {
        pool_[track].grain.set_sample(data + size_t(zones.base[0]) * size_t(channels),
                                      zones.frames[0], channels, rate_);
    } else {
        pool_[track].grain.set_sample(data, frames, channels, rate_);
    }
    // SLC MAN against the file's length: zone 1's when it is one zone. Two or more zones
    // do not slice.
    if (pool_[track].sampler.zone_count() < 2) {
        check_slice_man(track, pool_[track].sampler.zone_count() == 1 ? zones.frames[0]
                                                                      : frames);
    }
}

// Samples, streams and the audition.
bool Engine::apply_samples(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::clear_sample:
            // The first half of the sample swap docs/SPEC.md requires. The voices go first,
            // because they are reading the buffer that is about to be released, and the epoch
            // goes last, because the loader may act on it the instant it sees the change -- and
            // what it does is write over that memory. Reversing the two is the bug this protocol
            // exists to prevent.
            //
            // Both of the track's sample readers, whichever machine the track hosts now. Every
            // track owns a Sampler AND a Grain (pool_), and a machine switched away still holds
            // its pointer: clearing only the hosted one left the other pointing into a range the
            // loader is about to overwrite, and switching back played whatever landed there.
            // set_sample kills each machine's voices first (dsp/sample.hpp, dsp/grain.hpp).
            //
            // What they are given instead is the placeholder, not nothing: it is a static array
            // outside the region, so the loader may write over the range at once, and a track
            // whose kit names no file plays what it played before any card was read. The
            // factory's LOOP track is SAMPLE with no file, so a nullptr here made NEW, and every
            // project saved from the factory and opened again, lose that track's part.
            pool_[track].sampler.set_sample(placeholder_, placeholder_frames_, 1, rate_);
            pool_[track].grain.set_sample(placeholder_, placeholder_frames_, 1, rate_);
            // A streamed sample stops being read here too, BEFORE the epoch: the card side closes
            // the track's stream once it sees the bump.
            stop_stream(track);
            staged_[track].valid = false;     // a staged sample is the old file's successor no more
            // Bumped even for a track that hosts no Sampler. The loader waits for this change
            // before it releases the range, so a track that was never reading anything must
            // still report that it has stopped, or the wait never ends.
            status_.bump_sample_epoch(track);
            break;

        case Cmd::set_sample:
            // To both readers, for the reason in clear_sample: the track's sample belongs to the
            // track, and SAMPLE and GRAIN are two ways of playing it. Refusing a track that did
            // not host a Sampler is why GRAIN never got a card sample.
            // 24 bits of frames: 16.7 M frames, which is 349 s of mono at 48 kHz and well past
            // the 30 s above which docs/SPEC.md streams from the card instead.
            apply_set_sample(track, command.u,
                             uint32_t(command.c) | uint32_t(command.d) << 8 |
                                 uint32_t(command.e) << 16,
                             command.a == 2 ? 2 : 1);
            break;

        case Cmd::stage_sample:
            // Kept for the held kit it was staged for, and only that one: one for a kit since
            // dropped is let go here, and the main context releases its range when it sees the
            // kit was not taken (Status::section_kit_staged).
            if (section_kit_entry_ >= 0 && command.b == section_kit_hand_) {
                StagedSample &staged = staged_[track];
                staged.offset = command.u;
                staged.frames = uint32_t(command.c) | uint32_t(command.d) << 8 |
                                uint32_t(command.e) << 16;
                staged.channels = command.a == 2 ? 2 : 1;
                staged.valid = true;
            }
            break;

        case Cmd::set_stream: {
            // The head is checked against the region exactly as set_sample's buffer is.
            const StreamInfo &info = stream_inbox_[track];
            const int channels = info.channels == 2 ? 2 : 1;
            const uint32_t head_bytes = info.head_frames * uint32_t(channels) * 2u;
            const bool usable = sample_region_ != nullptr && info.head_frames != 0 &&
                                info.head_frames <= uint32_t(Sampler::kMaxFrames) &&
                                info.head_offset % sizeof(int16_t) == 0 &&
                                info.head_offset <= sample_region_bytes_ &&
                                head_bytes <= sample_region_bytes_ - info.head_offset &&
                                info.frame_bytes != 0 && info.frame_bytes <= 8 &&
                                info.encoding != 0 && info.encoding < uint8_t(PcmFormat::count);
            if (!usable) {
                status_.bump_refused();
                break;
            }
            const int16_t *head = sample_region_ + info.head_offset / sizeof(int16_t);
            const float rate = float(info.rate);
            stop_stream(track);
            Sampler &sampler = pool_[track].sampler;
            sampler.set_stream(head, info.head_frames, info.total_frames, channels, rate,
                               &fifos_[track]);
            status_.slice_points[track].store(0, std::memory_order_relaxed);   // never sliced
            // GRAIN plays what is resident: the head. A grain cloud jumps about the file, which
            // a stream cannot do.
            pool_[track].grain.set_sample(head, info.head_frames, channels, rate);
            if (!sampler.streaming()) {
                status_.bump_refused();
                break;
            }
            StreamState &st = stream_state_[track];
            st.on = true;
            streams_on_ = uint8_t(streams_on_ | 1u << track);
            st.attached = false;
            st.encoding = info.encoding;
            st.frame_bytes = info.frame_bytes;
            st.carry = 0;
            st.total = info.total_frames;
            st.restarts_seen = sampler.stream_restarts();
            st.late_seen = sampler.stream_late();
            // Ask for the stream: the card side opens it after the head and attaches.
            st.want = uint16_t(st.want + 1u);
            status_.stream_want[track].store(st.want, std::memory_order_release);
            break;
        }

        case Cmd::stream_attach: {
            StreamState &st = stream_state_[track];
            const uint16_t answered = uint16_t(command.a | uint16_t(command.b) << 8);
            // An answer to an older request is stale: the stream it opened was for a restart
            // that has since been superseded, and the card side is already reopening.
            if (st.on && answered == st.want) {
                st.attached = true;
                st.carry = 0;
            }
            break;
        }

        case Cmd::audition_start: {
            // A start while one plays replaces it; the card side only posts one after the last
            // has ended (its epoch), so this is belt and braces.
            const AuditionInfo &info = audition_inbox_;
            if (audition_on_) end_audition();
            const bool ok = info.frame_bytes != 0 && info.frame_bytes <= 8 &&
                            audition_.start(info.total_frames, int(info.channels), info.step);
            if (!ok) {
                // Refused: the card side is waiting for an epoch before it closes the stream.
                end_audition();
                status_.bump_refused();
                break;
            }
            audition_encoding_ = info.encoding;
            audition_frame_bytes_ = info.frame_bytes;
            audition_carry_ = 0;
            audition_on_ = true;
            break;
        }

        case Cmd::audition_stop:
            // Faded over the next block; the epoch moves when the fade is done (process).
            audition_.stop();
            break;

        case Cmd::jam_start:
            // The card side has created the writer; from this block on it gets the master.
            jam_on_ = true;
            break;

        case Cmd::stems_start:
            stems_on_ = true;
            sync_stems();
            break;

        case Cmd::stems_stop:
            // As jam_stop: stop writing, then say so.
            stems_on_ = false;
            sync_stems();   // the planes stay on while USB's Out 1-8 take them
            stems_epoch_ = uint8_t(stems_epoch_ + 1u);
            status_.stems_epoch.store(stems_epoch_, std::memory_order_release);
            break;

        case Cmd::jam_stop:
            // Stop writing FIRST, then say so: the card side closes the file the moment it sees
            // the epoch move. Bumped even when nothing was being written, so a stop the card side
            // is waiting on always ends.
            jam_on_ = false;
            jam_epoch_ = uint8_t(jam_epoch_ + 1u);
            status_.jam_epoch.store(jam_epoch_, std::memory_order_release);
            break;

        default:
            return false;
    }
    return true;
}

// RESAMPLE and freeze: the capture buffer.
bool Engine::apply_capture(const Command &command, int track, int) {
    switch (command.cmd) {
        case Cmd::resample_arm: {
            // Bars into FRAMES, here, because only this side knows the tempo in samples. A bar
            // is kTicksPerBar ticks whatever the pattern's length is -- a resample is a length of
            // TIME, not a number of passes, so a 7-step pattern still gives bars you can loop.
            // `a` 0 is a FREE take (review 2026-11-30, proposal 6): as long as the buffer holds,
            // begun now rather than on a bar line, and ended by resample_finish.
            const bool free_take = command.a == 0 && command.b != 3;
            const int bars = command.a < 1 ? 1 : (command.a > 8 ? 8 : int(command.a));
            const float frames = free_take ? float(capture_.capacity())
                                           : float(bars) * float(kTicksPerBar) * samples_per_tick_;
            // AUTO REC: the input only, with a threshold (core/autorec.hpp). It waits for the
            // input rather than a bar, so it needs no transport; `a` 0 is FREE.
            const float threshold = command.b == 1 ? auto_rec_gain(command.c) : 0.0f;
            if (threshold > 0.0f) {
                const bool free = command.a == 0;
                if (looper_.holding() || (!free && frames < 1.0f) ||
                    !capture_.arm_auto(free ? 0u : uint32_t(frames), threshold, free)) {
                    status_.bump_refused();
                    break;
                }
                resample_bars_ = uint8_t(free ? 0 : bars);
                capture_input_ = true;
                capture_track_ = -1;
                capture_prechain_ = false;
                break;
            }
            // A freeze's take (b 3) refused says so on a counter of its own, which the main
            // context watches rather than waiting for the take (Status::freeze_refused).
            const bool freeze = command.b == 3;
            if (frames < 1.0f) {
                status_.bump_refused();          // the tempo has not settled yet
                if (freeze) status_.bump_freeze_refused();
                break;
            }
            // `b` 2 is one track, `command.track`: a mono take of that track alone. 3 is the
            // same before the track's insert chain: a freeze (dsp/frozen.hpp). A frozen track
            // is not running its machine, so freezing it again would record the loop it plays:
            // refused, as the UI's FROZEN row already is.
            const bool from_track = command.b == 2 || command.b == 3;
            if (freeze && frozen_[track].on()) {
                status_.bump_refused();
                if (freeze) status_.bump_freeze_refused();
                break;
            }
            // The looper holds the buffer (dsp/looper.hpp) until its loop is thrown away.
            if (looper_.holding()) {
                status_.bump_refused();
                if (freeze) status_.bump_freeze_refused();
                break;
            }
            if (!capture_.arm(uint32_t(frames), from_track ? 1 : 2)) {
                status_.bump_refused();          // a take is running, or one is waiting for the card
                if (freeze) status_.bump_freeze_refused();
                break;
            }
            // Written and cleared, but nothing reads it: the take's length is the `frames`
            // handed to capture_.arm(). A mutation run found it (docs/MUTATION.md); it is kept as
            // the record of what was asked for, for a future RESAMPLE screen to show.
            resample_bars_ = uint8_t(bars);
            // Chosen at the arm and kept for the take: a source switched halfway would make a
            // take that is half one thing and half another.
            capture_input_ = command.b == 1;
            capture_track_ = from_track ? int8_t(track) : int8_t(-1);
            capture_prechain_ = command.b == 3;
            if (free_take) {
                capture_.begin();
                capture_bar_ = bar_;
                capture_lead_ = 0;
                resample_bars_ = 0;
            }
            break;
        }

        case Cmd::freeze_set: {
            const uint32_t frames = uint32_t(command.c) | uint32_t(command.d) << 8 |
                                    uint32_t(command.e) << 16;
            const uint32_t bytes = frames * uint32_t(sizeof(int16_t));      // mono
            // Checked against the region before a pointer is formed, as set_sample is.
            const bool usable = sample_region_ != nullptr && frames != 0 &&
                                command.u % sizeof(int16_t) == 0 &&
                                command.u <= sample_region_bytes_ &&
                                bytes <= sample_region_bytes_ - command.u;
            const int16_t *data =
                usable ? sample_region_ + command.u / sizeof(int16_t) : nullptr;
            const bool set = data != nullptr && frozen_[track].set(data, frames, command.a,
                                                                   capture_bar_, capture_lead_, bar_);
            frozen_on_ = uint8_t(frozen_[track].on() ? frozen_on_ | 1u << track
                                                     : frozen_on_ & ~(1u << track));
            if (!set) {
                status_.bump_refused();
                break;
            }
            // The machine stops here: its voices would otherwise sit unrendered in it (and in
            // VA POLY's shared budget) until the unfreeze.
            if (machines_[track] != nullptr) machines_[track]->kill_all();
            status_.frozen.store(uint8_t(status_.frozen.load(std::memory_order_relaxed) |
                                         (1u << track)),
                                 std::memory_order_relaxed);
            break;
        }

        case Cmd::freeze_clear:
            frozen_[track].clear();
            frozen_on_ = uint8_t(frozen_on_ & ~(1u << track));
            status_.frozen.store(uint8_t(status_.frozen.load(std::memory_order_relaxed) &
                                         ~(1u << track)),
                                 std::memory_order_relaxed);
            // Always bumped, frozen or not: the main context waits for it before giving the
            // slot back, and a clear for a track that never froze must not leave it waiting.
            status_.bump_freeze_epoch(track);
            break;

        case Cmd::resample_cancel:
            capture_.cancel();
            resample_bars_ = 0;
            break;

        case Cmd::resample_finish:
            capture_.finish();
            break;

        case Cmd::resample_release:
            // The card has the take. This is the only thing that frees the buffer, which is why
            // it is a command and not a method: the buffer belongs to the audio side.
            capture_.release();
            break;

        default:
            return false;
    }
    return true;
}

// --- the kit, between the project and the machines ------------------------
//
// `params_` is what the machines read and what a knob turns; `project_.kit` is what a file
// holds. They are deliberately separate structures -- one belongs to dsp/, the other to core/ --
// so these two functions are the only place they meet.

void Engine::kit_from_params() {
    for (int t = 0; t < kTracks; t++) {
        KitTrack &track = project_.kit.tracks[t];
        for (int i = 0; i < kTrackParams; i++) track.params[i] = params_[t].v[i];
        for (int p = kMixFirst; p < kMixEnd; p++) kit_mix_from_param(track, p, params_[t].v[p]);
        track.level = mix_[t].level;
        // `machine` and `sample` are not derived from anything the engine owns yet: a track's
        // machine is fixed at init until M6 makes it switchable, and sample paths arrive with
        // project loading. Leaving them alone keeps what a loaded project said.
    }
}

// The tempo that plays, before VariSpeed: a section's BPM while one is in force, else the
// project's. Clamped to the clock's range.
uint16_t Engine::playing_tempo_centi() const {
    const uint16_t tempo =
        section_tempo_centi_ != 0 ? section_tempo_centi_ : project_.settings.tempo_centi_bpm;
    return tempo < kTempoCentiMin ? uint16_t(kTempoCentiMin)
                                  : (tempo > kTempoCentiMax ? uint16_t(kTempoCentiMax) : tempo);
}

void Engine::apply_mixer_bytes() {
    // 60 / BPM, the length of a beat, which is all dsp/buses.cpp needs to turn the delay's
    // division into a time. The tempo is in centi-BPM, so this is 6000 / centi -- one divide at
    // control rate, through `reciprocal` rather than `/` because that is the rule for every
    // divide in this layer and a knob move is not the place to make an exception.
    const ProjectSettings &settings = project_.settings;
    const uint16_t centi = playing_tempo_centi();
    // VariSpeed runs the clock at the project's tempo times its ratio, so the beat is shorter by
    // the same ratio (exactly 1 at rest).
    const float beat_seconds = 6000.0f * enaga::dsp::reciprocal(float(centi)) * vari_inv_ratio_;

    sends_from_bytes(sends_, settings.sends, beat_seconds);
    master_from_bytes(master_, settings.master);
    master_.kills = uint8_t(settings.eq_kills & kKillAll);
    // The EQ's bands come from the performance layer, which reads these bytes as its base: the
    // morph and the macros go over the knobs. Recomputed before this block's mixer.prepare.
    perform_dirty_ = true;
    // `Mixer::prepare` compares against what it last resolved, so an unchanged struct costs one
    // comparison and a changed one redesigns only what moved. Nothing to do here but hand it
    // over on the next block.
}

void Engine::params_from_kit() {
    // The machines first, because a loaded project names its own: KIT.BIN has held
    // `KitTrack::machine` since M4 and nothing honoured it until machine switching existed, so
    // every project opened with the default kit's eight whatever it had been saved with.
    for (int t = 0; t < kTracks; t++) {
        const uint8_t id = project_.kit.tracks[t].machine;
        machine_id_[t] = id < uint8_t(MachineId::count) ? id : uint8_t(MachineId::kick);
    }
    // Whatever was sounding goes first. A machine the new kit takes off a track is never
    // rendered again, so a voice left in it would freeze and resume if a later kit put that
    // machine back -- Cmd::set_machine silences the machine it leaves for the same reason.
    for (int t = 0; t < kTracks; t++) {
        silence_track(t);
        cc_known_[t] = false;
    }
    rewire_machines();

    for (int t = 0; t < kTracks; t++) {
        // MIX's bytes are the fields KIT.BIN, the factory and a kit recall set.
        kit_mix_to_params(project_.kit.tracks[t]);
        const KitTrack &track = project_.kit.tracks[t];
        for (int i = 0; i < kTrackParams; i++) {
            params_[t].v[i] = track.params[i] > 127 ? uint8_t(127) : track.params[i];
        }
        // Rebuilt from the kit so a loaded project is heard immediately rather than at the next
        // step, which is the same reason Cmd::set_param mirrors into effective_.
        effective_[t] = params_[t];
        mix_[t].level = track.level < 0.0f ? 0.0f : (track.level > 2.0f ? 2.0f : track.level);
        apply_slices(t);
    }
    apply_duck();
}

// SLC on the sampler as the kit says: AUTO's points came with the sample, MAN's are the kit's.
void Engine::apply_slices(int t) {
    const KitTrack &track = project_.kit.tracks[t];
    Sampler &sampler = pool_[t].sampler;
    sampler.set_auto_slices(track.slice_mode == kSliceAuto);
    sampler.set_man_slices(track.slice_man.at, track.slice_man.count,
                           track.slice_mode == kSliceMan);
}

// SLC MAN's points belong to the file they were placed on: a file of another length (swapped,
// trimmed outside, or rewritten) drops them and the track slices AUTO, and the screen says so.
// A stream does not slice, and its length is not the buffer's, so it keeps them.
void Engine::check_slice_man(int t, uint32_t file_frames) {
    KitTrack &track = project_.kit.tracks[t];
    if (track.slice_mode != kSliceMan || track.slice_man.file_frames == file_frames) return;
    track.slice_mode = kSliceAuto;
    track.slice_man = KitSliceMan{};
    apply_slices(t);
    status_.bump_slices_reset(t);
}

void Engine::apply_duck() {
    const KitDuck &duck = project_.kit.duck;
    // Clamped here as well as on read: a kit can also arrive from the factory or a test, and a
    // source past the last track would fire nothing and duck everything.
    duck_source_ = duck.source < kTracks ? int(duck.source) : 0;
    // Divided, at control rate and through the same correctly rounded divide as the depths
    // below: 40 / 1000 is exactly the 0.040f the duck was fixed at, where 8 x 0.005f need not
    // be, and 35 / 100 is exactly its 0.35f. So an old project renders as it did.
    const int hold_ms = int(duck.hold) * kDuckTimeStepMs;
    const int release_ms = int(duck.release) * kDuckTimeStepMs;
    mixer_.set_duck(float(duck.attack_ms) / 1000.0f, float(hold_ms) / 1000.0f,
                    float(release_ms) / 1000.0f);
    for (int t = 0; t < kTracks; t++) {
        const uint8_t depth = project_.kit.tracks[t].duck;
        mix_[t].duck = t == duck_source_ ? 0.0f
                                         : float(depth > kDuckDepthMax ? kDuckDepthMax : depth) /
                                               100.0f;
    }
}

// `Step::length` in frames, which is the only form a machine can use.
//
// core/timing.hpp's table is in SIXTEENTHS OF A STEP and deliberately offers no ticks
// conversion: a sixteenth of a 24-tick step is 1.5 ticks, which the 96 PPQN grid cannot express,
// and a gate does not have to land on the grid because it only decides when a voice is released.
// So the conversion happens here, at control rate, where the tempo is known -- exactly where
// that header says it should.
//
// A length index the pattern should not hold, or a tempo not yet read from the clock, both give
// 0, which means "no gate" and leaves the machine's own envelope in charge. That is what every
// machine did before this field existed, so a bad value degrades to the old behaviour rather
// than to silence.
uint32_t Engine::gate_frames_for(int track, uint8_t length_index) const {
    if (!length_valid(length_index) || samples_per_tick_ <= 0.0f) return 0;

    const int ticks = ticks_per_step(Speed(lane(track).tracks[track].speed));
    const float sixteenths = float(length_sixteenths(length_index));
    // sixteenths/16 of a step, a step being `ticks` ticks. One multiply by 1/16 rather than a
    // divide: this runs per trig, but there is no reason to divide where a constant will do.
    const float frames = sixteenths * float(ticks) * samples_per_tick_ * (1.0f / 16.0f);
    return frames > 0.0f ? uint32_t(frames) : 0u;
}

// --- the performance layer ------------------------------------------------
//
// The kit, then the morph, then the macros, then any throw. In that order on purpose: a scene is
// a sound, a macro is a hand on top of it, and a throw is a moment on top of that.
//
// Nothing here touches `params_`. That is what makes every one of them free to let go of: the
// stored kit is still there, so releasing a throw or sweeping the morph back needs no memory of
// what it was.

static_assert(kMasterEqFirst == int(MasterField::eq_low) && kMasterBands == kKillBands,
              "core/perform.hpp's view of the master EQ bytes and dsp/buses.hpp's disagree");

void Engine::apply_performance() {
    if (!perform_dirty_) return;
    perform_dirty_ = false;

    // The kit as stored.
    for (int t = 0; t < kTracks; t++) {
        for (int p = 0; p < kTrackParams; p++) performed_[t][p] = params_[t].v[p];
    }

    // The scenes, if two are assigned. An empty scene behaves as the kit, so an unassigned slot
    // costs one pass and changes nothing (core/perform.hpp).
    if (scene_a_ < kScenes && scene_b_ < kScenes) {
        // `performed_` holds the live kit (above), which is the end a scene does not store.
        scene_morph(scenes_.scenes[scene_a_], scenes_.scenes[scene_b_], morph_, performed_);
    }

    // The macros, over the morph. Later targets win over earlier ones, which core/perform.hpp
    // calls a consequence rather than a decision.
    for (int m = 0; m < kMacros; m++) {
        macro_apply(macros_.macros[m], macro_position_[m], performed_);
    }

    // A cutoff that the morph or a macro takes down stops at about 100 Hz, the LFO's floor
    // (dsp/lfo.hpp, D9), so a sweep dips the sound and never shuts it off. Only the knob closes
    // a filter all the way: a kit value already under the floor is where the floor sits for
    // that track, so the layers can never lift it, only stop going lower. A step's lock comes
    // later (`fire`) and is the knob's, so it is not floored either.
    for (int t = 0; t < kTracks; t++) {
        const auto id = MachineId(machine_id_[t]);
        const bool va_filter = machine_has_voice_filter(uint8_t(id));
        const int cut = lfo_cutoff_param(va_filter, id != MachineId::midi && !va_filter);
        if (cut < 0) continue;
        const uint8_t floor = lfo_cutoff_floor(cut, va_filter, !va_filter);
        const uint8_t knob = params_[t].v[cut];
        const uint8_t lowest = knob < floor ? knob : floor;
        if (performed_[t][cut] < lowest) performed_[t][cut] = lowest;
    }

    // The master kill EQ's bands, by the same layering: the knobs, the morph, the macros. Into
    // the mixer's settings here, because nothing else rebuilds them when only a macro moves.
    for (int b = 0; b < kMasterBands; b++) {
        performed_master_[b] = project_.settings.master[kMasterEqFirst + b];
    }
    if (scene_a_ < kScenes && scene_b_ < kScenes) {
        scene_morph_master(scenes_.scenes[scene_a_], scenes_.scenes[scene_b_], morph_,
                           performed_master_);
    }
    for (int m = 0; m < kMacros; m++) {
        macro_apply_master(macros_.macros[m], macro_position_[m], performed_master_);
    }
    for (int b = 0; b < kMasterBands; b++) {
        const uint8_t field = uint8_t(int(MasterField::eq_low) + b);
        master_field_set(master_, field, master_value_from_byte(field, performed_master_[b]));
    }

    // REL ALL (core/moveall.hpp), over the macros: every track's release bytes moved by the same
    // count. At 0 nothing is touched, so rest is the kit, the morph and the macros to the bit.
    if (rel_all_ != 0) {
        for (int t = 0; t < kTracks; t++) {
            uint8_t release[2];
            const int n = machine_release_params(machine_id_[t], release);
            for (int i = 0; i < n; i++) {
                performed_[t][release[i]] = rel_all_byte(performed_[t][release[i]], rel_all_);
            }
        }
    }

    // The throw, over everything: it is the most immediate thing on the panel and should not be
    // argued with by a macro. Send A is the delay and send B the reverb (dsp/chain.hpp).
    if (throw_bus_ != 0 && throw_track_ >= 0 && throw_track_ < kTracks) {
        const int param = page_first(Page::fx) + (throw_bus_ == 1 ? 2 : 3);
        performed_[throw_track_][param] = 127;
    }

    // The performance mixer's sends (core/perffx.hpp): every track into the delay or the reverb,
    // raised to at least the plan's byte. Raised, never lowered, so a track already sending more
    // keeps it, and amount 0 raises nothing.
    if (perf_plan_.send_delay > 0 || perf_plan_.send_reverb > 0) {
        const int delay = page_first(Page::fx) + 2;
        const int reverb = page_first(Page::fx) + 3;
        for (int t = 0; t < kTracks; t++) {
            if (performed_[t][delay] < perf_plan_.send_delay) performed_[t][delay] = perf_plan_.send_delay;
            if (performed_[t][reverb] < perf_plan_.send_reverb) performed_[t][reverb] = perf_plan_.send_reverb;
        }
    }
}

// The plan's overrides on copies of the sends and the master (core/perffx.hpp): the DJ filter
// replaced, the feedback and the decay raised, the kill EQ's LOW lowered.
void Engine::apply_perf_plan(SendSettings &sends, MasterSettings &master) const {
    const PerfPlan &plan = perf_plan_;
    if (plan.dj_on) master.dj = plan.dj;
    if (plan.eq_low < master.eq_low) master.eq_low = plan.eq_low;
    if (plan.delay_feedback > sends.delay_feedback) sends.delay_feedback = plan.delay_feedback;
    if (plan.reverb_decay_s > sends.reverb_decay_s) sends.reverb_decay_s = plan.reverb_decay_s;
}

// --- pattern changes ------------------------------------------------------

void Engine::pattern_replaced(int bank, int slot) {
    arr_touched(arr_, arr_backup_, bank, slot);   // written whole by hand: ARR UNDO keeps it
    if (bank != int(project_.bank) || slot != int(project_.slot)) {
        // Track Launch: a lane borrowing the slot just written plays the new part from its step
        // 1, measured again, as a launch would.
        const uint8_t here = lane_source(bank, slot);
        bool any = false;
        for (int t = 0; t < kTracks; t++) {
            if (!lane_borrowed(project_, t) || project_.settings.lane_source[t] != here) continue;
            any = true;
            lane_origin_[t] = tick_ + 1;     // step 1 on the next tick
            lane_follows_ = uint8_t(lane_follows_ & ~(1u << t));
            scheduler_.reset_lane(t, true);
            int keep = 0;
            for (int i = 0; i < deferred_count_; i++) {
                if (deferred_[i].track != uint8_t(t)) deferred_[keep++] = deferred_[i];
            }
            deferred_count_ = keep;
            span_[t].on = false;
            slide_count_[t] = 0;
        }
        if (any) reconfigure();
        return;
    }
    undo_.clear();               // the history belonged to the steps just replaced
    evolve_stop_all();           // and HOME to the steps before them
    scheduler_.reset(true);
    reconfigure();
    // DOUBLE changes the master length, and so may a copy: the boundary is measured again, or
    // a chain entry ends where the pattern's old length did.
    boundary_known_ = false;
    deferred_count_ = 0;
    span_clear();   // and the rolls of spanning ratchets
}

void Engine::switch_pattern(int bank, int slot) {
    if (!project_index_valid(bank, slot)) return;
    if (bank == int(project_.bank) && slot == int(project_.slot)) return;
    // ARR REC: the pass of the pattern being left ends here (resolve_tick's next tick).
    arr_switched_ = true;

    // EVOLVE: in ORBIT the pattern being left goes back to HOME, so leaving it never leaves it
    // changed; DRIFT leaves it where it wandered. Either way every evolving track then re-homes
    // on the pattern arriving and carries on -- in the blocks after this one, a track a block
    // (evolve_switch_step). A switch still waiting from before is finished first.
    evolve_switch_settle();
    for (int t = 0; t < kTracks; t++) {
        if (!evolve_[t].on()) continue;
        const uint8_t bit = uint8_t(1u << t);
        evolve_switch_period_[t] = evolve_[t].period;
        evolve_switch_pending_ = uint8_t(evolve_switch_pending_ | bit);
        if (evolve_mode_ == EvolveMode::orbit) evolve_switch_orbit_ = uint8_t(evolve_switch_orbit_ | bit);
        evolve_[t].period = 0;           // paused until its turn: no pass counts, no turn
    }
    evolve_switch_bank_ = project_.bank;
    evolve_switch_slot_ = project_.slot;

    const int old_bank = int(project_.bank);
    const int old_slot = int(project_.slot);
    project_.bank = uint8_t(bank);
    project_.slot = uint8_t(slot);
    // PROG CHG OUT: the new pattern's number, whoever changed it -- a press, a queue landing, a
    // chain moving on, a program change in. Sent at once, ahead of the new pattern's first notes.
    if (project_.settings.program_out) {
        program_pending_ = int16_t(bank * kPatternsPerBank + slot);
        send_program_pending();
    }
    // Track Launch: unpinned lanes come home to the new pattern's parts and restart with it; a
    // pinned lane keeps what it plays, and its place. A lane that followed the pattern's start
    // and is kept gets that start as its own, since `origin_` is about to move.
    const uint8_t restarted = launch_pattern_changed(project_, old_bank, old_slot);
    for (int t = 0; t < kTracks; t++) {
        const uint8_t bit = uint8_t(1u << t);
        if ((restarted & bit) != 0) {
            lane_follows_ = uint8_t(lane_follows_ | bit);
        } else if ((lane_follows_ & bit) != 0) {
            lane_origin_[t] = origin_;
            lane_follows_ = uint8_t(lane_follows_ & ~bit);
        }
    }

    // The undo history belonged to the pattern just left. Restoring it over this one would
    // overwrite a different pattern with another's steps, which core/undo.hpp's clear() exists
    // to prevent -- its own header asks for exactly this call.
    undo_.clear();
    // And LOCK's swap-back, for the same reason: it holds the pattern just left.
    locks_.pattern_changed();

    // A pattern change is what the 1ST condition tests for, and the scheduler's PRE/NEI chain
    // was resolved against a pattern that is no longer playing. Not for a pinned lane, which
    // plays on as it was.
    for (int t = 0; t < kTracks; t++) {
        if ((restarted >> t & 1u) != 0) scheduler_.reset_lane(t, true);
    }
    reconfigure();
    clear_slides();

    // Ratchet hits still waiting belong to a step of the pattern just left. Fired later, they
    // would read THIS pattern's locks and chord at that step index (`fire` reads the live
    // pattern), which is a hit of neither pattern.
    deferred_count_ = 0;
    span_clear();   // and the rolls of spanning ratchets

    // The new pattern's master length makes the old boundary meaningless, and deriving the new
    // one needs a tick, which only resolve_tick has.
    boundary_known_ = false;

    evolve_turned_ = 0;
}

// One track's share of a switch's EVOLVE bookkeeping (switch_pattern): the pattern it left back
// to HOME in ORBIT, then HOME taken from the pattern playing, at the period it had.
void Engine::evolve_switch_track(int t) {
    const uint8_t bit = uint8_t(1u << t);
    if ((evolve_switch_pending_ & bit) == 0) return;
    evolve_switch_pending_ = uint8_t(evolve_switch_pending_ & ~bit);
    const int period = int(evolve_switch_period_[t]);
    if ((evolve_switch_orbit_ & bit) != 0) {
        evolve_switch_orbit_ = uint8_t(evolve_switch_orbit_ & ~bit);
        evolve_[t].period = uint8_t(period);
        evolve_home(evolve_[t], project_.patterns[evolve_switch_bank_][evolve_switch_slot_], t);
    }
    evolve_keep(evolve_[t]);
    evolve_set(evolve_[t], live(), t, period);
}

void Engine::evolve_switch_step() {
    if (evolve_switch_pending_ == 0) return;
    for (int t = 0; t < kTracks; t++) {
        if ((evolve_switch_pending_ >> t & 1u) != 0) {
            evolve_switch_track(t);
            return;
        }
    }
}

void Engine::evolve_switch_settle() {
    if (evolve_switch_pending_ == 0) return;
    for (int t = 0; t < kTracks; t++) evolve_switch_track(t);
}

// A bar started. The only thing that waits for one is a mute change armed for it.
// Cut a track dead: its voices, and its insert chain's filter and lo-fi state. A track stops
// being rendered the moment its machine goes idle, so the chain is frozen with whatever energy
// its filters held at the cut -- harmless after a natural decay, but after a kill it was a
// stored transient that played out on the track's next note (a kick at LVL 0 came out at 0.42).
void Engine::silence_track(int track) {
    if (machines_[track] != nullptr) machines_[track]->kill_all();
    mixer_.chain(track).clear_state();
    // Its MIDI notes too: every caller -- a mute, a machine switch, a kit recall or load, the
    // second STOP -- is a case where an outboard synth must stop with the track.
    midi_out_.release_track(midi_sink_, track);
}

// Mutes change here and nowhere else. A muted track is not rendered at all (that is the CPU it
// saves), so a voice left in its machine would freeze mid-note and resume on unmute. Newly muted
// tracks are therefore silenced on the spot.
void Engine::apply_mutes(uint8_t state) {
    for (int t = 0; t < kTracks; t++) {
        const bool now = (state >> t & 1u) != 0;
        if (now && !muted_[t]) silence_track(t);
    }
    mute_state_apply(state, muted_);
    // PROJECT.BIN's copy, so a save keeps the mutes as they stand (core/project.hpp).
    project_.settings.live_mutes = mute_state_capture(muted_);
}

void Engine::on_bar() {
    uint8_t state = 0;
    if (mute_latch_release(mute_latch_, state)) apply_mutes(state);

    // And an armed take starts HERE, on the bar line, which is the whole reason resampling has
    // an armed state at all: a take that begins under the user's finger does not loop, and a
    // round number of bars is what makes it a loop. dsp/capture.hpp keeps the bar out of the
    // buffer deliberately -- it only knows how to be armed and then to run for exactly as long
    // as it was told -- so this is the one place that decides when.
    //
    // Where the bar line is, in frames from this block's start: the tick's frame, less however
    // far into the bar the tick is. That is 0 ticks on an ordinary bar line; the first tick after
    // a start or a relocate may land mid-bar, and then the bar line was before this block.
    const uint32_t into = tick_now_ - bar_ * kTicksPerBar;
    const int32_t bar_line = int32_t(tick_frame_) - int32_t(float(into) * samples_per_tick_);

    const bool was_armed = capture_.armed();
    capture_.begin();
    if (was_armed && capture_.recording()) {
        capture_bar_ = bar_;
        capture_lead_ = bar_line;        // the take records this whole block, from frame 0
    }

    // Frozen tracks come back into time on their own bars (dsp/frozen.hpp), and so does the
    // master looper, which also starts an armed take here.
    for (int t = 0; t < kTracks; t++) frozen_[t].on_bar(bar_, bar_line);
    looper_.on_bar(bar_, bar_line);
    // And BAR zones (dsp/sample.hpp, on_bar): the samplers' one clock, which every track's
    // reads, playing or not, so one switched to SAMPLE mid-bar knows where the bar is; and each
    // sampler's playing BAR zones put in place.
    sampler_clock_.on_bar(bar_, bar_line);
    for (int t = 0; t < kTracks; t++) pool_[t].sampler.on_bar(bar_, bar_line);
}

void Engine::cross_boundary(uint32_t boundary) {
    // EVOLVE first, on the pattern that just finished a pass: a chain that moves on below
    // re-homes every evolving track on the next pattern (switch_pattern).
    evolve_passes();

    if (!chain_.active) return;

    // Song mode: the last pass of the last entry has ended. The song goes back to entry 1 for
    // the next PLAY and is silent until then; the main context sees `song_end` and stops the
    // transport (only it can). Releasing here rather than waiting for its Cmd::stop is what
    // keeps the step on this boundary from sounding in the block or two before that arrives.
    if (project_.settings.chain_song && chain_at_end(project_, chain_)) {
        if (chain_start(project_, chain_)) {
            switch_pattern(int(project_.chain[chain_.entry].bank),
                           int(project_.chain[chain_.entry].slot));
            chain_entry_started();
        }
        origin_ = boundary;
        song_over_ = true;
        for (int t = 0; t < kTracks; t++) {
            if (machines_[t]) machines_[t]->release_all();
            seq_arp_[t].on = false;
        }
        deferred_count_ = 0;
        span_clear();   // and the rolls of spanning ratchets
        status_.bump_song_end();
        return;
    }

    uint8_t bank = 0, slot = 0;
    // chain_advance reports a PATTERN change, not an entry change, so a chain that repeats one
    // pattern returns false here and nothing is switched -- which is what keeps 1ST from firing
    // on every pass of a one-pattern chain (core/queue.hpp).
    if (chain_advance(project_, chain_, bank, slot)) {
        switch_pattern(bank, slot);
        // The next entry starts on the boundary the last one ended on, at its step 1.
        origin_ = boundary;
    }
    // A new entry (or a one-entry chain's next pass of it) recalls its mutes on the boundary.
    if (chain_.played == 0) chain_entry_started();
}

// The last kEvolveLeadTicks ticks of a pass: one evolving track whose turn it is turns now.
//
// Spread out because a turn is not free. Eight tracks turning on the boundary itself, all in one
// audio block, took scenario_gen's peak from 29.6% to 65.9% (cl6x); one track a tick puts at most
// one turn in a block at any tempo this clock runs (a tick is 2 ms at 300 BPM, a block 1.33 ms).
// Turning a few ticks early changes nothing anyone hears: the pass's last step was resolved
// before the window opens unless the track runs faster than 3x, and then it is that step's
// variation a tick sooner.
void Engine::evolve_lead() {
    evolve_switch_settle();
    for (int t = 0; t < kTracks; t++) {
        const uint8_t bit = uint8_t(1u << t);
        if ((evolve_turned_ & bit) != 0 || !evolve_due(evolve_[t])) continue;
        evolve_turned_ = uint8_t(evolve_turned_ | bit);
        // EVOLVE pauses on a lane playing another pattern's part (core/launch.hpp): its own
        // part is not heard, and the borrowed one is read-only.
        if (lane_borrowed(project_, t)) continue;
        if (evolve_turn(evolve_[t], live(), t, evolve_mode_, evolve_kind_, int(evolve_amount_),
                        evolve_variant_++)) {
            status_.bump_evolve_turns();
        }
        return;
    }
}

// A pass of the pattern has ended. A track that turned in the lead has counted it; one that was
// due and did not get there (a transport that jumped past the window) turns now; the rest count.
void Engine::evolve_passes() {
    evolve_switch_settle();
    bool turned = false;
    for (int t = 0; t < kTracks; t++) {
        if (!evolve_[t].on() || (evolve_turned_ >> t & 1u) != 0) continue;
        if (lane_borrowed(project_, t)) continue;   // paused, as in evolve_lead
        if (!evolve_due(evolve_[t])) {
            evolve_count(evolve_[t]);
            continue;
        }
        if (evolve_turn(evolve_[t], live(), t, evolve_mode_, evolve_kind_, int(evolve_amount_),
                        evolve_variant_++)) {
            turned = true;
        }
    }
    evolve_turned_ = 0;
    if (turned) status_.bump_evolve_turns();
}

void Engine::evolve_stop_all() {
    evolve_switch_settle();
    for (int t = 0; t < kTracks; t++) evolve_keep(evolve_[t]);
    evolve_turned_ = 0;
    evolve_to_settings();
}

GenType Engine::gen_type(int track) const {
    if (track < 0 || track >= kTracks) return GenType::mono;
    return gen_type_resolve(project_.settings.gen_type[track], machine_id_[track],
                            pool_[track].sampler.slices());
}

// What GEN reads of each track for its ensemble (core/generate.hpp): skipped when muted or
// playing another pattern's lane, the type, the OSC page's SUB, SNARE's CLP, and the slices or
// zones a SAMPLE track picks by note.
void Engine::gen_infos(GenTrackInfo (&info)[kTracks]) const {
    for (int t = 0; t < kTracks; t++) {
        GenTrackInfo &i = info[t];
        const uint8_t machine = machine_id_[t];
        i.skip = muted_[t] || lane_borrowed(project_, t);
        i.type = gen_type(t);
        i.sub = machine_reads_osc(machine) ? params_[t].v[kKitAsrEnd + 2] : uint8_t(0);
        i.clp = machine_is_snare(machine) ? params_[t].v[3] : uint8_t(0);
        i.opn = machine_is_hat(machine) ? params_[t].v[kKitArpEnd + 3] : uint8_t(0);
        i.slices = 0;
        i.zones = false;
        if (machine == uint8_t(MachineId::sample)) {
            const int zones = pool_[t].sampler.zone_count();
            const int slices = zones >= 2 ? zones : pool_[t].sampler.slice_count();
            i.slices = uint8_t(slices > 64 ? 64 : slices < 0 ? 0 : slices);
            i.zones = zones >= 2;
        }
    }
}

// --- GEN off the audio path (core/genjob.hpp) ---------------------------------------------------

// Main context. The copy of the live pattern and of the tracks' info may tear against a block
// that writes them while this runs; the audio side compares both before it takes the part
// (gen_write), so a torn copy only costs the part being written there instead.
bool Engine::gen_offer(Command &command) {
    command.e = 0;
    if (command.cmd != Cmd::generate && command.cmd != Cmd::generate_all) return false;
    if (command.track >= kTracks) return false;
    const uint32_t offered = gen_offered_.load(std::memory_order_relaxed);
    if (gen_taken_.load(std::memory_order_acquire) != offered) return false;   // not back yet
    GenJob &job = gen_job_;
    job.all = command.cmd == Cmd::generate_all;
    job.track = command.track;
    job.settings = GenSettings::make(int(command.a), int(command.b), int(command.c),
                                     int(command.d));
    job.variant = command.u;
    gen_infos(job.info);
    if (!job.all) job.info[command.track].skip = false;
    job.before = live();
    gen_job_run(job);
    command.e = kGenOffered;
    gen_offered_.store(offered + 1u, std::memory_order_release);
    return true;
}

// Main context, after a marked command failed to post: no command will take the slot, and the
// audio side reads it only for one, so it is the main context's to hand back.
void Engine::gen_withdraw() {
    gen_offered_.store(gen_taken_.load(std::memory_order_acquire), std::memory_order_release);
}

const GenJob *Engine::gen_offered(const Command &command) const {
    if (command.e != kGenOffered) return nullptr;
    if (gen_offered_.load(std::memory_order_acquire) == gen_taken_.load(std::memory_order_relaxed)) {
        return nullptr;                       // nothing in the slot: written here instead
    }
    return &gen_job_;
}

void Engine::gen_hand_back(const Command &command) {
    if (command.e != kGenOffered ||
        (command.cmd != Cmd::generate && command.cmd != Cmd::generate_all)) {
        return;
    }
    gen_taken_.store(gen_offered_.load(std::memory_order_acquire), std::memory_order_release);
}

int Engine::gen_write(const Command &command, int track, const GenSettings &settings) {
    const bool all = command.cmd == Cmd::generate_all;
    // In the ensemble (core/generate.hpp): each track's role read off the others. GEN writes its
    // own track even when it is muted; GEN ALL passes over the muted and the borrowed.
    GenTrackInfo info[kTracks];
    gen_infos(info);
    if (!all) info[track].skip = false;
    const GenJob *job = gen_offered(command);
    if (job != nullptr && gen_job_fits(*job, all, track, settings, command.u, live(), info)) {
        if (job->changed != 0) live() = job->after;
        gen_parts_taken_.store(gen_parts_taken_.load(std::memory_order_relaxed) + 1u,
                               std::memory_order_release);
        return job->changed;
    }
    // Written as an ensemble (review of 2026-11-30, proposal 2): the kicks, then the bass off
    // them, then the answers in the bass's gaps.
    if (all) return generate_all(live(), info, settings, command.u);
    return generate_track(live(), track, gen_type(track), settings, command.u,
                          gen_context(live(), info, track))
               ? 1
               : 0;
}

// The project's copy, which is what PROJECT.BIN saves (core/project.hpp). Written whenever the
// engine's own state changes, as `midi_out` is.
void Engine::evolve_to_settings() {
    ProjectSettings &s = project_.settings;
    for (int t = 0; t < kTracks; t++) s.evolve_period[t] = evolve_period(t);
    s.evolve_mode = uint8_t(evolve_mode_);
    s.evolve_kind = uint8_t(evolve_kind_);
    s.evolve_amount = evolve_amount_;
}

// A project has just loaded: EVOLVE as its file says, HOME being the pattern as loaded.
void Engine::evolve_from_settings() {
    const ProjectSettings &s = project_.settings;
    evolve_switch_pending_ = 0;          // a switch's bookkeeping belonged to the project replaced
    evolve_switch_orbit_ = 0;
    evolve_mode_ = s.evolve_mode < uint8_t(EvolveMode::count) ? EvolveMode(s.evolve_mode)
                                                             : EvolveMode::orbit;
    evolve_kind_ = s.evolve_kind < uint8_t(Mutation::count) ? Mutation(s.evolve_kind)
                                                           : Mutation::velocity;
    evolve_amount_ = s.evolve_amount > 100 ? uint8_t(100) : s.evolve_amount;
    evolve_turned_ = 0;
    for (int t = 0; t < kTracks; t++) {
        evolve_keep(evolve_[t]);
        evolve_set(evolve_[t], live(), t, int(s.evolve_period[t]));
    }
    status_.bump_evolve_loaded();
}

// A chain entry has just started: its mute recall, if it has one, now (song mode), and its
// section fields (core/project.hpp, SectionExtra). Every `--` leaves what the hands set alone.
// Whatever the last entry rode is let go: a section's morph is its own or the hand's.
void Engine::chain_entry_started() {
    morph_ride_stop();
    // The entry's PERF lane moves, from its first tick (core/perflane.hpp).
    perf_lane_restart(tick_, 0);
    const int state = chain_entry_mutes(project_, chain_);
    if (state >= 0) apply_mutes(project_.settings.mute_states[state]);
    const SectionExtra *section = chain_entry_section(project_, chain_);
    // KIT first, so the scene and the morph below move the kit this section plays. A kit held
    // for another entry is stale (the chain was edited or jumped); one this entry wants and did
    // not get is asked for late.
    const bool wants_kit = section != nullptr && section->kit != 0;
    bool kit_landed = false;
    section_kit_wanted_ = -1;
    if (section_kit_entry_ >= 0) {
        kit_landed = wants_kit && section_kit_entry_ == int(chain_.entry);
        section_kit_let_go(kit_landed ? 1 : 0);
    }
    if (wants_kit && !kit_landed) {
        section_kit_wanted_ = int(chain_.entry);
        status_.section_kit_missed_entry.store(chain_.entry, std::memory_order_relaxed);
        status_.section_kit_missed.store(
            uint8_t(status_.section_kit_missed.load(std::memory_order_relaxed) + 1),
            std::memory_order_release);
    }
    if (section == nullptr || section_empty(*section)) return;
    if (section->cap != 0) apply_mutes(section->mask);
    if (section->scene != 0 && section->scene <= kScenes) {
        scene_b_ = uint8_t(section->scene - 1);
        project_.settings.scene_b = scene_b_;
        perform_dirty_ = true;
    }
    if (section->morph == kSectionMorphSnap || section->morph == kSectionMorphSnapA) {
        morph_ = section->morph == kSectionMorphSnap ? kMorphScale : 0;
        perform_dirty_ = true;
    } else if (section->morph == kSectionMorphRide || section->morph == kSectionMorphBack) {
        // Over the whole entry: its repeats times the pattern's pass, from where the morph is.
        const uint32_t repeats = project_.chain[chain_.entry].repeats;
        const uint32_t length = repeats * uint32_t(master_loop_ticks(live()));
        morph_ride_start(section->morph == kSectionMorphRide ? kMorphScale : 0, length);
    }
    if (section->energy != 0) {
        perform_.energy = energy_turn(int8_t(section_energy(section->energy)), 0);
        moves_ramp_[kPerfLaneRampEnergy].on = false;   // a lane ride from the entry before ends
    }
    if (section->morph != kSectionMorphNone) moves_ramp_[kPerfLaneRampMorph].on = false;
    // TRN: the amount, in the unit the FUNC menu's row has now (a LOCK holds it the same way).
    if (section->transpose != 0) {
        transpose_ = transpose_turn(int8_t(section_transpose(section->transpose)), 0);
    }
    // Only the main context may set Enaga's clock: ask, and the UI sets it or says it was refused.
    // The delay follows here, at once; the project's saved tempo is left alone (the review's M1).
    // Under an outside clock the BPM is skipped, so nothing here changes either.
    if (section->bpm != 0) {
        status_.bump_tempo_due(section->bpm);
        if (enaga::clock::source() == ENAGA_CLOCK_INTERNAL) {
            section_tempo_centi_ = section->bpm;
            apply_mixer_bytes();
        }
    }
    status_.bump_section_event();
}

void Engine::section_kit_let_go(uint8_t landed) {
    uint8_t staged = 0;
    if (landed != 0) {
        section_kit_wanted_ = -1;
        take_kit(section_kit_);
        params_from_kit();
        perform_dirty_ = true;      // as Cmd::kit_recall: else the old kit goes on playing
        // The samples the main context loaded during the section before (Cmd::stage_sample),
        // so the section's first hit plays its own file; the rest reload after the boundary.
        for (int t = 0; t < kTracks; t++) {
            if (!staged_[t].valid) continue;
            slice_inbox_[t] = staged_slice_inbox_[t];
            zone_inbox_[t].count = 0;
            apply_set_sample(t, staged_[t].offset, staged_[t].frames, staged_[t].channels);
            staged = uint8_t(staged | (1u << t));
        }
    }
    for (int t = 0; t < kTracks; t++) staged_[t].valid = false;
    section_kit_entry_ = -1;
    status_.section_kit_staged.store(staged, std::memory_order_relaxed);
    status_.section_kit_landed.store(landed, std::memory_order_relaxed);
    status_.section_kit_done.store(section_kit_hand_, std::memory_order_release);
}

// MRP RIDE and BACK: the morph from where it is to `to` over `length` ticks, one step a tick in
// resolve_tick. The rate is worked out once here, in 1/65536 of a morph unit a tick, because this
// chip has no integer divide and a tick comes every 2 ms at 300 BPM.
void Engine::morph_ride_start(uint16_t to, uint32_t length) {
    ride_from_ = morph_;
    ride_to_ = to;
    ride_start_ = tick_;
    ride_length_ = length < 1u ? 1u : length;
    const int32_t span = int32_t(to) - int32_t(morph_);
    ride_rate_ = int32_t((int64_t(span) * 65536) / int64_t(ride_length_));
    ride_on_ = true;
    status_.morph_riding.store(1, std::memory_order_relaxed);
}

void Engine::morph_ride_stop() {
    ride_on_ = false;
    status_.morph_riding.store(0, std::memory_order_relaxed);
}

// The ride's position at `tick`. Ends exactly on its target, at the entry's last tick.
void Engine::morph_ride_tick(uint32_t tick) {
    if (!ride_on_) return;
    // A transport that jumped back (STOP and PLAY) starts the ride again from here.
    if (tick < ride_start_) ride_start_ = tick;
    const uint32_t elapsed = tick - ride_start_;
    uint16_t next;
    if (elapsed >= ride_length_) {
        next = ride_to_;
        morph_ride_stop();
    } else {
        const int32_t moved = int32_t((int64_t(ride_rate_) * int64_t(elapsed)) >> 16);
        const int32_t at = int32_t(ride_from_) + moved;
        next = uint16_t(at < 0 ? 0 : (at > int32_t(kMorphScale) ? int32_t(kMorphScale) : at));
    }
    if (next != morph_) {
        morph_ = next;
        perform_dirty_ = true;
    }
}

// --- the PERF lane (core/perflane.hpp) --------------------------------------

static_assert(int(RepeatLength::count) == 7, "core/perflane.cpp's kPerfLaneRepeatLengths");
static_assert(kLiveRndMax == 5, "core/perflane.cpp's kPerfLaneRndUnits");
static_assert(kSectionEnergyMax == 129, "core/perflane.cpp's kPerfLaneEnergyMax");

// The playing entry's moves from `into` ticks into it, at `tick`: those before that place are
// passed over (STOP let their rides and holds go), one on it plays on this tick. Nothing while
// the chain is off.
void Engine::perf_lane_restart(uint32_t tick, uint32_t into) {
    if (!chain_.active || chain_.orphaned) {
        moves_entry_ = -1;
        return;
    }
    moves_entry_ = int(chain_.entry);
    moves_base_ = tick;
    moves_into_ = into;
    perf_lane_seek(into, false);
}

// How far into the playing entry `tick` is, from the chain's pass count and the place in the
// pass: what a STOP and PLAY or a restart (the clock back at 0, the chain on the pass it was on)
// and a song position (chain_locate's pass) leave. One division, once a jump.
uint32_t Engine::perf_lane_into(uint32_t tick) const {
    const uint32_t loop = uint32_t(master_loop_ticks(live()));
    if (loop == 0) return 0;
    const uint32_t in_pass = tick > origin_ ? (tick - origin_) % loop : 0u;
    return uint32_t(chain_.played) * loop + in_pass;
}

// The cursor on the playing entry's first move still to play at `position` ticks into it: a
// move on `position` itself is still to play unless `through` (it played on that tick).
void Engine::perf_lane_seek(uint32_t position, bool through) {
    const PerfLane &lane = project_.perf_lane;
    moves_cursor_ = perf_lane_first(lane, moves_entry_);
    while (moves_cursor_ < int(lane.count) && int(lane.moves[moves_cursor_].entry) == moves_entry_) {
        const uint32_t at = uint32_t(lane.moves[moves_cursor_].at) * uint32_t(kTicksPerSixteenth);
        if (through ? at > position : at >= position) break;
        moves_cursor_++;
    }
}

// An entry inserted, copied or removed while the chain plays: the moves moved with their entries
// (core/queue.cpp) and the player with its entry, so the cursor finds the playing entry's moves
// again, after the ones already played. The playing entry removed (orphaned): its moves went with
// it, and the next entry starts its own.
void Engine::perf_lane_chain_edited() {
    if (moves_entry_ < 0) return;
    if (!chain_.active || chain_.orphaned) {
        moves_entry_ = -1;
        return;
    }
    moves_entry_ = int(chain_.entry);
    const uint32_t played = moves_into_ + (tick_ >= moves_base_ ? tick_ - moves_base_ : 0u);
    perf_lane_seek(played, true);
}

// Every ride and hold a move started lets go; what they set stays where it got to.
void Engine::perf_lane_let_go() {
    for (int i = 0; i < kPerfLaneRamps; i++) moves_ramp_[i].on = false;
    moves_fx_end_ = PerfFx::none;
    // A FILL the lane held ends now, also with the transport stopped (resolve_tick, which
    // otherwise works FILL out, does not run then): the pad's own stays.
    if (moves_fill_) perform_.fill = fill_held_;
    moves_fill_ = false;
    if (moves_repeat_) repeat_held_ = false;
    moves_repeat_ = false;
    status_.lane_riding.store(0, std::memory_order_relaxed);
}

// The clock went back (a restart, an outside clock's jump) with no STOP to let go: a FILL or
// REPEAT the lane holds is timed on the old position, and would last until the clock came back
// up to it. It ends here; the moves on the steps ahead hold them again. A ride starts again from
// the new tick by itself (move_ramp_at), as the section's morph ride does.
void Engine::perf_lane_jumped() {
    moves_fill_ = false;               // perform_.fill is worked out again below (resolve_tick)
    if (moves_repeat_) repeat_held_ = false;
    moves_repeat_ = false;
}

// The chain stops being followed (CHAIN off, a project loaded, ARR REC, ARR UNDO): the lane
// lets go of what it holds and plays nothing until the chain starts an entry again.
void Engine::perf_lane_off() {
    perf_lane_let_go();
    moves_entry_ = -1;
}

void Engine::perf_lane_set_fx(PerfFx fx, uint8_t amount) {
    perf_fx_ = fx;
    perf_amount_ = amount;
    perf_plan_ = perf_plan(perf_fx_, perf_amount_);
    perform_dirty_ = true;          // the sends' raise is in apply_performance
}

void Engine::perf_lane_apply(const PerfMove &move, uint32_t tick) {
    const uint32_t length = uint32_t(move.len) * uint32_t(kTicksPerSixteenth);
    switch (MoveKind(move.kind)) {
        case MoveKind::fx: {
            const PerfFx fx = PerfFx(move.a);
            MoveRamp &ramp = moves_ramp_[kPerfLaneRampFx];
            status_.bump_lane_fx(move.a);   // the UI's pick, whatever else plays on this step
            if (fx == PerfFx::none) {
                // The playing effect rides down and lets go at the end.
                moves_fx_end_ = PerfFx::none;
                if (length == 0 || perf_amount_ == 0) {
                    ramp.on = false;
                    perf_lane_set_fx(PerfFx::none, 0);
                } else {
                    move_ramp_start(ramp, perf_amount_, 0, length, tick);
                }
                break;
            }
            // One effect at a time: a new one comes in from 0 (the engine's smoothing fades
            // the one it replaces), the same one rides on from where it is.
            if (fx != perf_fx_) perf_lane_set_fx(fx, 0);
            moves_fx_end_ = fx;
            if (length == 0) {
                ramp.on = false;
                perf_lane_set_fx(fx, move.b);
            } else {
                move_ramp_start(ramp, perf_amount_, move.b, length, tick);
            }
            break;
        }
        case MoveKind::energy: {
            const int to = section_energy(move.a);
            MoveRamp &ramp = moves_ramp_[kPerfLaneRampEnergy];
            if (length == 0) {
                ramp.on = false;
                perform_.energy = energy_turn(int8_t(to), 0);
            } else {
                move_ramp_start(ramp, perform_.energy, to, length, tick);
            }
            break;
        }
        case MoveKind::morph: {
            // 0-127 onto the morph's 0-1024, rounded; once a move, so the divide is fine.
            const int to = (int(move.a) * int(kMorphScale) + 63) / 127;
            MoveRamp &ramp = moves_ramp_[kPerfLaneRampMorph];
            morph_ride_stop();   // a later move than the section's start: it wins
            if (length == 0) {
                ramp.on = false;
                morph_ = uint16_t(to);
                perform_dirty_ = true;
            } else {
                move_ramp_start(ramp, morph_, to, length, tick);
            }
            break;
        }
        case MoveKind::macro: {
            MoveRamp &ramp = moves_ramp_[kPerfLaneRampMacro + move.a];
            if (length == 0) {
                ramp.on = false;
                macro_position_[move.a] = move.b;
                perform_dirty_ = true;
            } else {
                move_ramp_start(ramp, macro_position_[move.a], move.b, length, tick);
            }
            break;
        }
        case MoveKind::fill:
            moves_fill_ = true;
            moves_fill_until_ = tick + length;
            perform_.fill = true;
            break;
        case MoveKind::repeat:
            repeat_length_ = RepeatLength(move.a);
            repeat_pitch_ = move.b != 0;
            repeat_held_ = true;
            moves_repeat_ = true;
            moves_repeat_until_ = tick + length;
            break;
        case MoveKind::live_rnd:
            perform_.rnd_unit = move.a;
            perform_.rnd_armed = move.b;
            status_.bump_lane_rnd(move.a, move.b);
            break;
        case MoveKind::mutes:
            apply_mutes(move.a == 0 ? project_.settings.mute_states[move.b & 7u] : move.b);
            break;
        default:
            return;   // perf_lane_read let nothing else in
    }
    status_.bump_lane_event(move.kind, move.a, move.b);
}

// One tick: the moves due on it, then the rides and holds.
void Engine::perf_lane_tick(uint32_t tick) {
    const PerfLane &lane = project_.perf_lane;
    if (moves_entry_ >= 0 && !song_over_) {
        // Ticks of the entry played, counting this one.
        const uint32_t position = moves_into_ + (tick >= moves_base_ ? tick - moves_base_ : 0u);
        while (moves_cursor_ < int(lane.count) && int(lane.moves[moves_cursor_].entry) == moves_entry_) {
            const PerfMove &move = lane.moves[moves_cursor_];
            const uint32_t at = uint32_t(move.at) * uint32_t(kTicksPerSixteenth);
            if (position < at) break;
            // From its own tick, so a ramp or a hold ends on the grid when ticks come late.
            perf_lane_apply(move, tick - (position - at));
            moves_cursor_++;
        }
    }

    bool riding = false;
    MoveRamp &fx = moves_ramp_[kPerfLaneRampFx];
    if (fx.on) {
        const int at = move_ramp_at(fx, tick);
        const uint8_t amount = uint8_t(at < 0 ? 0 : (at > kPerfAmountMax ? kPerfAmountMax : at));
        if (!fx.on && moves_fx_end_ == PerfFx::none) {
            perf_lane_set_fx(PerfFx::none, 0);
        } else if (amount != perf_amount_) {
            perf_lane_set_fx(perf_fx_, amount);
        }
        riding = riding || fx.on;
    }
    MoveRamp &energy = moves_ramp_[kPerfLaneRampEnergy];
    if (energy.on) {
        perform_.energy = energy_turn(int8_t(move_ramp_at(energy, tick)), 0);
        riding = riding || energy.on;
    }
    MoveRamp &morph = moves_ramp_[kPerfLaneRampMorph];
    if (morph.on) {
        const int at = move_ramp_at(morph, tick);
        const uint16_t next = uint16_t(at < 0 ? 0 : (at > int(kMorphScale) ? int(kMorphScale) : at));
        if (next != morph_) {
            morph_ = next;
            perform_dirty_ = true;
        }
        riding = riding || morph.on;
    }
    for (int m = 0; m < kMacros; m++) {
        MoveRamp &macro = moves_ramp_[kPerfLaneRampMacro + m];
        if (!macro.on) continue;
        const int at = move_ramp_at(macro, tick);
        const uint8_t next = uint8_t(at < 0 ? 0 : (at > 127 ? 127 : at));
        if (next != macro_position_[m]) {
            macro_position_[m] = next;
            perform_dirty_ = true;
        }
        riding = riding || macro.on;
    }
    status_.lane_riding.store(riding ? 1 : 0, std::memory_order_relaxed);

    if (moves_fill_ && tick >= moves_fill_until_) moves_fill_ = false;
    if (moves_repeat_ && tick >= moves_repeat_until_) {
        moves_repeat_ = false;
        repeat_held_ = false;
    }
}

// --- ARR REC (core/arrrec.hpp) ----------------------------------------------

// What plays now, as a section holds it.
ArrState Engine::arr_now() const {
    ArrState state = arr_state(project_.bank, project_.slot, mute_state_capture(muted_), scene_b_,
                               morph_, int(perform_.energy), int(transpose_), playing_tempo_centi(),
                               enaga::clock::source() != ENAGA_CLOCK_INTERNAL);
    arr_state_lanes(state, project_);
    return state;
}

// What the queues are about to land on, so a capture leaves those slots alone (ArrRec::queued).
void Engine::arr_note_queued() {
    arr_.queued[0] = queue_.pending ? lane_source(int(queue_.bank), int(queue_.slot)) : kLaneOwn;
    for (int t = 0; t < kTracks; t++) {
        arr_.queued[t + 1] = lane_queue_[t].queue.pending ? lane_queue_[t].source : kLaneOwn;
    }
}

// What the pass just written did with Track Launch, told to the UI: the slot a borrowed mix was
// captured into (and its bank, for the save), or that it could not be kept.
void Engine::arr_say_launch() {
    if (arr_.launch == ArrLaunch::none) return;
    const uint8_t bank = arr_.launch_bank;
    if (arr_.launch == ArrLaunch::kept) {
        status_.arr_capture_banks.store(
            uint8_t(status_.arr_capture_banks.load(std::memory_order_relaxed) | (1u << bank)),
            std::memory_order_relaxed);
        status_.arr_captures.store(uint8_t(status_.arr_captures.load(std::memory_order_relaxed) + 1),
                                   std::memory_order_release);
        status_.bump_arr_event(uint8_t(ArrEvent::launch_kept),
                               uint8_t(bank * kPatternsPerBank + arr_.launch_slot));
    } else {
        status_.bump_arr_event(uint8_t(ArrEvent::launch_lost), 0);
    }
    arr_.launch = ArrLaunch::none;
}

// Once a tick while a take is on. `new_pass`: a pass of the pattern begins at this tick.
void Engine::arr_tick(uint32_t tick, uint32_t previous, bool new_pass, bool jumped_back) {
    const uint32_t loop = uint32_t(master_loop_ticks(live()));
    if (!arr_.pass_open) {
        // The first tick after PLAY (or of a take armed with the transport stopped).
        arr_pass_begin(arr_, arr_now(), tick, loop);
        return;
    }
    if (new_pass || jumped_back) {
        // A transport that jumped back ended the pass where it was, not here.
        arr_note_queued();
        const ArrPass ended = arr_pass_end(project_, arr_, jumped_back ? previous : tick);
        arr_say_launch();
        if (ended == ArrPass::full) {
            arr_end(tick, true);
            return;
        }
        if (ended == ArrPass::added || ended == ArrPass::extended) {
            status_.arr_passes.store(
                uint8_t(status_.arr_passes.load(std::memory_order_relaxed) + 1),
                std::memory_order_release);
        }
        arr_pass_begin(arr_, arr_now(), tick, loop);
        arr_publish();
        return;
    }
    // The pass's first ticks still count as its start: a mute a hair after the downbeat is the
    // pass it was meant for (kQueueGraceTicks, the forgiveness a queued change gets).
    if (tick - arr_.pass_from <= uint32_t(kQueueGraceTicks)) arr_.pass = arr_now();
}

// The take is over: STOP, ARR REC off, the chain started, or a 65th entry needed (`full`).
void Engine::arr_end(uint32_t tick, bool full) {
    arr_note_queued();
    const int written = arr_finish(project_, arr_, arr_backup_, tick);
    arr_say_launch();
    arr_publish();
    const ArrEvent event = written == 0 ? ArrEvent::empty
                                        : (full ? ArrEvent::full : ArrEvent::ended);
    status_.bump_arr_event(uint8_t(event), uint8_t(written));
}

void Engine::arr_publish() {
    status_.arr_on.store(arr_.on ? 1 : 0, std::memory_order_relaxed);
    status_.arr_written.store(arr_.written, std::memory_order_relaxed);
    status_.arr_undo_ready.store(arr_backup_.valid ? 1 : 0, std::memory_order_relaxed);
}

Project &Engine::project_for_load() { return project_; }

// Rebuild the scheduler's derived timing after anything that changes a track's length, speed or
// swing -- including an undo, which can change all three at once.
//
// It exists so that `samples_per_tick_` cannot be forgotten. Calling configure() with its
// default leaves the scheduler with no idea how long a step is, and the only visible effect is
// that ratchets stop being spread across the step: every hit lands on the step's own frame. That
// was real, from M2 -- changing a track's length flattened its ratchets until the next tempo
// change, which is about as quiet as a bug gets.
void Engine::reconfigure() {
    const Pattern *lanes[kTracks];
    lane_patterns(lanes);
    scheduler_.configure(live(), lanes, samples_per_tick_);
}

void Engine::lane_patterns(const Pattern *lanes[kTracks]) const {
    for (int t = 0; t < kTracks; t++) lanes[t] = &lane(t);
}

// --- Track Launch (core/launch.hpp) -------------------------------------------

void Engine::land_launch(int track, uint8_t source, bool restart, uint32_t start) {
    if (track < 0 || track >= kTracks || !launch_set(project_, track, source)) return;
    const uint8_t bit = uint8_t(1u << track);
    if (restart) {
        // From its step 1 on the boundary it was queued for: its own start, passes and 1ST.
        lane_origin_[track] = start <= tick_ ? start : tick_;
        lane_follows_ = uint8_t(lane_follows_ & ~bit);
        scheduler_.reset_lane(track, true);
    } else if ((lane_follows_ & bit) != 0) {
        // NOW keeps its place: it goes on counting from where it counted.
        lane_origin_[track] = origin_;
        lane_follows_ = uint8_t(lane_follows_ & ~bit);
    }
    // What was waiting for the part it left: a ratchet hit, a roll, slides. Fired later they
    // would read the new part's step at that index, a hit of neither.
    int keep = 0;
    for (int i = 0; i < deferred_count_; i++) {
        if (deferred_[i].track != uint8_t(track)) deferred_[keep++] = deferred_[i];
    }
    deferred_count_ = keep;
    span_[track].on = false;
    slide_count_[track] = 0;
    reconfigure();
    if (frozen_[track].on()) status_.bump_launch_event(uint8_t(LaunchEvent::frozen), uint8_t(track));
}

// The read-only guard (Roland, 2026-11-27): a lane playing another pattern's part takes no edit
// until CAPTURE makes it a part of its own. The borrowed pattern is never changed by being
// borrowed, and undo stays one pattern's history. COPY is not refused: it only reads, and copies
// the borrowed part (Cmd::range_copy).
bool Engine::launch_refuses(const Command &command, int track) {
    switch (command.cmd) {
        case Cmd::toggle_trig:
        case Cmd::clear_lock:
        case Cmd::lock_range_delta:
        case Cmd::lock_slide:
        case Cmd::step_field_delta:
        case Cmd::lock_delta:
        case Cmd::record_hit:
        case Cmd::record_length:
        case Cmd::set_step_length:
        case Cmd::euclid:
        case Cmd::mutate:
        case Cmd::generate:
        case Cmd::set_track_length:
        case Cmd::set_track_speed:
        case Cmd::set_track_play:
        case Cmd::set_track_swing:
        case Cmd::range_paste:
        case Cmd::range_erase:
        case Cmd::track_erase:
        case Cmd::range_transpose:
        case Cmd::range_nudge:
            break;
        default:
            return false;
    }
    if (!lane_borrowed(project_, track)) return false;
    status_.bump_refused();
    status_.bump_launch_event(uint8_t(LaunchEvent::read_only), uint8_t(track));
    return true;
}

// --- the tick -------------------------------------------------------------

void Engine::resolve_tick(uint32_t tick, uint32_t frame) {
    tick_now_ = tick;            // for on_bar(): where this bar line is, in frames
    tick_frame_ = frame;
    // The transport jumped BACK (a stop and start, F1 + F5, or an outside clock relocating). A
    // change still queued was armed for a boundary measured on the old position: left alone it
    // waited until the clock caught up with that tick again -- a change queued at bar 40 and
    // then STOP and PLAY landed forty bars late. The boundary it was waiting for is gone, so it
    // happens now, at this tick, from the new pattern's step 1: the same reading a change queued
    // with the clock stopped gets (Cmd::queue_pattern).
    const bool jumped_back = tick < tick_;
    const uint32_t previous_tick = tick_;
    tick_ = tick;
    // A finished song plays again from a transport that went back (a stop and PLAY).
    if (jumped_back) song_over_ = false;

    // A transport that relocated to before the pattern's start (a START from 0 after a switch)
    // measures from 0 again. Only ever backwards: a CONTINUE resumes past the origin and keeps it.
    if (tick < origin_) {
        origin_ = 0;
        boundary_known_ = false;
    }
    // And any jump back re-derives the end of the pass: the one known was measured on the old
    // position. With the origin at 0 (a plain STOP and PLAY), the stale boundary used to stand,
    // so the first pass after a PLAY lasted until the tick the old run would have ended it on,
    // and a chain started on the pattern already playing held its first entry that much longer.
    if (jumped_back) boundary_known_ = false;
    for (int t = 0; t < kTracks; t++) {
        if (tick < lane_origin_[t]) lane_origin_[t] = 0;
    }
    // Queued launches were armed for a boundary of the old position, and they go (Track Launch:
    // a jump back drops them, as FUNC + STOP does).
    if (jumped_back) {
        for (int t = 0; t < kTracks; t++) lane_queue_clear(lane_queue_[t]);
    }

    // A queued change takes effect BEFORE the tick is resolved, so this tick plays the new
    // pattern's steps rather than one last step of the old one. Every mode but NOW starts the
    // new pattern at its step 1 on the boundary the change was queued for (core/queue.hpp).
    if (jumped_back && queue_.pending) {
        switch_pattern(queue_.bank, queue_.slot);
        queue_clear(queue_);
        origin_ = tick;
        boundary_known_ = false;
    }

    // A project opened with its chain on, on its first entry: that entry starts here, on the
    // first tick played, with its section fields and its PERF lane moves.
    if (entry_start_due_) {
        entry_start_due_ = false;
        if (chain_.active && !chain_.orphaned) chain_entry_started();
    }

    if (queue_due(queue_, tick)) {
        const bool restart = queue_.restart;
        const uint32_t start = queue_.start_tick;
        switch_pattern(queue_.bank, queue_.slot);
        queue_clear(queue_);
        if (restart) {
            origin_ = start <= tick ? start : tick;
            boundary_known_ = false;
        }
    }

    // The end of a pass, for chains. One division per pass of the pattern -- about every two
    // seconds -- rather than one per tick, which is the only reason `next_boundary_` is kept
    // rather than derived.
    // Passes are counted from the pattern's own start, `origin_`, not from tick 0.
    const uint32_t loop = uint32_t(master_loop_ticks(live()));
    bool crossed_boundary = false;
    if (!boundary_known_) {
        next_boundary_ = origin_ + ((tick - origin_) / loop + 1) * loop;
        boundary_known_ = true;
    } else if (tick >= next_boundary_) {
        const uint32_t crossed = next_boundary_;
        next_boundary_ = origin_ + ((tick - origin_) / loop + 1) * loop;
        cross_boundary(crossed);
        crossed_boundary = true;
    }
    // ARR REC: a pass begins on a boundary, on a pattern switch, and wherever the pattern's
    // start moved to (a queued change, even to the pattern already playing, restarts it).
    if (arr_.on) {
        arr_tick(tick, previous_tick, crossed_boundary || arr_switched_ || origin_ != arr_origin_,
                 jumped_back);
    }
    arr_switched_ = false;
    arr_origin_ = origin_;
    // A section's morph ride (MRP RIDE / BACK), after the boundary that may have started it.
    morph_ride_tick(tick);
    // The PERF lane's moves, after the boundary that may have started an entry and before FILL
    // is resolved below, so a FILL move on this step fills this step. A jump back (STOP and
    // PLAY, a restart) picks the entry's moves up where the chain is: the pass it kept, from
    // that pass's step 1.
    if (jumped_back) perf_lane_jumped();
    if (jumped_back && moves_entry_ >= 0) perf_lane_restart(tick, perf_lane_into(tick));
    perf_lane_tick(tick);
    // EVOLVE's turns, in the last ticks before the boundary (evolve_lead says why).
    if (boundary_known_ && next_boundary_ > tick &&
        next_boundary_ - tick <= uint32_t(kEvolveLeadTicks)) {
        evolve_lead();
    }

    // Bars, for auto-fill and for anything armed to land on one. Counted rather than divided
    // past the first tick: a bar is kTicksPerBar and this chip has no integer divide.
    //
    // A BACKWARDS jump has to resync. A stop and start relocates the clock, and the forward
    // catch-up below would then leave the bar count wrong for as many bars as the jump was long
    // -- which is auto-fill firing in the wrong place for ten bars after every stop. The
    // `tick < next_bar_tick_` guard is what makes the subtraction safe to do unsigned.
    if (bar_known_ && tick < next_bar_tick_ && next_bar_tick_ - tick > kTicksPerBar) {
        bar_known_ = false;
    }

    if (!bar_known_) {
        bar_ = tick / kTicksPerBar;
        next_bar_tick_ = (bar_ + 1) * kTicksPerBar;
        bar_known_ = true;
        on_bar();
    } else if (tick >= next_bar_tick_) {
        bar_++;
        // Mutation-equivalent (docs/MUTATION.md): left out, the resync below finds the same
        // bar by a division. This line is what keeps that division off the ordinary bar.
        next_bar_tick_ += kTicksPerBar;
        // A transport that jumped forward by more than a bar: resync rather than counting up to
        // it one bar per tick.
        if (tick >= next_bar_tick_) {
            bar_ = tick / kTicksPerBar;
            next_bar_tick_ = (bar_ + 1) * kTicksPerBar;
        }
        on_bar();
    }

    // FILL is the pad OR the auto-fill bar. Resolved here rather than in the command, so that
    // turning auto-fill on takes effect at the next bar rather than mid-bar.
    perform_.fill = fill_held_ || moves_fill_ || auto_fill_active(auto_fill_, bar_);

    // Track Launch: launches due on this tick land after any pattern change on it, so a launch
    // queued with a pattern change plays over the new pattern rather than being sent home by it.
    for (int t = 0; t < kTracks; t++) {
        LaneQueue &queued = lane_queue_[t];
        if (!lane_queue_due(queued, tick)) continue;
        const uint8_t source = queued.source;
        const bool restart = queued.queue.restart;
        const uint32_t start = queued.queue.start_tick;
        lane_queue_clear(queued);
        land_launch(t, source, restart, start);
        status_.launch_landed.store(
            uint8_t(status_.launch_landed.load(std::memory_order_relaxed) + 1),
            std::memory_order_release);
    }

    // A finished song is silent until the transport stops or starts again.
    if (song_over_) return;

    // ENERGY's tiers follow the machines (core/energy.hpp), looked up only while it is away from
    // rest: at 0 the scheduler reads none of them.
    if (perform_.energy != 0) {
        for (int t = 0; t < kTracks; t++) {
            perform_.energy_tier[t] = uint8_t(energy_tier(machine_id_[t]));
        }
    }

    // The pattern's own tick: steps, passes and conditions all count from where it started --
    // and a launched lane's from where its part started (core/launch.hpp).
    uint32_t lane_ticks[kTracks];
    const Pattern *lanes[kTracks];
    for (int t = 0; t < kTracks; t++) {
        lane_ticks[t] = tick - ((lane_follows_ >> t & 1u) != 0 ? origin_ : lane_origin_[t]);
        lanes[t] = &lane(t);
    }
    const int count = scheduler_.tick(lane_ticks, frame, live(), lanes, perform_, events_,
                                      kMaxEventsPerTick);
    // A stuttering track's own steps are silent: the scheduler still resolved them, so its
    // playhead, conditions and passes run on and the release lands back in the beat.
    const uint32_t silenced = stutter_step_ >= 0 ? uint32_t(stutter_tracks_) : 0u;
    for (int i = 0; i < count; i++) {
        if ((silenced >> events_[i].track & 1u) != 0) continue;
        dispatch(events_[i], block_frames_);
    }

    for (int t = 0; t < kTracks; t++) status_.publish_playhead(t, scheduler_.playhead(t));
}

void Engine::publish_playheads() {
    // Every block, not only on a tick. A STOP sends the scheduler's playheads back to 0, and
    // publishing them only from `resolve_tick` left Status holding the step the transport
    // stopped on -- so the grid kept that step lit until the transport ran again. Eight relaxed
    // stores of one byte; the tick path still publishes too, which is harmless and keeps a
    // step's own frame as the moment the playhead moves.
    for (int t = 0; t < kTracks; t++) status_.publish_playhead(t, scheduler_.playhead(t));
}

void Engine::publish_waves() {
    // A few multiplies per track that plays a sample, and nothing for any other: the screen
    // draws the selected track's, and which that is belongs to the main context.
    if (++wave_block_ < kWaveEveryBlocks) return;
    wave_block_ = 0;
    for (int t = 0; t < kTracks; t++) {
        uint8_t stage = 0;
        float level = 0.0f;
        if (machines_[t] == nullptr || !machines_[t]->envelope_now(stage, level)) stage = 0;
        const float scaled = level * 255.0f + 0.5f;
        status_.env_stage[t].store(stage, std::memory_order_relaxed);
        status_.env_level[t].store(stage == 0 ? 0u : uint8_t(scaled > 255.0f ? 255.0f
                                                             : (scaled < 0.0f ? 0.0f : scaled)),
                                   std::memory_order_relaxed);

        const uint8_t id = machine_id_[t];
        if (id != uint8_t(MachineId::sample) && id != uint8_t(MachineId::grain)) continue;
        // An idle machine was last prepared when it last played, so its window would lag the
        // knobs. Through the memo: nothing is recomputed unless a byte it reads has moved, and
        // a prepare is a pure function of those bytes, so what plays is unchanged.
        if (!frozen_[t].on()) prepare_machine(t);
        WaveView view;
        if (id == uint8_t(MachineId::sample)) {
            pool_[t].sampler.wave_view(view);
        } else if (id == uint8_t(MachineId::grain)) {
            pool_[t].grain.wave_view(view);
        } else {
            continue;
        }
        status_.wave[t].publish(view);
    }
}

void Engine::dispatch(const StepEvent &event, uint32_t frames) {
    // In this block: fire it, and `fire` hands the machine a frame it can schedule on.
    if (event.frame < frames) {
        fire(event);
        return;
    }

    // Past it: hold it, with its frame measured from the START of the next block. See
    // app/engine.hpp on why this is here and what it cost not to be.
    if (deferred_count_ >= kMaxDeferredEvents) {
        status_.bump_refused();   // the newest goes; the oldest is nearest to sounding
        return;
    }
    StepEvent &held = deferred_[deferred_count_++];
    held = event;
    held.frame -= frames;
}

// --- spanning ratchets ----------------------------------------------------

void Engine::span_start(int track, const StepEvent &event) {
    // A trig ends the track's roll. A clear bit in span_live_ is a roll already off, so a step
    // with no roll on a track with none touches no SpanRun.
    if ((span_live_ >> track & 1u) != 0) span_[track].on = false;
    if (event.span_ticks == 0 || event.span_hits < 2) return;
    SpanRun &run = span_[track];
    if (arp_settings(track).on()) return;           // the arp takes the step
    run.rate = event.span_ticks;
    run.ramp = RatchetRamp(event.span_ramp);
    run.velocity = lane(track).tracks[track].steps[event.step].velocity;
    run.hit = 1;
    run.count = event.span_hits;
    run.inv_count = 1.0f / float(event.span_hits);  // once a roll, not a hit
    run.start_tick = tick_;
    run.next_tick = tick_ + run.rate;
    run.base = event;
    run.base.ratchet_index = 1;
    run.on = true;
    span_live_ = uint8_t(span_live_ | 1u << track);
}

// On every tick: each roll whose next hit is due fires it on the tick's frame. A track that is
// stuttering keeps counting silently, as its steps do.
void Engine::span_tick(uint32_t tick, uint32_t frame) {
    if (span_live_ == 0) return;
    const uint32_t silenced = stutter_step_ >= 0 ? uint32_t(stutter_tracks_) : 0u;
    for (int t = 0; t < kTracks; t++) {
        if ((span_live_ >> t & 1u) == 0) continue;     // off (span_live_)
        SpanRun &run = span_[t];
        if (!run.on) {
            span_live_ = uint8_t(span_live_ & ~(1u << t));
            continue;
        }
        if (tick < run.start_tick) {                // the transport went back: the roll is gone
            run.on = false;
            continue;
        }
        if (tick < run.next_tick) continue;
        StepEvent hit = run.base;
        hit.frame = frame;
        hit.velocity = span_velocity(run.velocity, run.hit, run.count, run.inv_count, run.ramp);
        run.next_tick += run.rate;
        run.hit++;
        if (run.hit >= run.count) run.on = false;
        if ((silenced >> t & 1u) == 0) fire(hit);
    }
}

// TRANSPOSE (core/transpose.hpp): `note` as `track` plays it now, through the key or by
// semitones. Unmoved at rest and on every track that does not fold into the scale; SAMPLE asks
// its slice or zone count as the fold does.
uint8_t Engine::transposed(int track, uint8_t note) const {
    if (transpose_ == 0 || machines_[track] == nullptr ||
        !transpose_moves(machine_id_[track], pool_[track].sampler.note_picks())) {
        return note;
    }
    return transpose_apply(note, transpose_, transpose_semis_, key_root(), int(key_scale()));
}

// --- note repeat ---------------------------------------------------------

float Engine::roll_period_frames() const {
    return float(repeat_length_ticks(repeat_length_)) * samples_per_tick_;
}

// Half the period: a POLY or MONO roll is a string of notes, not one held note retriggering.
uint32_t Engine::roll_gate_frames() const {
    const float half = 0.5f * roll_period_frames();
    return half < 1.0f ? 1u : uint32_t(half);
}

void Engine::roll_fire(int track, uint32_t frame) {
    // Not on a muted track, for the reason Cmd::trigger_note gives.
    if (machines_[track] == nullptr || muted_[track]) return;
    const Roll &roll = rolls_[track];
    Trig trig;
    trig.note = transposed(track, roll.note);   // each hit at the transpose of now
    trig.velocity = roll.velocity;
    trig.frame = frame;
    trig.gate_frames = roll_gate_frames();
    if (make_room_for_poly_voice(track, trig.note)) machines_[track]->trigger(trig);
    note_started(track, trig.velocity, frame);
    send_midi_notes(track, &trig.note, 1, trig.velocity, frame, midi_gate(track, trig.gate_frames));
}

// The transport is running: hit on the grid of beat repeat's length, counted from the clock's
// zero so a roll lands on the same ticks as the pattern's steps. One modulo per tick, not per
// track -- this chip has no integer divide, and a tick is control rate.
void Engine::roll_tick(uint32_t tick, uint32_t frame) {
    bool any = false;
    for (int t = 0; t < kTracks; t++) any = any || rolls_[t].on;
    if (!any) return;
    const uint32_t length = uint32_t(repeat_length_ticks(repeat_length_));
    if (tick % length != 0) return;
    for (int t = 0; t < kTracks; t++) {
        Roll &roll = rolls_[t];
        if (!roll.on) continue;
        // The press already hit: a grid tick less than half a length after it would be a flam.
        if (tick >= roll.last_tick && tick - roll.last_tick < (length >> 1)) continue;
        roll.last_tick = tick;
        roll_fire(t, frame);
        roll.countdown = roll_period_frames();
    }
}

// The transport is stopped: a free roll from the press, at the tempo's length in frames.
void Engine::roll_free(uint32_t frames) {
    const float period = roll_period_frames();
    for (int t = 0; t < kTracks; t++) {
        Roll &roll = rolls_[t];
        if (!roll.on) continue;
        if (period < 1.0f) continue;              // the tempo has not settled: the press only
        if (roll.countdown > period) roll.countdown = period;   // the length got shorter
        while (roll.countdown < float(frames)) {
            const float at = roll.countdown < 0.0f ? 0.0f : roll.countdown;
            roll_fire(t, uint32_t(at));
            roll.countdown += period;
        }
        roll.countdown -= float(frames);
    }
}

// --- step stutter -------------------------------------------------------

// One hit of the stuttered step on every stuttering track: the step as written
// (core/scheduler.hpp's stutter_event), through `dispatch`, so its locks apply and a muted
// track stays silent exactly as for a sequenced step.
void Engine::stutter_fire(uint32_t frame) {
    for (int t = 0; t < kTracks; t++) {
        if ((stutter_tracks_ >> t & 1u) == 0) continue;
        StepEvent event;
        if (stutter_event(lane(t), t, stutter_step_, frame, event)) dispatch(event, block_frames_);
    }
}

// The transport is running: on the grid of beat repeat's length, as a note repeat hits, and
// with the same guard against a flam just after the press.
void Engine::stutter_tick(uint32_t tick, uint32_t frame) {
    if (stutter_step_ < 0) return;
    const uint32_t length = uint32_t(repeat_length_ticks(repeat_length_));
    if (tick % length != 0) return;
    if (tick >= stutter_last_tick_ && tick - stutter_last_tick_ < (length >> 1)) return;
    stutter_last_tick_ = tick;
    stutter_fire(frame);
    stutter_countdown_ = roll_period_frames();
}

// The transport is stopped: free from the press, at the tempo's length in frames.
void Engine::stutter_free(uint32_t frames) {
    if (stutter_step_ < 0) return;
    const float period = roll_period_frames();
    if (period < 1.0f) return;
    if (stutter_countdown_ > period) stutter_countdown_ = period;
    while (stutter_countdown_ < float(frames)) {
        const float at = stutter_countdown_ < 0.0f ? 0.0f : stutter_countdown_;
        stutter_fire(uint32_t(at));
        stutter_countdown_ += period;
    }
    stutter_countdown_ -= float(frames);
}

// --- the arpeggiator ------------------------------------------------------

ArpSettings Engine::arp_settings(int track) const {
    ArpSettings s = ArpSettings::make(&effective_[track].v[kArpFirst]);
    s.var = ArpVar(project_.kit.tracks[track].arp.var < kArpVars ? project_.kit.tracks[track].arp.var
                                                                  : 0);
    return s;
}

namespace {

// 1/n for a ratchet's n hits: a multiply, not a divide, at control rate.
constexpr float kInverseCount[kArpMaxRatchet + 1] = {1.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f};
// A block's length as a reciprocal: how many blocks a spacing holds.
constexpr float kInverseBlock = 1.0f / float(ENAGA_BLOCK_FRAMES);
static_assert(StemRing::kFrames == ENAGA_BLOCK_FRAMES, "a stem slot holds one block");
static_assert(StemRing::kPlanes == 2 * Mixer::kStems, "the stems ring carries every stem");

}  // namespace

// A seed for a new run's RND notes and chance ratchets: the track and step, the clock's tick and
// a count of runs, so no two runs draw the same, whether the transport runs or not.
uint32_t Engine::arp_new_seed(int track, int step) {
    arp_runs_++;
    return (uint32_t(track) * 131u + uint32_t(step)) ^ (arp_runs_ * 0x9e3779b9u) ^
           (tick_ * 0x85ebca6bu);
}

// One slot of the arp's grid: a rest (RHYTHM), or the next note of the cycle -- accented by
// ACCENT or the step's own ACC on its first note -- and, on a RATCHET slot, its repeats queued
// for `arp_ratchets`.
void Engine::arp_hit(int track, ArpRun &run, uint32_t frame) {
    const KitArp &ext = project_.kit.tracks[track].arp;
    const uint32_t slot = run.slot++;
    run.ratchet_left = 0;                 // a new slot ends the last one's repeats
    if (!arp_rhythm_plays(ext.rhythm, slot)) return;
    const uint32_t note_hit = run.hit;
    const uint8_t note = arp_note(run.cycle, run.length, run.mode, note_hit, run.seed);
    run.hit++;
    const bool accent =
        (run.accent && note_hit == 0) || arp_accent_on(ext.accent, slot, note_hit, run.length);
    // The hit's spacing, shared by its ratchet; its gate GATE's share of that. Float multiplies
    // at control rate.
    const float spacing = float(run.rate) * samples_per_tick_;
    int count = arp_ratchet_count(ext.ratchet, slot, run.seed);
    // Never two hits of one track in a block (the one-pending-trig contract): fewer repeats when
    // the slot is too short for them, as a 1/32T at a fast tempo is.
    const int fits = int(spacing * kInverseBlock);
    if (count > fits) count = fits < 1 ? 1 : fits;
    const float each = spacing * kInverseCount[count];
    const float gate = each * float(run.gate_percent) * 0.01f;
    const uint32_t gate_frames = gate < 1.0f ? 1u : uint32_t(gate);
    arp_play(track, note, run.velocity, accent, frame, gate_frames);
    if (count > 1) {
        run.ratchet_left = uint8_t(count - 1);
        arp_ratchets_pending_ = true;
        run.ratchet_note = note;
        run.ratchet_gate = gate_frames;
        run.ratchet_spacing = each;
        // From the start of the block `arp_ratchets` will count it down in next.
        run.ratchet_countdown =
            float(frame) + each - (arp_ratchets_done_ ? float(block_frames_) : 0.0f);
    }
}

// One note of an arp, a slot's or a ratchet's: to the machine and MIDI OUT.
void Engine::arp_play(int track, uint8_t note, uint8_t velocity, bool accent, uint32_t frame,
                      uint32_t gate_frames) {
    if (machines_[track] == nullptr || muted_[track]) return;
    // TRANSPOSE here, on every hit, so a run moves the moment the transpose does, and a KEYS
    // arp's held notes move with the steps' (core/transpose.hpp). `fire` hands the arp the
    // folded notes unmoved for that reason.
    note = transposed(track, note);
    Trig trig;
    trig.note = note;
    trig.velocity = velocity;
    trig.accent = accent;
    trig.frame = frame;
    trig.gate_frames = gate_frames;
    if (make_room_for_poly_voice(track, note)) machines_[track]->trigger(trig);
    note_started(track, trig.velocity, frame);   // each hit lights the track, as a step does
    // Each hit to MIDI OUT too, with its own gate; a MID track's CCs go ahead of the note.
    if (machine_id_[track] == uint8_t(MachineId::midi)) send_midi_ccs(track);
    send_midi_notes(track, &trig.note, 1, accent ? uint8_t(127) : velocity, frame, gate_frames);
}

// The repeats of ratcheted slots that land in this block. A run that ended (its step's length,
// a stop, OFF) takes its repeats with it.
//
// Every block, and nearly always with no repeat due anywhere: then the sixteen runs, one cache
// line each, are not walked at all (arp_ratchets_pending_, set where a repeat is queued).
void Engine::arp_ratchets(uint32_t frames) {
    if (!arp_ratchets_pending_) {
        arp_ratchets_done_ = true;
        return;
    }
    // Cleared, then set again by any run still holding repeats after this block, and by an
    // arp_hit that queues new ones while this walk runs.
    arp_ratchets_pending_ = false;
    for (int t = 0; t < kTracks; t++) {
        ArpRun *runs[2] = {&seq_arp_[t], &held_arp_[t]};
        for (ArpRun *run : runs) {
            if (run->ratchet_left == 0) continue;
            if (!run->on) {
                run->ratchet_left = 0;
                continue;
            }
            if (run->ratchet_countdown < float(frames)) {
                const float at = run->ratchet_countdown < 0.0f ? 0.0f : run->ratchet_countdown;
                arp_play(t, run->ratchet_note, run->velocity, false, uint32_t(at), run->ratchet_gate);
                run->ratchet_left--;
                run->ratchet_countdown += run->ratchet_spacing;
            }
            run->ratchet_countdown -= float(frames);
            if (run->ratchet_left != 0) arp_ratchets_pending_ = true;
        }
    }
    arp_ratchets_done_ = true;
}

void Engine::arp_tick(uint32_t tick, uint32_t frame) {
    for (int t = 0; t < kTracks; t++) {
        // Read afresh for each track: a hit may start a run on a later track (arp_live_).
        if ((arp_live_ & (arp_bit(t, false) | arp_bit(t, true))) == 0) continue;
        ArpRun *runs[2] = {&seq_arp_[t], &held_arp_[t]};
        for (ArpRun *run : runs) {
            const uint16_t bit = arp_bit(t, run == &held_arp_[t]);
            if ((arp_live_ & bit) == 0) continue;
            if (!run->on) {
                arp_live_ = uint16_t(arp_live_ & ~bit);
                continue;
            }
            if (run == &held_arp_[t]) arp_follow(t);
            if (!run->on) continue;
            // (Written as a sum: next_tick - rate would wrap below a run started near tick 0.)
            if (tick >= run->end_tick || tick + run->rate < run->next_tick) {
                // Past the step's length -- or the transport jumped back past the run's start.
                if (run == &seq_arp_[t]) {
                    run->on = false;
                    continue;
                }
                run->next_tick = tick;                // a held run just picks the clock up again
            }
            if (tick < run->next_tick) continue;
            arp_hit(t, *run, frame);
            run->next_tick = tick + run->rate;
            run->countdown = float(run->rate) * samples_per_tick_;
        }
    }
}

// Held runs with the transport stopped: free from the first key, at the tempo's spacing.
void Engine::arp_free(uint32_t frames) {
    for (int t = 0; t < kTracks; t++) {
        if ((arp_live_ & arp_bit(t, true)) == 0) continue;      // off (arp_live_)
        ArpRun &run = held_arp_[t];
        if (!run.on) {
            arp_live_ = uint16_t(arp_live_ & ~arp_bit(t, true));
            continue;
        }
        arp_follow(t);
        if (!run.on) continue;
        const float spacing = float(run.rate) * samples_per_tick_;
        if (spacing < 1.0f) continue;
        if (run.countdown > spacing) run.countdown = spacing;
        while (run.countdown < float(frames)) {
            const float at = run.countdown < 0.0f ? 0.0f : run.countdown;
            arp_hit(t, run, uint32_t(at));
            run.countdown += spacing;
        }
        run.countdown -= float(frames);
    }
}

// A held run follows the ARP page while the keys are down: RAT and GAT at once, MOD and OCT by
// rebuilding the cycle, and MOD turned to OFF ends it. Four byte reads a track a tick, and the
// rebuild only when something it depends on moved.
void Engine::arp_follow(int track) {
    ArpRun &run = held_arp_[track];
    const ArpSettings arp = arp_settings(track);
    if (!arp.on()) {
        run.on = false;
        held_count_[track] = 0;
        return;
    }
    run.rate = arp.rate_ticks;
    run.gate_percent = arp.gate_percent;
    if (arp.mode != run.mode || arp.octaves != run.octaves || arp.var != run.var) {
        run.mode = arp.mode;
        run.octaves = arp.octaves;
        run.var = arp.var;
        run.length = uint8_t(arp_cycle(held_notes_[track], held_count_[track], arp, run.cycle));
        if (run.length == 0) run.on = false;
    }
}

// The held KEYS notes changed: rebuild the cycle, start the run on the first key and stop it on
// the last. The hit count carries on, so adding a note does not restart the pattern.
void Engine::arp_held_changed(int track) {
    ArpRun &run = held_arp_[track];
    const ArpSettings arp = arp_settings(track);
    run.length = uint8_t(arp_cycle(held_notes_[track], held_count_[track], arp, run.cycle));
    if (run.length == 0) {
        run.on = false;
        return;
    }
    run.mode = arp.mode;
    run.octaves = arp.octaves;
    run.var = arp.var;
    run.rate = arp.rate_ticks;
    run.gate_percent = arp.gate_percent;
    run.end_tick = 0xFFFFFFFFu;
    if (run.on) return;
    run.on = true;
    arp_live_ = uint16_t(arp_live_ | arp_bit(track, true));
    run.hit = 0;
    run.slot = 0;
    run.seed = arp_new_seed(track, 7);
    run.accent = false;
    // The first hit now; then on the grid of the rate while running, or free while stopped.
    arp_hit(track, run, 0);
    const uint32_t r = run.rate;
    run.next_tick = tick_ - tick_ % r + r;
    run.countdown = float(r) * samples_per_tick_;
}

void Engine::start_slides(int track, const StepEvent &event) {
    slide_count_[track] = 0;
    if (event.glide_frames == 0u) return;
    const Pattern &pattern = lane(track);
    const LockView locks = pattern_step_locks(pattern, track, int(event.step));
    // One reciprocal per step at control rate; the per-block move is a multiply.
    const float step = enaga::dsp::reciprocal(float(event.glide_frames));
    uint8_t release[2];
    const int releases = rel_all_ != 0 ? machine_release_params(machine_id_[track], release) : 0;
    for (const Lock *lock = locks.begin(); lock != locks.end(); ++lock) {
        if (!lock_slides(lock->param)) continue;
        const uint8_t param = lock_param(lock->param);
        if (!track_param_real(param) || slide_count_[track] >= kLocksPerStep) continue;
        // What the step glided to will play: its lock and range, or the sound it starts from.
        uint8_t to = lock_resolve(pattern, track, int(event.glide_step), event.glide_loop,
                                  int(param), performed_[track][param]);
        // REL ALL moves a locked release (fire, above), so the target's too.
        uint8_t ignored = 0;
        for (int i = 0; i < releases; i++) {
            if (release[i] == param &&
                pattern_get_lock(pattern, track, int(event.glide_step), param, ignored)) {
                to = rel_all_byte(to, rel_all_);
            }
        }
        const uint8_t from = effective_[track].v[param];
        if (to == from) continue;
        ParamSlide &slide = slides_[track][slide_count_[track]++];
        slide.param = param;
        slide.from = from;
        slide.to = to;
        slide.position = 0.0f;
        slide.step = step;
    }
}

void Engine::run_slides(uint32_t frames) {
    for (int t = 0; t < kTracks; t++) {
        const int count = slide_count_[t];
        if (count == 0) continue;
        int keep = 0;
        for (int i = 0; i < count; i++) {
            ParamSlide slide = slides_[t][i];
            // Only while the step still has it locked: a stop or a pattern change unmasks it.
            if ((locked_[t] >> slide.param & 1u) == 0u) continue;
            slide.position += float(frames) * slide.step;
            const bool arrived = slide.position >= 1.0f;
            const float at = arrived ? 1.0f : slide.position;
            const float value = float(slide.from) + (float(slide.to) - float(slide.from)) * at;
            effective_[t].v[slide.param] = uint8_t(value + 0.5f);
            if (!arrived) slides_[t][keep++] = slide;
        }
        slide_count_[t] = uint8_t(keep);
    }
}

void Engine::deliver_deferred(uint32_t frames) {
    // Oldest first, and compacted in one pass: an event that fires is removed and the rest keep
    // their order, so a ratchet's hits stay in the order the scheduler produced them.
    int keep = 0;
    for (int i = 0; i < deferred_count_; i++) {
        StepEvent &event = deferred_[i];
        if (event.frame < frames) {
            fire(event);
            continue;
        }
        event.frame -= frames;
        deferred_[keep++] = event;
    }
    deferred_count_ = keep;
}

void Engine::fire(const StepEvent &event) {
    const int track = int(event.track);
    if (track < 0 || track >= kTracks) return;

    // Rebuild this track's effective parameters: the kit, then this step's locks over the top.
    // Starting from the kit each time is what makes a lock last exactly one step -- a step with
    // no lock on a parameter gets the kit value back, with no bookkeeping to go wrong.
    //
    // Locks apply whether or not a note sounds: that is the whole point of a trigless step, and
    // why this happens before the trig check.
    // From `performed_`, not `params_`: the morph, the macros and any throw are part of the
    // sound a step starts from, and only the step's own locks go over the top of them.
    for (int p = 0; p < kTrackParams; p++) effective_[track].v[p] = performed_[track][p];

    // The lane's own pattern (core/launch.hpp): a launched part brings its locks.
    const Pattern &playing = lane(track);
    const LockView locks = pattern_step_locks(playing, track, int(event.step));
    int applied = 0;
    uint64_t locked = 0;
    // The values first, then the random ranges over them (core/pattern.hpp's lock byte): a range
    // spreads the step's lock, or the sound the step starts from when it has none. The slide bit
    // is read by start_slides below.
    uint64_t ranged = 0;
    for (const Lock *lock = locks.begin(); lock != locks.end(); ++lock) {
        const uint8_t param = lock_param(lock->param);
        if (!track_param_real(param) || applied >= kMaxLocksApplied) continue;
        applied++;
        if (lock_is_range(lock->param)) {
            ranged = ranged | (uint64_t(1) << param);
            continue;
        }
        effective_[track].v[param] = lock->value;
        locked = locked | (uint64_t(1) << param);
    }
    if (ranged != 0u) {
        const uint32_t seed = playing.seed;
        for (const Lock *lock = locks.begin(); lock != locks.end(); ++lock) {
            const uint8_t param = lock_param(lock->param);
            if (!lock_is_range(lock->param) || !track_param_real(param)) continue;
            effective_[track].v[param] =
                lock_spread(effective_[track].v[param], lock->value, seed, track,
                            int(event.step), event.loop, int(param));
        }
        locked = locked | ranged;
    }
    // Which parameters this step has locked, so the performance layer leaves them alone until
    // the next step. A lock always wins over a morph.
    locked_[track] = locked;
    // REL ALL moves a locked release too: it is relative to what the step plays, and a lock is
    // that (core/moveall.hpp). An unlocked one came moved from `performed_`.
    if (rel_all_ != 0 && locked != 0u) {
        uint8_t release[2];
        const int n = machine_release_params(machine_id_[track], release);
        for (int i = 0; i < n; i++) {
            if ((locked >> release[i] & 1u) == 0) continue;
            effective_[track].v[release[i]] = rel_all_byte(effective_[track].v[release[i]], rel_all_);
        }
    }

    // Parameter slide: the first hit of a step (re)starts its track's glides; a ratchet's later
    // hits leave them running, so a slid step glides across its own ratchet.
    if (event.ratchet_index == 0) start_slides(track, event);
    // A trig ends the track's running roll, and a spanning step starts its own.
    if (!event.trigless && event.ratchet_index == 0) span_start(track, event);

    if (!event.trigless && machines_[track] != nullptr && !muted_[track]) {
        // This prepare is REDUNDANT today, and kept on purpose. It used to be justified as
        // "prepare before triggering so the voice starts from the locked values", which
        // described a data flow this engine does not have: `audio()` resolves every tick BEFORE
        // the render loop, and the render loop prepares each sounding track from the same
        // `effective_` this function has just written -- so the locked values are in place
        // before a single sample is produced, with or without this line. Removing it changed
        // nothing in 993 tests and 539,519 checks, which is what a redundant control-rate
        // `Settings::make` per trig looks like.
        //
        // What it is really defending is the invariant that no machine's `trigger` reads a
        // prepared setting: every one of them only stores the Trig and sets `active_`
        // (dsp/vapoly.cpp, dsp/va.cpp, dsp/kick.cpp and the rest). A machine that broke that
        // would be silently wrong for its first block without this, and a few hundred cycles
        // per trig is a cheap price for not having to notice. The comment, not the call, was
        // the thing that needed fixing.
        //
        // It goes through the memo, which keeps the invariant: when the memo skips, the machine
        // already holds settings prepared from these exact bytes, for this machine, since the
        // last command -- so a lock, a machine switch, a sample swap or a project load still
        // prepares here, and an unchanged step costs a 16-byte compare instead.
        prepare_machine(track);

        // The note is folded into the key on a MELODIC track and left alone on every other
        // kind; `machine_folds_note` (core/project.hpp) says which, and why. Both VAs and GRAIN
        // fold, SAMPLE folds only while unsliced and without zones -- its slice count is read
        // after the prepare above, so a locked or scene-moved SLC counts -- and the drums never
        // do.
        //
        // History: `core/chord`'s `chord_expand` folds the step's note even for a type-`none`
        // chord, so before this the same step data played folded on a POLY track and as written
        // on a MONO one.
        const Pattern &folding = playing;
        const uint8_t key_root_now = key_root();
        const int key_scale_now = int(key_scale());
        // The slice or zone count, which only SAMPLE's fold reads (machine_folds_note): any
        // other track leaves its idle sampler, a cache line, alone.
        const int slices = machine_id_[track] == uint8_t(MachineId::sample)
                               ? pool_[track].sampler.note_picks()
                               : 0;
        const uint8_t folded = machine_folds_note(machine_id_[track], slices)
                                   ? scale_fold(event.note, key_root_now, key_scale_now)
                                   : event.note;
        // TRANSPOSE (core/transpose.hpp) after the fold, on exactly the tracks that fold: the
        // key moves with the notes. 0 on every other track and at rest.
        const bool moves = transpose_ != 0 && transpose_moves(machine_id_[track], slices);
        const uint8_t note = moves ? transpose_apply(folded, transpose_, transpose_semis_,
                                                     key_root_now, key_scale_now)
                                   : folded;
        sent_note_[track] = note;

        Trig trig;
        trig.note = note;
        trig.velocity = event.velocity;
        trig.accent = event.accent;
        trig.slide = event.slide;
        trig.frame = event.frame;
        // LEN ALL (core/moveall.hpp) on the step's gate; 0 and "no gate" come back unchanged.
        trig.gate_frames = len_all_frames(gate_frames_for(track, event.length_index), len_all_);
        // A roll's hit lasts half its rate, as a note repeat's does: LEN is the whole roll's.
        if (event.span_ticks != 0) {
            const float half = 0.5f * float(event.span_ticks) * samples_per_tick_;
            trig.gate_frames = half < 1.0f ? 1u : uint32_t(half);
        }
        // HAT's OPN (dsp/hat.hpp): a step longer than one plays open. A roll's hits and an
        // ENERGY ghost are short, so closed.
        trig.open = event.open || (event.span_ticks == 0 && !event.ghost &&
                                   length_sixteenths(event.length_index) > kLengthSixteenthsOfStep[8]);

        // MIDI out's copy of the trig. An accent is the top velocity, the nearest thing MIDI
        // has, and a step with no gate lasts a step, because a note-on needs a note-off.
        const uint8_t midi_velocity = event.accent ? uint8_t(127) : event.velocity;
        const uint32_t midi_gate_frames = midi_gate(track, trig.gate_frames);
        const ArpSettings arp = arp_settings(track);
        // An ENERGY ghost on an arp track is one note, the step's own, and leaves a running arp
        // alone: a whole run on every filled-in off-beat is a second part, not a ghost. Only the
        // one-note machines get ghosts (pads and MID never fill, core/energy.hpp), so the note
        // goes down the plain path below.
        if (arp.on() && !event.ghost) {
            // The arp takes the step: its notes (the chord on POLY, the one note elsewhere) become
            // a cycle walked at the arp's rate for the step's length -- or until the next step,
            // for a step with no length. The first hit is now, on the step's own frame.
            uint8_t input[kChordMaxNotes];
            int count = 1;
            input[0] = folded;   // arp_play transposes each hit
            const uint8_t packed = folding.tracks[track].steps[event.step].chord;
            if (polys_[track] != nullptr) {
                count = chord_expand(event.note, packed, key_root_now, key_scale_now, input,
                                     PolyMachine::kVoices);
                count = with_extra_notes(folding, track, event.step, input, count, key_root_now,
                                         key_scale_now, true, PolyMachine::kVoices);
            } else if (machine_id_[track] == uint8_t(MachineId::midi)) {
                // MID sends a chord step as its chord (below), so its arp runs through the
                // chord too, rather than repeating the root alone.
                const bool chord = (packed & kChordTypeMask) != uint8_t(ChordType::none);
                if (chord) {
                    count = chord_expand(event.note, packed, key_root_now, key_scale_now, input,
                                         kChordMaxNotes);
                }
                count = with_extra_notes(folding, track, event.step, input, count, key_root_now,
                                         key_scale_now, chord, kChordMaxNotes);
            }
            ArpRun &run = seq_arp_[track];
            run.mode = arp.mode;
            run.var = arp.var;
            run.rate = arp.rate_ticks;
            run.gate_percent = arp.gate_percent;
            run.length = uint8_t(arp_cycle(input, count, arp, run.cycle));
            run.velocity = event.velocity;
            run.accent = event.accent;
            run.hit = 0;
            run.slot = 0;
            // A new draw every run: RND and the chance ratchets are random on every pass, not one
            // fixed pattern (Roland, 2026-11-27).
            run.seed = arp_new_seed(track, event.step);
            run.next_tick = tick_ + run.rate;
            const uint32_t gate = trig.gate_frames;
            run.end_tick = 0xFFFFFFFFu;
            if (gate > 0 && samples_per_tick_ > 0.0f) {
                // Rounded, and exclusive: a one-step length at 1/32 is the hits on 0 and 12, and not
                // a third on the next step's own tick.
                run.end_tick = tick_ + uint32_t(float(gate) * inv_samples_per_tick_ + 0.5f);
            }
            run.on = run.length > 0;
            if (run.on) arp_live_ = uint16_t(arp_live_ | arp_bit(track, false));
            if (run.on) arp_hit(track, run, event.frame);
            if (track == duck_source_) mixer_.trigger_duck(event.frame);
            return;
        }

        if (polys_[track] != nullptr) {
            // A POLY track plays a CHORD, which is several notes on one frame rather than one
            // call carrying several notes. That is deliberate and it is why VA POLY's allocator
            // counts a voice busy from the moment it takes a trig: a machine that waited for the
            // trig's frame would give every note of the chord the same voice and play one note.
            //
            // `chord_expand` folds the step's note into the key and stacks the chord's intervals
            // on it, each folded too, and returns them ascending. It is capped at the voices
            // this machine actually has, and the cap applies BEFORE inverting, so a six-voice
            // eleventh comes out as the bottom six notes of that chord rather than six notes
            // from its middle (core/chord.hpp says why). A chord type of `none` expands to one
            // note -- the folded root -- so an ordinary melodic POLY part needs no special case
            // here, and gets the fold the comment above says a MONO part does not.
            const uint8_t packed = folding.tracks[track].steps[event.step].chord;
            uint8_t notes[kChordMaxNotes];
            // In unison (WID 64-127, core/width.hpp) every note takes two voices, so the machine
            // holds half as many notes, and the cap halves with it. Capped at six, a MIN7 in
            // unison reached the machine as four notes, and its fourth took the root's pair: the
            // bottom note went, where the cap exists to keep the bottom notes.
            polys_[track]->set_width(width_sanitized(sounding(track).v[kMixWidth]));
            const int note_cap = PolyMachine::kVoices / polys_[track]->voices_per_note();
            // `event.note` and not `note`: `chord_expand` folds the root itself, so handing it
            // an already-folded note would be a second fold -- harmless, since folding a note
            // that is in the scale returns it, but it would hide which side owns the rule.
            int voiced = chord_expand(event.note, packed, key_root_now, key_scale_now, notes,
                                      note_cap);
            // And the notes that were played into the step beside its own (core/stepnotes.hpp),
            // folded like the rest of the chord, within the same six voices.
            voiced = with_extra_notes(folding, track, event.step, notes, voiced, key_root_now,
                                      key_scale_now, true, note_cap);
            for (int i = 0; i < voiced && moves; i++) {
                notes[i] = transpose_apply(notes[i], transpose_, transpose_semis_, key_root_now,
                                           key_scale_now);
            }
            for (int i = 0; i < voiced; i++) {
                trig.note = notes[i];
                // The budget across every POLY track (kPolyVoiceBudget, engine.hpp).
                if (!make_room_for_poly_voice(track, trig.note)) continue;
                machines_[track]->trigger(trig);
            }
            // MIDI out gets the whole chord: the budget is about this box's CPU, and an
            // outboard synth's voices are not ours to count.
            send_midi_notes(track, notes, voiced, midi_velocity, trig.frame, midi_gate_frames);
        } else if (machine_id_[track] == uint8_t(MachineId::midi)) {
            // MID plays nothing here. A step with a chord sends the chord, folded and voiced
            // exactly as VA POLY would play it; a plain step sends its note as written.
            // The step's locks first, as CCs, so the synth plays this note with them -- the
            // per-block pass would send them after the note-on, a block too late for its attack.
            send_midi_ccs(track);
            const uint8_t packed = folding.tracks[track].steps[event.step].chord;
            uint8_t notes[kChordMaxNotes];
            int count = 1;
            notes[0] = note;
            const bool chord = (packed & kChordTypeMask) != uint8_t(ChordType::none);
            if (chord) {
                count = chord_expand(event.note, packed, key_root_now, key_scale_now, notes,
                                     kChordMaxNotes);
            }
            // Played-in extra notes: folded with a chord type, as written without one.
            count = with_extra_notes(folding, track, event.step, notes, count, key_root_now,
                                     key_scale_now, chord, kChordMaxNotes);
            send_midi_notes(track, notes, count, midi_velocity, trig.frame, midi_gate_frames);
        } else {
            if (!frozen_[track].on()) machines_[track]->trigger(trig);
            send_midi_notes(track, &note, 1, midi_velocity, trig.frame, midi_gate_frames);
        }

        // Once per step, not once per note: a chord is one trig as far as the screen is
        // concerned, and eight LEDs flashing six times would be a worse display, not a better
        // one. A ghost lights nothing: `event.step` is the trig it borrows from, not a step
        // that played, and the GRID glow would mark a hit the pattern does not have.
        note_started(track, trig.velocity, event.frame, !event.ghost);

        if (track == duck_source_) mixer_.trigger_duck(event.frame);
    }
}

// A choke group's cut (choke_group in engine.hpp): the fade from where the choke landed, or from
// the block's start when it carries on from the last block, then kill_all once it reaches 0.
// True when the cut is done: the caller clears the track's chain once this block has been
// through it (Engine::process), as silence_track does for every other cut.
bool Engine::run_choke(int t, float *mono, uint32_t frames, float *right) {
    const uint32_t from = choke_at_[t] < frames ? choke_at_[t] : frames;
    if (right != nullptr) {
        (void)strata_choke_fade(right + from, int(frames - from), choke_gain_[t],
                                1.0f / float(kChokeFadeFrames));
    }
    const float gain = strata_choke_fade(mono + from, int(frames - from), choke_gain_[t],
                                         1.0f / float(kChokeFadeFrames));
    if (gain > 0.0f) {
        choke_gain_[t] = gain;
        choke_at_[t] = 0;              // carries on from the next block's first frame
        return false;
    }
    machines_[t]->kill_all();
    choke_at_[t] = kNoChokeFrame;
    choke_gain_[t] = 1.0f;
    return true;
}

// The metronome (engine.hpp): on every beat while CLICK is on, and on every beat of a count-in
// whether it is or not. A bar's first beat is the higher click. Two modulos a tick, and only
// while it clicks: control rate, as roll_tick's one (this chip divides integers in software).
// The tick is the clock's own, and a count-in is whole bars, so the bars line up either way.
void Engine::metronome_tick(uint32_t tick, uint32_t frame) {
    const bool counting = tick < count_in_end_;
    if (!click_on_ && !counting) return;
    const uint32_t beat_ticks = uint32_t(enaga::clock::ppqn);
    if (tick % beat_ticks != 0u) return;
    const bool bar = tick % kTicksPerBar == 0u;
    click_.trigger(frame, bar);
}

// --- the LFOs -------------------------------------------------------------
//
// Once per block, after the locks: each track whose LFO is on gets `modulated_`, its effective
// parameters with the destination byte moved, and `sounding()` hands that to prepare. A track
// whose LFO is off is prepared from `effective_` exactly as before, which is what keeps every
// existing render bit-exact: nothing below runs for it but one compare.

void Engine::run_lfos(uint32_t frames, bool running, uint32_t position, float fraction_in) {
    for (int t = 0; t < kTracks; t++) {
        const uint8_t *bytes = &effective_[t].v[kParams];
        const uint8_t slow = lfo_slow_sanitized(project_.kit.tracks[t].lfo_slow);
        if (!same_bytes(lfo_bytes_[t], bytes, kLfoParams) || lfo_slow_made_[t] != slow) {
            for (int i = 0; i < kLfoParams; i++) lfo_bytes_[t][i] = bytes[i];
            lfo_slow_made_[t] = slow;
            lfo_settings_[t] = LfoSettings::make(bytes, kLfoSlowFactor[slow]);
        }
        const LfoSettings &s = lfo_settings_[t];
        // A note since the last block (note_started): taken whether or not the LFO is on now,
        // so a flag cannot linger and restart a cycle on a later block with no note in it.
        const bool restart = lfo_restart_[t];
        lfo_restart_[t] = false;

        float pitch_mod = 0.0f;
        // POS on a WAVE machine as the LFO and the slots move it, unrounded, in counts: -1 while
        // nothing moves it. The machine is handed what the byte's rounding left out.
        float pos_exact = -1.0f;
        // The mod slots (core/modslot.hpp): either on keeps `modulated_`, and one on LFO keeps
        // the LFO running though its own DEP or DST is off. With neither, as before.
        const KitModSlot *const mod = project_.kit.tracks[t].mod;
        const bool slots = mod[0].on() || mod[1].on();
        const bool lfo_wanted = s.on() || (mod[0].on() && mod[0].source == kModSrcLfo) ||
                                (mod[1].on() && mod[1].source == kModSrcLfo);
        lfo_running_[t] = s.on();
        if (!lfo_wanted && !slots) {
            modulating_[t] = false;
        } else {
            const auto id = MachineId(machine_id_[t]);
            const bool va_filter = machine_has_voice_filter(uint8_t(id));
            const LfoTrig trig = lfo_trig(project_.kit.tracks[t].lfo_trig);
            // The cycle's advance this block: Hz x seconds free, ticks / cycle synced. RETRIG and
            // ONE-SHOT count from the note, so they always advance by the block; FREE synced to a
            // running clock seeks the clock's own position instead.
            const float cycles = s.sync_ticks == 0
                                     ? s.hz * float(frames) * inv_rate_
                                     : float(frames) * inv_samples_per_tick_ * s.inv_sync_ticks;
            float value = 0.0f;
            if (lfo_wanted) {
                if (trig != LfoTrig::free) {
                    // The note starts the cycle on this block's value at phase 0; it moves on from
                    // the next block. A block is 1.3 ms, well inside a note's attack.
                    if (restart) lfo_[t].restart();
                    const float step = restart ? 0.0f : cycles;
                    value = trig == LfoTrig::one_shot ? lfo_[t].one_shot(s.wave, step)
                                                      : lfo_[t].advance(s.wave, step);
                } else if (s.sync_ticks == 0) {
                    value = lfo_[t].advance(s.wave, cycles);
                } else if (running) {
                    // On the clock's own position, so a synced LFO sits on the bar wherever the
                    // song is and follows an external clock. A multiply and a floor rather than
                    // `%`: this chip has no integer divide. A float holds the position to well
                    // under a tick for the first 2^24 ticks, about 22 hours at 130 BPM.
                    const float fraction = fraction_in < 0.0f ? 0.0f
                                           : (fraction_in > 1.0f ? 1.0f : fraction_in);
                    float phase = (float(position) + fraction) * s.inv_sync_ticks;
                    phase -= float(enaga::dsp::floor_int(phase));
                    value = lfo_[t].seek(s.wave, phase >= 1.0f || phase < 0.0f ? 0.0f : phase);
                } else {
                    // Stopped: keep moving at the tempo, so the sound does not freeze between
                    // takes.
                    value = lfo_[t].advance(s.wave, cycles);
                }
                lfo_value_[t] = value;
                const float phase = lfo_[t].phase();
                status_.lfo_phase[t].store(
                    uint8_t(phase <= 0.0f ? 0.0f : (phase >= 1.0f ? 255.0f : phase * 255.0f)),
                    std::memory_order_relaxed);
            }

            modulated_[t] = effective_[t];
            const bool insert_chain = id != MachineId::midi && !va_filter;
            if (s.on()) {
                uint8_t &target = modulated_[t].v[s.dest];
                // A cutoff stops at about 100 Hz and swings about three octaves at most
                // (dsp/lfo.hpp). Worked out every block: the machine can change under an
                // unchanged LFO. MID has no audio, so its bytes go out unfloored and unscaled. A
                // VA or WAVE track's slot 5 is TON (D8), not the insert's cutoff: no floor there.
                const uint8_t floor = lfo_cutoff_floor(s.dest, va_filter, insert_chain);
                const float span = lfo_span(s.dest, va_filter, insert_chain);
                const uint8_t moved = lfo_apply(target, value, s.depth, floor, span);
                lfo_shown_[t] = moved;
                if (va_filter && s.dest == page_first(Page::src)) {
                    // TUN on a synth machine glides: a float to the voices, the byte left alone,
                    // so a slow sweep does not step and a held note follows (dsp/lfo.hpp, "Block
                    // rate").
                    pitch_mod = lfo_pitch_semis(value, s.depth);
                } else {
                    // POS on a WAVE machine: the byte moves as before and the machine gets the
                    // rest of the count (Machine::set_pos_mod), so a sweep glides.
                    if (machine_is_wave(uint8_t(id)) && s.dest == kWavePosSlot) {
                        const float exact = float(target) + lfo_counts(value, s.depth, span);
                        pos_exact = exact < 0.0f ? 0.0f : (exact > 127.0f ? 127.0f : exact);
                    }
                    target = moved;
                }
            }
            // After the LFO, so a slot moves the byte from where the LFO left it.
            run_mod_slots(t, s, value, cycles, restart, va_filter, insert_chain, pitch_mod,
                          machine_is_wave(uint8_t(id)) ? &pos_exact : nullptr);
            modulating_[t] = true;
        }
        if (!slots) {
            mod_value_[t][0] = 0.0f;
            mod_value_[t][1] = 0.0f;
        }

        // To the machine only when it changes, or when the track has a new machine: with the
        // LFO off and nothing sent before, two compares.
        // VariSpeed rides on the same call (core/varispeed.hpp): for a synth it adds to the LFO's
        // semitones, and every other machine has no LFO pitch here, so it gets VariSpeed alone.
        Machine *machine = machines_[t];
        const float sent = pitch_mod + vari_semis_;
        if (sent != sent_pitch_[t] || machine != pitch_mod_machine_[t]) {
            if (machine != nullptr) machine->set_pitch_mod(sent);
            pitch_mod_machine_[t] = machine;
            sent_pitch_[t] = sent;
        }
        // And the tempo, for a machine with a synced setting of its own (the WAVE pair's SCN
        // SPD): when it changes, or when the track has a new machine. Two compares otherwise.
        if (samples_per_tick_ != tick_frames_sent_[t] || machine != tick_frames_machine_[t]) {
            if (machine != nullptr) machine->set_tick_frames(samples_per_tick_);
            tick_frames_machine_[t] = machine;
            tick_frames_sent_[t] = samples_per_tick_;
        }
        pitch_mod_[t] = pitch_mod;
        // POS's fraction of a count (WAVE only; 0 when nothing moves it), as the pitch is sent.
        const float pos_mod = pos_exact < 0.0f ? 0.0f : pos_exact - float(modulated_[t].v[kWavePosSlot]);
        if (pos_mod != sent_pos_[t] || machine != pos_mod_machine_[t]) {
            if (machine != nullptr) machine->set_pos_mod(pos_mod);
            pos_mod_machine_[t] = machine;
            sent_pos_[t] = pos_mod;
        }
    }
}

// The two mod slots, over `modulated_` after the LFO (core/modslot.hpp). `lfo` and `cycles` are
// the LFO's settings and this block's advance, which ENV runs its own one-shot on; `restart` is
// a note since the last block. A slot that is off costs one test.
void Engine::run_mod_slots(int t, const LfoSettings &lfo, float lfo_value, float cycles,
                           bool restart, bool va_filter, bool insert_chain, float &pitch_mod,
                           float *pos_exact) {
    const KitModSlot *const mod = project_.kit.tracks[t].mod;
    // Each note: ENV from its start, a new RND. Only for a slot that reads them, so an unused
    // source costs nothing.
    bool env = false;
    bool rnd = false;
    for (int i = 0; i < kModSlots; i++) {
        env = env || (mod[i].on() && mod[i].source == kModSrcEnv);
        rnd = rnd || (mod[i].on() && mod[i].source == kModSrcRnd);
    }
    float env_value = 0.0f;
    if (env) {
        if (restart) mod_env_[t].restart();
        env_value = mod_env_[t].one_shot(lfo.wave, restart ? 0.0f : cycles);
    }
    if (rnd && restart) mod_random_[t] = mod_dice_[t].bipolar();

    for (int i = 0; i < kModSlots; i++) {
        const KitModSlot &slot = mod[i];
        if (!slot.on()) {
            mod_value_[t][i] = 0.0f;
            continue;
        }
        const float value = slot.source == kModSrcLfo   ? lfo_value
                            : slot.source == kModSrcEnv ? env_value
                            : slot.source == kModSrcVel ? mod_velocity_value(mod_velocity_[t])
                            : slot.source == kModSrcPrs ? mod_pressure_[t]
                                                     : mod_random_[t];
        mod_value_[t][i] = value;
        // TUN on a synth glides by a float, as the LFO's does; every other byte moves, and a
        // cutoff stops at the floor the LFO, the macros and the morph stop at (D9).
        if (va_filter && slot.dest == page_first(Page::src)) {
            pitch_mod += mod_pitch_semis(value, slot.depth);
            continue;
        }
        uint8_t &target = modulated_[t].v[slot.dest];
        if (pos_exact != nullptr && slot.dest == kWavePosSlot) {
            // POS on a WAVE machine, unrounded too (run_lfos): from where the LFO left it.
            const float from = *pos_exact < 0.0f ? float(target) : *pos_exact;
            const float exact = from + value * float(slot.depth);
            *pos_exact = exact < 0.0f ? 0.0f : (exact > 127.0f ? 127.0f : exact);
        }
        target = mod_apply(target, value, slot.depth,
                           lfo_cutoff_floor(slot.dest, va_filter, insert_chain));
    }
}

// --- the block ------------------------------------------------------------

void Engine::sync_stems() {
    const bool want = stems_on_ || usb_stems_;
    mixer_.set_stem_returns(stems_on_);   // the returns' plane is the card's alone
    mixer_.set_stem_frames(usb_stems_);   // and the interleaved blocks USB's
    if (want != mixer_.stems_on()) mixer_.set_stems(want);
}

// USB's Out 1-8: track t's stem, after its insert chain, fader, pan and mute and before the drum
// bus and the master, to Out t + 1 (enaga::usb::send, interleaved like `out`). The sends' returns
// and the master stay on Main. A track that added nothing this block sends nothing, and an Out
// nobody adds to is silent, so an idle or muted track costs nothing. The mixer interleaves each
// track's block in the pass that adds it to its bus (Mixer::set_stem_frames).
void Engine::send_usb(int frames) {
    const uint8_t sounding = mixer_.stems_sounding();
    for (int t = 0; t < kTracks; t++) {
        if ((sounding >> t & 1u) == 0) continue;
        enaga::usb::send(t + 1, mixer_.stem_frames(t), uint32_t(frames));
    }
}

void Engine::process(const float *in, float *out, uint32_t frames) {

    if (!ready_) {
        for (uint32_t i = 0; i < 2 * frames; i++) out[i] = 0.0f;
        return;
    }

    arp_ratchets_done_ = false;          // see arp_ratchets, below
    // No track has started a note in this block yet (choke_group).
    for (int t = 0; t < kTracks; t++) note_frame_[t] = kNoChokeFrame;

    sync_widths();
    apply_commands();
    sync_widths();          // a kit, a machine or a width that just arrived, before any trig

    // The CPU guard, before any trig: a lowered budget must be in force for this block's notes.
    run_cpu_guard();

    // A pattern switch's EVOLVE bookkeeping, one track a block (switch_pattern).
    evolve_switch_step();

    // MIDI out's note-offs that fall in this block, and any a full queue refused earlier.
    // Before this block's trigs, so a note ending as the same pitch starts again is ended first.
    midi_out_.begin_block(midi_sink_, frames);
    // A program change a full queue refused (switch_pattern), tried again each block.
    send_program_pending();

    // The kit with the morph, the macros and any throw over it. Control rate, and only when one
    // of them has moved.
    apply_performance();

    // The scheduler spaces ratchet hits in samples, so it needs to know how long a tick is.
    // Re-derive only when the tempo actually moves: this is a float divide, which the C674x does
    // in hardware, but there is no reason to do it every block. (Integer division is the one to
    // avoid here -- this chip has no integer divide instruction at all.)
    enaga::clock::State clock_now = enaga::clock::state();
    // A STOP ends a count-in, whether it ran out or not: the next START is a plain one unless the
    // UI arms another (Cmd::count_in).
    if (was_running_ && !clock_now.running) {
        count_in_end_ = 0;
        click_.stop();
        // ARR REC: STOP ends the take, the pass in progress by the half rule.
        if (arr_.on) arr_end(tick_, false);
    }
    was_running_ = clock_now.running != 0;
    // Everything below that follows the beat (the LFOs' sync, the master effects' phase) follows
    // the pattern's position, which a count-in puts behind the clock's.
    clock_now.position = clock_now.position > count_in_end_ ? clock_now.position - count_in_end_ : 0u;
    if (clock_now.tempo != tempo_) {
        tempo_ = clock_now.tempo;
        const float bpm = tempo_ > 1.0f ? tempo_ : 1.0f;
        samples_per_tick_ = rate_ * 60.0f / (bpm * float(enaga::clock::ppqn));
        inv_samples_per_tick_ = enaga::dsp::reciprocal(samples_per_tick_);
        reconfigure();
    }

    // What `resolve_tick` compares a ratchet hit's frame against.
    block_frames_ = frames;
    {
        // Step warming: the blocks before each bar read its code into L2 (app/stepwarm.hpp).
        int left = -1;
        if (clock_now.running && samples_per_tick_ > 0.0f) {
            const uint32_t pos = clock_now.position;
            if (pos >= warm_bar_tick_ || warm_bar_tick_ - pos > kWarmTicks)
                warm_bar_tick_ = (pos / kWarmTicks + 1u) * kWarmTicks;
            const float ticks = float(warm_bar_tick_ - pos) - clock_now.fraction;
            left = int(ticks * samples_per_tick_ * kInverseBlock);
        }
        step_warm_.block(left, left >= 0 ? step_warm_groups() : 0u);
    }

    // Ratchet hits deferred from earlier blocks, before this block's own ticks: they are older,
    // and a machine's voice allocation sees triggers in the order they arrive.
    deliver_deferred(frames);

    // The arps' ratchet repeats due in this block. A hit before this line (a command, a deferred
    // step) counted its repeats from this block's start; one after it counts from the next's.
    arp_ratchets(frames);

    // Note repeat and held arps with the transport stopped: no ticks arrive, so they count frames.
    if (!enaga::clock::running()) {
        roll_free(frames);
        stutter_free(frames);
        arp_free(frames);
    }

    // Enaga's clock reports the ticks falling in this block, each with the frame it lands on.
    // That frame is what makes a step start on an exact sample.
    //
    // A count-in's ticks only click; after it, every tick is counted from its end, so the
    // pattern starts at tick 0 as from a plain START (metronome_tick in engine.hpp).
    enaga::clock::Tick ticks[16];
    const uint32_t tick_count = enaga::clock::ticks(ticks, 16);
    for (uint32_t i = 0; i < tick_count; i++) {
        metronome_tick(ticks[i].tick, ticks[i].frame);
        if (ticks[i].tick < count_in_end_) continue;
        const uint32_t tick = ticks[i].tick - count_in_end_;
        resolve_tick(tick, ticks[i].frame);
        span_tick(tick, ticks[i].frame);
        roll_tick(tick, ticks[i].frame);
        stutter_tick(tick, ticks[i].frame);
        arp_tick(tick, ticks[i].frame);
    }

    // What the performance layer produced, into the values the machines read -- except where the
    // current step has a lock, which always wins. Without this a morph would only be heard at
    // the next trig, and sweeping VALUE between steps would do nothing at all.
    for (int t = 0; t < kTracks; t++) {
        const uint64_t locked = locked_[t];
        // Most steps lock nothing: then it is one 32-byte copy, not 32 tested bytes.
        if (locked == 0u) {
            __builtin_memcpy(effective_[t].v, performed_[t], sizeof performed_[t]);
            continue;
        }
        for (int p = 0; p < kTrackParams; p++) {
            if ((locked >> p & 1u) != 0) continue;
            effective_[t].v[p] = performed_[t][p];
        }
    }

    // Parameter slides, over the step's locks they glide from.
    run_slides(frames);

    // The LFOs, last, over everything: the kit, the morph, the macros and the step's locks all
    // decide where the destination sits, and the LFO moves it about there (dsp/lfo.hpp).
    run_lfos(frames, clock_now.running, clock_now.position, clock_now.fraction);
    // A MID track's knobs, locks, scenes, macros and LFO, as CCs, now that all of them are in.
    send_midi_ccs(frames);

    // A streamed sample's next frames, before anything renders from them.
    top_up_streams();
    top_up_audition();

    // The performance mixer's plan over the sends and the master (core/perffx.hpp): copies, so
    // the project's settings are untouched and amount 0 hands the mixer exactly what it had.
    // The tracks' send raise is in apply_performance, with the rest of the performance layer.
    // The drum bus's members (dsp/buses.hpp): the KICK, SNARE, HAT and PERC tracks; and its BOM
    // at the first KICK track's note, from TUN as dsp/kick.cpp maps it (25-120 Hz, 64 = 55 Hz).
    {
        uint8_t drums = 0;
        float boom_hz = 55.0f;
        bool kick_found = false;
        for (int t = 0; t < kTracks; t++) {
            const uint8_t id = project_.kit.tracks[t].machine;
            const bool drum = id == uint8_t(MachineId::kick) || id == uint8_t(MachineId::snare) ||
                              id == uint8_t(MachineId::hat) || id == uint8_t(MachineId::perc);
            drums = uint8_t(drums | (drum ? 1u << t : 0u));
            if (id == uint8_t(MachineId::kick) && !kick_found) {
                kick_found = true;
                boom_hz = 25.0f * enaga::dsp::exp2(2.2572390f * float(project_.kit.tracks[t].params[0]) *
                                                   (1.0f / 127.0f));
            }
        }
        mixer_.set_drum_bus(drums, boom_hz);
    }
    if (perf_plan_ == PerfPlan{}) {
        mixer_.prepare(sends_, master_);
    } else {
        SendSettings sends = sends_;
        MasterSettings master = master_;
        apply_perf_plan(sends, master);
        mixer_.prepare(sends, master);
    }
    // The held master moves, from the mixer's ECHO FREEZE and TAPE STOP (their FUNC chords
    // retired 2026-11-25, backlog D5).
    if (perf_plan_.delay_freeze != freeze_applied_) {
        mixer_.freeze_delay(perf_plan_.delay_freeze);
        freeze_applied_ = perf_plan_.delay_freeze;
    }
    tape_stop_.hold(perf_plan_.tape_stop);
    // USB's Out 1-8 (send_usb): a computer recording the Multitrack device turns the mixer's
    // stem planes on, and its stopping turns them off unless the card's STEMS still want them.
    // One call through the host table a block; nothing else costs while nobody records.
    const bool usb = enaga::usb::outputs() >= kTracks;
    if (usb != usb_stems_) {
        usb_stems_ = usb;
        sync_stems();
        status_.usb_stems.store(usb ? 1u : 0u, std::memory_order_relaxed);
    }
    mixer_.begin_block(int(frames));

    // A bounce's tap, only while its take is running: the track's own block, from the mixer.
    const int tapped = capture_.recording() && capture_.channels() == 1 ? int(capture_track_) : -1;
    if (tapped >= 0) enaga_clear(capture_tap_, int(frames));

    uint8_t voices = 0;
    const bool running = clock_now.running;
    // Each track's block peak for its meter (Status::track_milli): the master's peak loop over
    // the machine's own block, before the chain consumes it. 0 for a track that did not render.
    float track_peak[kTracks] = {};
    for (int t = 0; t < kTracks; t++) {
        Machine *machine = machines_[t];

        // A frozen track plays its loop instead of its machine (dsp/frozen.hpp): through its
        // chain, fader, pan, sends and duck as ever. Muted, it only keeps its place.
        if ((frozen_on_ >> t & 1u) != 0) {          // frozen_[t].on() (frozen_on_)
            if (muted_[t]) {
                frozen_[t].skip(int(frames));
                continue;
            }
            // A frozen track plays its loop, which no choke cuts.
            choke_at_[t] = kNoChokeFrame;
            choke_gain_[t] = 1.0f;
            prepare_chain(t);
            float *mono = mixer_.scratch();
            enaga_clear(mono, int(frames));
            frozen_[t].render_add(mono, int(frames), running);
            track_peak[t] = strata_master_peak(mono, mono, int(frames));
            // A bounce of a frozen track is its loop through its chain, as it is heard.
            if (t == tapped && !capture_prechain_) mixer_.add_track_tapped(t, mono, capture_tap_);
            else mixer_.add_track(t, mono);
            continue;
        }

        if (machine == nullptr || muted_[t] || !machine->active()) {
            // A choke on a track with nothing to render: nothing to fade, so it is over. A muted
            // track's voices are cut all the same, or they would sound again on unmute.
            if (choke_at_[t] != kNoChokeFrame) {
                if (machine != nullptr) machine->kill_all();
                mixer_.chain(t).clear_state();   // nothing stored for the next note (run_choke)
                choke_at_[t] = kNoChokeFrame;
                choke_gain_[t] = 1.0f;
            }
            // SLAP's echoes ring on after the machine stops (or is muted): the chain runs on
            // silence until they are spent. Otherwise WID's and SLAP's lines go quiet for the
            // next note.
            if (mixer_.chain(t).tail()) {
                prepare_chain(t);
                float *silence = mixer_.scratch();
                enaga_clear(silence, int(frames));
                mixer_.add_tail(t, silence);
                continue;
            }
            mixer_.chain(t).idle();
            continue;
        }

        // From effective_, not params_: this is where a parameter lock has to be honoured, for
        // every block of the step rather than only the one that triggered it.
        // Only when something they read has moved (prepare_machine, above).
        prepare_machine(t);
        prepare_chain(t);

        float *mono = mixer_.scratch();
        enaga_clear(mono, int(frames));
        // A POLY or GRAIN track with a width renders in stereo (core/width.hpp): its voices or
        // grains each at their place, through a stereo chain; so does a SAMPLE track playing a
        // stereo file, as its pair. Everything after the chain is as a mono track's.
        Machine *wide = machine->stereo() ? machine : nullptr;
        float *right = wide != nullptr ? mixer_.scratch_right() : nullptr;
        if (wide != nullptr) {
            enaga_clear(right, int(frames));
            wide->render_add_stereo(mono, right, int(frames));
        } else {
            machine->render_add(mono, int(frames));
        }
        const bool choked = choke_at_[t] != kNoChokeFrame && run_choke(t, mono, frames, right);
        track_peak[t] = strata_master_peak(mono, right != nullptr ? right : mono, int(frames));
        if (right != nullptr) {
            // A freeze records the machine's middle, mono, as every frozen track plays; a bounce
            // takes the chain's middle (InsertChain::process_pair).
            if (t == tapped && capture_prechain_) {
                for (uint32_t i = 0; i < frames; i++) capture_tap_[i] = 0.5f * (mono[i] + right[i]);
            }
            mixer_.add_pair(t, mono, right, t == tapped && !capture_prechain_ ? capture_tap_ : nullptr);
            if (choked) mixer_.chain(t).clear_state();
            voices++;
            continue;
        }
        // A freeze records the machine alone, before the chain it will go on running through.
        if (t == tapped && capture_prechain_) {
            for (uint32_t i = 0; i < frames; i++) capture_tap_[i] = mono[i];
        }
        if (t == tapped && !capture_prechain_) mixer_.add_track_tapped(t, mono, capture_tap_);
        else mixer_.add_track(t, mono);
        // A choke that ended in this block cut the machine dead, and a track whose machine is
        // idle is not rendered: its chain would hold the filter's ringing and the DC blocker's
        // swing and play them on the next note. Cleared AFTER the block went through it, so the
        // fade itself is filtered as it was played.
        if (choked) mixer_.chain(t).clear_state();
        voices++;
    }

    // The line input's strip, after the tracks: both scratch blocks are free again.
    run_input(in, frames);

    mixer_.finish_block(out, int(frames));
    if (usb_stems_) send_usb(int(frames));

    for (int t = 0; t < kTracks; t++) {
        const float fallen = track_meter_[t] * kMeterFall;
        track_meter_[t] = track_peak[t] > fallen ? track_peak[t] : fallen;
        status_.track_milli[t].store(to_milli(track_meter_[t] > 1.0f ? 1.0f : track_meter_[t]),
                                     std::memory_order_relaxed);
    }

    // A stream voice that went back to frame 0 in this block needs its stream reopened.
    watch_streams();

    // The master looper, on the finished mix and before the performance effects, so a loop is
    // the kit as it played and whatever is turned on next goes over it (dsp/looper.hpp). A take
    // the transport stops under is thrown away: it would no longer be in time.
    if (!running && looper_.state() == Looper::State::recording) looper_.clear();
    looper_.process(out, int(frames), float(looper_mix_) * (1.0f / float(kPerfAmountMax)), running);

    // The mixer's own effects (dsp/masterfx.hpp), in time with the beat: the clock's place while
    // it runs, carried on from there while it is stopped.
    const float phase_step = inv_samples_per_tick_ * (1.0f / float(enaga::clock::ppqn));
    if (running) {
        const uint32_t into_beat = clock_now.position % uint32_t(enaga::clock::ppqn);
        perf_phase_ = (float(into_beat) + clock_now.fraction) * (1.0f / float(enaga::clock::ppqn));
    }
    MasterFxSettings fx;
    fx.pump = perf_plan_.pump;
    fx.crush = perf_plan_.crush;
    fx.noise = perf_plan_.noise;
    fx.gate = perf_plan_.gate;
    master_fx_.set(fx);
    master_fx_.process(out, int(frames), perf_phase_, phase_step);
    perf_phase_ += phase_step * float(frames);
    perf_phase_ -= perf_phase_ >= 1.0f ? float(int(perf_phase_)) : 0.0f;

    // Beat repeat is LAST, on the finished master: that is what "the master output" means, and
    // it is why it captures the limiter and the master filter too (dsp/repeat.hpp). The length
    // is a note value, so the frames follow the tempo. The REPEAT pad is its only owner since
    // the mixer's slot 7 became the MUTE BUS (2026-11-25).
    repeat_.set(uint32_t(float(repeat_length_ticks(repeat_length_)) * samples_per_tick_),
                repeat_pitch_);
    repeat_.hold(repeat_held_);
    repeat_.process(out, int(frames));

    // The tape stop, after beat repeat: it stops whatever is coming out, a repeat included. Two
    // beats from full speed to a standstill, so it lands with the music.
    tape_stop_.set(2.0f * float(enaga::clock::ppqn) * samples_per_tick_);
    tape_stop_.process(out, int(frames));

    // What comes out, for the screen's scopes and spectra (core/scope.hpp): every second frame.
    scope_.push(out, frames);

    // The take, from the FINISHED master: after the mixer, the limiter and beat repeat, which is
    // what comes out of the box (dsp/capture.hpp). A tap, so `out` is not modified.
    //
    // Or from the audio INPUT, when the take was armed with that source: the codec's buffer as it
    // arrives, before anything STRATA plays, so a synth sampled into a track is the synth alone.
    // A host that gives no input buffer (the tests' rigs) records silence rather than nothing, so
    // the take still ends on its frame and the card side still gets a file.
    static const float kSilence[2u * ENAGA_BLOCK_FRAMES] = {};
    const float *input = in != nullptr ? in : (frames <= ENAGA_BLOCK_FRAMES ? kSilence : nullptr);
    if (capture_.channels() == 1) capture_.process_mono(tapped >= 0 ? capture_tap_ : nullptr, int(frames));
    else capture_.process(capture_input_ ? input : out, int(frames));

    // JAM REC: the same finished master, every block, into the jam's file (app/storage.hpp, "jam
    // recording"). Before the audition and the click, so neither is ever on it. The writer turns
    // the floats into 24-bit PCM and hands them to Enaga's ring, which never waits; when the ring
    // is full the frames that do not fit are dropped and counted (Writer::frames_lost), and the
    // ones that fit are kept.
    if (jam_on_) jam_.write(out, frames);

    // STEMS: the mixer's stem planes into the ring (core/stemring.hpp); the main context packs
    // them into the two files. A full ring drops the block and counts it.
    if (stems_on_) {
        const float *planes[StemRing::kPlanes];
        for (int s = 0; s <= kTracks; s++) {
            planes[2 * s] = mixer_.stem(s, 0);
            planes[2 * s + 1] = mixer_.stem(s, 1);
        }
        stems_ring_.push(planes, int(frames));
    }

    // The input's level, every block, for the RESAMPLE screen's meter: one pass of the master's
    // own peak loop over the interleaved buffer (L and R alike, so one plane of 2n samples).
    if (in != nullptr) {
        const float peak = strata_master_peak(in, in, int(2u * frames));
        const float clipped = peak > 1.0f ? 1.0f : peak;
        status_.input_peak.store(to_milli(clipped), std::memory_order_relaxed);
    }

    // The sample browser's audition, last and outside everything: after the take's tap, so it
    // is never recorded, and after the master effects, beat repeat and the tape stop, so it is
    // the file as it is (dsp/audition.hpp).
    if (audition_on_) {
        audition_.render_add(out, int(frames));
        if (audition_.take_finished()) {
            end_audition();
        } else {
            status_.audition_frame.store(audition_.position(), std::memory_order_relaxed);
        }
    }
    // The metronome, beside the audition: for the player, never recorded (dsp/click.hpp).
    if (click_.active()) click_.render_add(out, int(frames));

    status_.resample_state.store(capture_.done()        ? 3u
                                 : capture_.recording() ? 2u
                                 : capture_.armed()     ? 1u
                                 : capture_.waiting()   ? 4u
                                                        : 0u,
                                 std::memory_order_relaxed);
    status_.resample_frames.store(capture_.frames(), std::memory_order_relaxed);
    status_.resample_clamped.store(capture_.clamped() ? 1u : 0u, std::memory_order_relaxed);
    status_.looper_state.store(uint8_t(looper_.state()), std::memory_order_relaxed);
    status_.looper_bars.store(looper_.holding() ? uint8_t(looper_.bars()) : 0u,
                              std::memory_order_relaxed);

    publish_playheads();
    publish_waves();
    publish_heard();

    // Every MIDI gate is a block nearer its end.
    midi_out_.end_block(frames);

    // Publish for the UI. Relaxed stores of single words: the UI only ever wants the newest.
    const enaga::clock::State clock = enaga::clock::state();
    // The pattern's position: the clock's less a count-in, and 0 while one is still clicking.
    const bool counting = clock.running && clock.position < count_in_end_;
    status_.tick.store(clock.position > count_in_end_ ? clock.position - count_in_end_ : 0u,
                       std::memory_order_relaxed);
    status_.count_in_beats.store(
        counting ? uint8_t(float(count_in_end_ - clock.position) *
                               (1.0f / float(enaga::clock::ppqn)) + 0.999f)
                 : uint8_t(0),
        std::memory_order_relaxed);
    status_.count_in_ticks.store(count_in_end_, std::memory_order_relaxed);
    status_.pattern_origin.store(origin_, std::memory_order_relaxed);
    status_.running.store(clock.running ? 1u : 0u, std::memory_order_relaxed);
    status_.bump_blocks();
    waves_.audio_block();   // a WAVE slot taken out two blocks ago is no longer being read
    // The samplers' bar clock moves on by this block (on_bar above sets it on each bar line):
    // one for the eight, so a block reads no sampler that is not playing.
    sampler_clock_.advance(int(frames), clock.running != 0);
    status_.voices.store(voices, std::memory_order_relaxed);
    status_.undo_depth.store(uint8_t(undo_.depth()), std::memory_order_relaxed);
    status_.redo_depth.store(uint8_t(undo_.redo_depth()), std::memory_order_relaxed);

    // Which pattern is live. Published here rather than in switch_pattern because a project load
    // moves it without going through that function, and two stores a block cost nothing.
    status_.live_bank.store(project_.bank, std::memory_order_relaxed);
    status_.live_slot.store(project_.slot, std::memory_order_relaxed);
    publish_lock_state();

    const float peak = mixer_.peak();
    status_.peak_milli.store(to_milli(peak), std::memory_order_relaxed);

    // The screen frame's master meter: the block's peak, or the last reading falling by about
    // 0.09 dB a block (20 dB in a third of a second), whichever is higher. One multiply a block.
    const float fallen = meter_ * kMeterFall;
    meter_ = peak > fallen ? peak : fallen;
    status_.meter_milli.store(to_milli(meter_), std::memory_order_relaxed);
    status_.comp_gain_milli.store(to_milli(mixer_.compressor_reduction()), std::memory_order_relaxed);
    if (peak >= 1.0f) status_.bump_limit_seen();

    // And where the pattern is in its pass: a subtraction from the boundary resolve_tick keeps,
    // no divide. Before the first tick, or a master length changed in mid-pass, it reads 0.
    const uint32_t loop = uint32_t(master_loop_ticks(live()));
    const uint32_t left = next_boundary_ - tick_;
    const uint32_t into = boundary_known_ && next_boundary_ >= tick_ && left <= loop
                              ? loop - left : 0u;
    status_.pattern_into.store(uint16_t(into), std::memory_order_relaxed);
    status_.pattern_loop.store(uint16_t(loop), std::memory_order_relaxed);
}

// --- MIDI out ---------------------------------------------------------------

bool Engine::EnagaMidi::send(const uint8_t *bytes, uint32_t count) {
    return enaga::midi::send(bytes, count);
}

uint32_t Engine::midi_gate(int track, uint32_t gate_frames) const {
    if (gate_frames > 0) return gate_frames;
    // One step, the length a step with no gate of its own is drawn with. Index 8 of
    // core/timing.hpp's table is 16 sixteenths: one step whatever the track's speed.
    const uint32_t step = gate_frames_for(track, kMidiDefaultLength);
    // Before the clock has reported a tempo there is no step to measure, so a tenth of a second.
    return step > 0 ? step : uint32_t(rate_ * 0.1f);
}

void Engine::send_midi_notes(int track, const uint8_t *notes, int count, uint8_t velocity,
                             uint32_t frame, uint32_t gate) {
    const uint8_t channel = project_.settings.midi_out[track];
    if (channel == kMidiOutOff) return;
    for (int i = 0; i < count; i++) {
        midi_out_.note_on(midi_sink_, track, channel, notes[i], velocity, frame, gate);
    }
}

void Engine::send_midi_ccs(uint32_t frames) {
    for (int t = 0; t < kTracks; t++) {
        lfo_cc_wait_[t] = lfo_cc_wait_[t] > frames ? lfo_cc_wait_[t] - frames : 0u;
        send_midi_ccs(t, true);
    }
}

void Engine::send_midi_ccs(int t, bool throttle) {
    const uint8_t channel = project_.settings.midi_out[t];
    if (machine_id_[t] != uint8_t(MachineId::midi) || channel == kMidiOutOff || muted_[t]) return;
    // The LFO's destination is worked out here from `effective_` rather than read from
    // `modulated_`: ahead of a note, the step's lock is in `effective_` but `modulated_` is
    // still last block's.
    const LfoSettings &lfo = lfo_settings_[t];
    const int lfo_dest = modulating_[t] ? int(lfo.dest) : -1;
    if (!cc_known_[t]) {
        // The values as they stand become the reference; only a MOVE is sent.
        for (int p = 0; p < kParams; p++) cc_sent_[t][p] = effective_[t].v[p];
        cc_known_[t] = true;
        return;
    }
    for (int p = 0; p < kParams; p++) {
        const uint8_t cc = MidiMachine::cc_for(p);
        uint8_t value = effective_[t].v[p];
        bool moved_by_lfo = p == lfo_dest;
        if (moved_by_lfo) value = lfo_apply(value, lfo_value_[t], lfo.depth);
        // And the mod slots, on this block's values, throttled as the LFO is.
        for (int i = 0; i < kModSlots; i++) {
            const KitModSlot &slot = project_.kit.tracks[t].mod[i];
            if (!slot.on() || slot.dest != p) continue;
            value = mod_apply(value, mod_value_[t][i], slot.depth);
            moved_by_lfo = true;
        }
        if (cc == 0 || value == cc_sent_[t][p]) continue;
        if (moved_by_lfo && throttle && lfo_cc_wait_[t] > 0) continue;
        uint8_t bytes[3];
        midi_message(bytes, 0xB0u, channel, cc, value);
        // Remembered only once it has left: a full queue is retried next block with the newest
        // value, which is all a CC needs.
        if (midi_sink_.send(bytes, 3)) {
            cc_sent_[t][p] = value;
            if (moved_by_lfo) lfo_cc_wait_[t] = uint32_t(rate_ * (kLfoCcMs * 0.001f));
        }
    }
}

void Engine::drain_commands_for_shutdown() {
    // Bounded: a ring holds far fewer than this many blocks' worth of commands.
    for (int i = 0; i < 1024 && !commands_.empty(); i++) apply_commands();
}

void Engine::end_midi_for_shutdown() {
    midi_out_.release_all(midi_sink_);
    midi_all_notes_off();
}

void Engine::send_program_pending() {
    if (program_pending_ < 0) return;
    uint8_t bytes[2];
    midi_program(bytes, uint8_t(midi_channel_ + 1u), uint8_t(program_pending_));
    if (midi_sink_.send(bytes, 2)) program_pending_ = -1;
}

// An outside clock's song position pointer: Enaga moved the clock while it was stopped (it
// locates only then) and the CONTINUE that follows resumes from `tick`. Everything STRATA counts
// from a start is put where an uninterrupted run from 0 would have it at that tick: the chain's
// entry and pass, the pattern's origin and so its steps and pass count, the bars. What was
// waiting on the old position goes, as on a restart (Cmd::restart). With no chain the playing
// pattern runs from 0, so its steps fall where the outside song's bars do.
void Engine::locate(uint32_t tick) {
    entry_start_due_ = false;   // the position decides the entry, and starts it, below
    count_in_end_ = 0;
    deferred_count_ = 0;
    span_clear();
    for (int t = 0; t < kTracks; t++) {
        seq_arp_[t].on = false;
        lane_queue_clear(lane_queue_[t]);
    }
    song_over_ = false;
    uint32_t origin = 0;
    if (chain_.active) {
        bool over = false;
        if (chain_locate(project_, tick, chain_, origin, over)) {
            const ChainEntry &entry = project_.chain[chain_.entry];
            switch_pattern(int(entry.bank), int(entry.slot));
            chain_entry_started();
            // Past a song's end: silent until the outside transport stops or starts again, as a
            // song that played out is.
            song_over_ = over;
        }
        queue_clear(queue_);          // the song position decides the pattern, not a queue
    } else if (queue_.pending) {
        // A change queued for a boundary of the old position: it happens now, as a jump back
        // makes it (resolve_tick).
        switch_pattern(int(queue_.bank), int(queue_.slot));
        queue_clear(queue_);
    }
    origin_ = origin;
    for (int t = 0; t < kTracks; t++) lane_origin_[t] = origin;
    tick_ = tick;
    // The PERF lane: the entry's moves from the step the song position is on (chain_entry_started
    // ran on the old tick, from the entry's start), and no hold timed on the old position.
    perf_lane_jumped();
    if (moves_entry_ >= 0) perf_lane_restart(tick, perf_lane_into(tick));
    // 1ST is true only if the position is in the pattern's first pass.
    const uint32_t into = tick >= origin ? tick - origin : 0u;
    scheduler_.reset(into < uint32_t(master_loop_ticks(live())));
    boundary_known_ = false;
    bar_known_ = false;
}

void Engine::midi_all_notes_off() {
    bool done[kMidiChannels + 1] = {};
    for (int t = 0; t < kTracks; t++) {
        const uint8_t channel = project_.settings.midi_out[t];
        if (channel == kMidiOutOff || channel > kMidiChannels || done[channel]) continue;
        done[channel] = true;
        uint8_t bytes[3];
        midi_message(bytes, 0xB0u, channel, kMidiAllNotesOff, 0);
        midi_sink_.send(bytes, 3);   // best effort: the tracked note-offs went first
    }
}

// --- streaming ------------------------------------------------------------------
//
// app/storage.hpp, "Streaming", has the protocol. This side reads: each block, up to
// kStreamReadFrames of each attached track's file into its fifo, converted to int16 on the way
// (core/pcm.hpp). Enaga's stream never waits (a short read is an underrun or the end), so this
// costs a copy and a conversion of what arrived and nothing else.

void Engine::stop_stream(int track) {
    StreamState &st = stream_state_[track];
    st.on = false;
    streams_on_ = uint8_t(streams_on_ & ~(1u << track));
    st.attached = false;
    st.carry = 0;
}

void Engine::fill_fifo(enaga::files::Stream &stream, StreamFifo &fifo, uint32_t total,
                       uint8_t frame_bytes, uint8_t encoding, uint8_t &carry, uint8_t *carry_bytes,
                       uint32_t most) {
    const uint32_t next = fifo.next_frame();
    if (next >= total) return;                        // the whole file is in
    uint32_t room = 0;
    int16_t *span = fifo.write_span(&room);
    uint32_t n = room < most ? room : most;
    if (n > total - next) n = total - next;
    if (n == 0) return;

    const uint32_t fb = frame_bytes;
    for (uint32_t i = 0; i < carry; i++) stream_bytes_[i] = carry_bytes[i];
    const uint32_t want = n * fb - carry;
    const uint32_t got = stream.read(stream_bytes_ + carry, want);
    const uint32_t have = carry + (got > want ? want : got);
    const uint32_t frames = stream_frames_in(have, fb);
    if (frames != 0) {
        const uint32_t did = pcm_to_s16(stream_bytes_, frames * fb, PcmFormat(encoding),
                                        fifo.channels(), span, frames);
        fifo.commit(did);
    }
    const uint32_t used = frames * fb;
    carry = uint8_t(have - used);
    for (uint32_t i = 0; i < carry; i++) carry_bytes[i] = stream_bytes_[used + i];
}

void Engine::top_up_streams() {
    for (int t = 0; t < kTracks; t++) {
        if ((streams_on_ >> t & 1u) == 0) continue;      // !st.on (streams_on_)
        StreamState &st = stream_state_[t];
        if (!st.on || !st.attached) continue;
        fill_fifo(streams_[t], fifos_[t], st.total, st.frame_bytes, st.encoding, st.carry,
                  st.carry_bytes, kStreamReadFrames);
    }
}

// --- sample audition (dsp/audition.hpp) -------------------------------------------
//
// The card side opens the file's stream at its data and, once it is filled, posts
// Cmd::audition_start; this side reads it into the player's fifo each block and plays it, until
// its last frame or a Cmd::audition_stop's fade. Then it stops reading and bumps
// Status::audition_epoch, after which the stream is the card side's to close.

void Engine::top_up_audition() {
    if (!audition_on_ || !audition_.wants_frames()) return;
    fill_fifo(audition_stream_, audition_.fifo(), audition_.total(), audition_frame_bytes_,
              audition_encoding_, audition_carry_, audition_carry_bytes_, kAuditionReadFrames);
}

void Engine::end_audition() {
    // Stop reading FIRST, then say so, as watch_streams does: the card side may close the stream
    // the moment it sees the new value.
    audition_on_ = false;
    audition_carry_ = 0;
    audition_epoch_ = uint8_t(audition_epoch_ + 1u);
    status_.audition_frame.store(0, std::memory_order_relaxed);
    status_.audition_epoch.store(audition_epoch_, std::memory_order_release);
}

void Engine::watch_streams() {
    for (int t = 0; t < kTracks; t++) {
        if ((streams_on_ >> t & 1u) == 0) continue;      // !st.on (streams_on_)
        StreamState &st = stream_state_[t];
        if (!st.on) continue;
        const Sampler &sampler = pool_[t].sampler;
        const uint32_t late = sampler.stream_late();
        stream_late_ += late - st.late_seen;
        st.late_seen = late;
        const uint32_t restarts = sampler.stream_restarts();
        if (restarts == st.restarts_seen) continue;
        st.restarts_seen = restarts;
        // Stop reading FIRST, then say so: the card side may close the stream the moment it
        // sees the new value, and the release store is what orders the two.
        st.attached = false;
        st.carry = 0;
        st.want = uint16_t(st.want + 1u);
        status_.stream_want[t].store(st.want, std::memory_order_release);
    }
    status_.stream_late.store(stream_late_, std::memory_order_relaxed);
}

// --- LOCK (core/lockstore.hpp) ----------------------------------------------
//
// The live set is spread over the engine (the pattern in the project, the sound in `params_`,
// the faders in `mix_`, the send and master bytes in the settings, the mutes, the morph and the
// macro positions); these two gather it into one LiveState and put one back.

void Engine::capture_live(LiveState &state) const {
    // The playing pattern as it is, and apart from it what each lane plays (core/lockstore.hpp,
    // "Launched lanes stay launched"): a borrowed part is never copied into the pattern.
    __builtin_memcpy(&state.pattern, &live(), sizeof state.pattern);
    for (int t = 0; t < kTracks; t++) {
        state.lanes[t] = lane_borrowed(project_, t) ? project_.settings.lane_source[t] : kLaneOwn;
    }
    static_assert(kKitParams == kTrackParams, "a lock holds the kit's bytes as the engine has them");
    for (int t = 0; t < kTracks; t++) {
        __builtin_memcpy(state.params[t], params_[t].v, kKitParams);
        state.level[t] = mix_[t].level;
    }
    __builtin_memcpy(state.sends, project_.settings.sends, sizeof state.sends);
    __builtin_memcpy(state.master, project_.settings.master, sizeof state.master);
    state.mutes = mute_state_capture(muted_);
    for (int m = 0; m < kMacros; m++) state.macros[m] = macro_position_[m];
    state.morph = morph_;
    state.rel_all = rel_all_;
    state.len_all = len_all_;
    state.rnd_unit = perform_.rnd_unit;
    state.rnd_armed = perform_.rnd_armed;
    state.energy = perform_.energy;
    state.transpose = transpose_;
}

// At once (D3): the next step plays from the restored pattern, and the sound is heard in this
// block. Like an undo, not a pattern change: the scheduler's timing is rebuilt (lengths, speeds
// and swing may differ) but its PRE/NEI chain is not reset. The machines are not switched: a
// lock taken before a machine switch restores the parameters only (docs/MANUAL.md).
void Engine::apply_live(const LiveState &state) {
    __builtin_memcpy(&live(), &state.pattern, sizeof state.pattern);
    // Each lane back on the part it played in that state, as a NOW launch: from where it counted.
    // A lane that changes part drops what waited for the old one (land_launch).
    for (int t = 0; t < kTracks; t++) {
        const uint8_t source = lane_source_valid(state.lanes[t]) ? state.lanes[t] : kLaneOwn;
        const uint8_t now = lane_borrowed(project_, t) ? project_.settings.lane_source[t] : kLaneOwn;
        if (source != now) land_launch(t, source, false, tick_);
    }
    deferred_count_ = 0;                 // ratchet hits of the steps just replaced
    span_clear();   // and the rolls of spanning ratchets
    for (int t = 0; t < kTracks; t++) {
        __builtin_memcpy(params_[t].v, state.params[t], kKitParams);
        const uint64_t locked = locked_[t];
        for (int p = 0; p < kTrackParams; p++) {
            // A p-lock on the step playing now still wins until the next step, as for a knob.
            if ((locked >> p & 1u) == 0) effective_[t].v[p] = params_[t].v[p];
        }
        mix_[t].level = state.level[t];
    }
    __builtin_memcpy(project_.settings.sends, state.sends, sizeof state.sends);
    __builtin_memcpy(project_.settings.master, state.master, sizeof state.master);
    apply_mixer_bytes();
    apply_mutes(state.mutes);
    for (int m = 0; m < kMacros; m++) macro_position_[m] = state.macros[m];
    morph_ride_stop();   // a LOCK jump is a hand on the morph
    morph_ = state.morph;
    rel_all_ = state.rel_all;
    len_all_ = state.len_all;
    perform_.rnd_unit = state.rnd_unit;
    perform_.rnd_armed = state.rnd_armed;
    perform_.energy = energy_turn(state.energy, 0);
    transpose_ = transpose_turn(state.transpose, 0);
    perform_dirty_ = true;
    reconfigure();
}

void Engine::lock_command(uint8_t action) {
    const int index = live_index();
    if (lock_memory_ == nullptr) {
        status_.bump_refused();
        return;
    }
    if (action == 0) {
        capture_live(locks_.slot(index));
        locks_.stored(index);
        lock_changed_ = false;
        status_.bump_lock_event(kLockStored);
        return;
    }
    const LockTap tap = locks_.tap(index);
    if (tap == LockTap::jumped) {
        capture_live(locks_.back());
        apply_live(locks_.slot(index));
        lock_changed_ = false;
    } else if (tap == LockTap::swapped) {
        apply_live(locks_.back());
        lock_changed_ = true;            // checked again within kLockCheckBlocks
    }
    lock_check_countdown_ = 0;
    status_.bump_lock_event(uint8_t(tap));
}

void Engine::publish_lock_state() {
    const int index = live_index();
    if (!locks_.has(index)) {
        lock_changed_ = false;
        status_.lock_state.store(0, std::memory_order_relaxed);
        return;
    }
    if (--lock_check_countdown_ <= 0) {
        lock_check_countdown_ = kLockCheckBlocks;
        LiveState &scratch = lock_memory_[LockStore::kStates];
        capture_live(scratch);
        lock_changed_ = !live_state_same(scratch, locks_.slot(index));
    }
    status_.lock_state.store(uint8_t(kLockHas | (lock_changed_ ? kLockChanged : 0u) |
                                     (locks_.jumped(index) ? kLockSwapReady : 0u)),
                             std::memory_order_relaxed);
}

}  // namespace strata
