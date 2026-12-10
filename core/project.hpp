// A project: 8 banks of 16 patterns, the kit, the chains, and the files they live in.
//
// docs/SPEC.md, "Data model and storage". A project is one folder on the card and loads fully
// into RAM when it is opened:
//
//     PROJECT.BIN   tempo, root, scale, chains, mute states, the sample budget
//     KIT.BIN       per track: machine, 16 parameters, mixer level, sample path
//     BANK_A.BIN .. BANK_H.BIN   16 patterns each
//
// Three files rather than one because saving writes only what changed: a bank is about 130 KiB,
// which stalls the UI for tens of milliseconds and the audio for none, where one 1 MiB file
// would rewrite 127 untouched patterns every time a step is toggled.
//
// ## This is the live data, not a copy of it
//
// The sequencer plays a pattern *inside* this structure -- `live()` -- rather than a copy of it.
// So an edit lands in the pattern that will be saved, a pattern change is an index change with
// no 8 KiB copy in the audio path, and saving a bank reads exactly the memory the audio side
// plays from. The cost is that an undo history belongs to one pattern: `core/undo.hpp`'s
// `clear()` has to be called on a pattern change, which its own header already says.
//
// ## Why the kit is bytes here and not dsp/'s structs
//
// `core/` does not depend on `dsp/` (core/pattern.hpp says why), so this file cannot name
// `TrackParams`. The kit is therefore declared as what it is on disk -- 16 parameter bytes per
// track -- and `app/` copies between the two, with a static_assert there that the counts still
// agree. A format that followed a struct in another layer would change meaning the day that
// struct did.
//
// ## Where this runs
//
// Writing is a main-context operation over a caller-owned buffer, like everything in
// core/serialize.hpp, and never modifies the project. Reading fills a Project the caller owns.
// Nothing here allocates, and nothing here touches a file: `app/` is where this meets
// `enaga::files`.
#pragma once

#include "arp.hpp"         // KitArp, the arp's kit settings
#include "midiout.hpp"     // kMidiOutOff and kMidiChannels: ProjectSettings::midi_out's domain
#include "modslot.hpp"     // KitModSlot
#include "pattern.hpp"
#include "perflane.hpp"     // PerfLane, the timed moves (section 11)
#include "serialize.hpp"

#include <cstdint>

namespace strata {

// --- sizes ----------------------------------------------------------------

constexpr int kBanks = 8;                    // A..H
constexpr int kPatternsPerBank = 16;
constexpr int kProjectPatterns = kBanks * kPatternsPerBank;   // 128

// Parameters per track, mirroring dsp/track.hpp's kTrackParams without depending on it. app/
// asserts that the three agree: 16 SOUND parameters (the machine's and the insert chain's) and
// then the 4 bytes of the track's LFO (dsp/lfo.hpp). The split matters to the files: KIT.BIN and
// PERFORM.BIN carried 16 a track before the LFO existed, so the four LFO bytes travel in sections
// of their own that an older file simply does not have. The arpeggiator's four (core/arp.hpp)
// follow the LFO's in the same way, and in a section of their own again, and so do the four of
// the VA machines' ASR page (attack, sustain, release, filter sustain; dsp/va.cpp) and the four
// of their OSC page (wave, OSC 2, sub, drive).
//
// The WAVE machines' SCN page (scan mode, speed, end, curve; dsp/va.cpp) comes after a HOLE of
// eight ids, 32-39, that no track parameter uses: a step's lock ids 32-36 were already the extra
// notes of a chord (core/stepnotes.hpp) when SCN came, and a parameter's index is its lock id
// everywhere. So kKitParams counts the hole, and `kit_param_real` says which indices are real.
constexpr int kKitSoundParams = 16;
constexpr int kKitLfoParams = 4;
constexpr int kKitLfoEnd = kKitSoundParams + kKitLfoParams;
constexpr int kKitArpParams = 4;
constexpr int kKitArpEnd = kKitLfoEnd + kKitArpParams;
constexpr int kKitAsrParams = 4;
constexpr int kKitAsrEnd = kKitArpEnd + kKitAsrParams;
constexpr int kKitOscParams = 4;
constexpr int kKitOscEnd = kKitAsrEnd + kKitOscParams;
constexpr int kKitScnFirst = 40;
constexpr int kKitScnParams = 4;
constexpr int kKitScnEnd = kKitScnFirst + kKitScnParams;
// MIX after SCN: WID CHO SLP DCK, the mix settings as parameters (dsp/track.hpp says why). Their
// bytes mirror KitTrack's width, chorus, slap and duck, which KIT.BIN stores as ever, so a kit
// file holds no MIX section of its own: kit_mix_to_params fills these four from the fields.
constexpr int kKitMixFirst = kKitScnEnd;
constexpr int kKitMixParams = 4;
constexpr int kKitParams = kKitMixFirst + kKitMixParams;
static_assert(kKitOscEnd == 32 && kKitScnFirst > kKitOscEnd, "the hole sits between OSC and SCN");

// Whether `index` is a parameter at all: false in the hole and out of range.
constexpr bool kit_param_real(int index) {
    return (index >= 0 && index < kKitOscEnd) || (index >= kKitScnFirst && index < kKitParams);
}
// How many are: every index but the hole's.
constexpr int kKitRealParams = kKitOscEnd + kKitScnParams + kKitMixParams;
// A real index counted without the hole, 0 .. kKitRealParams - 1, for a list of them.
constexpr int kit_real_index(int index) { return index < kKitScnFirst ? index : index - (kKitScnFirst - kKitOscEnd); }

// SCN's MOD byte is a number like the LFO's WAV (format decision C): the scan mode, 0 OFF.
constexpr int kKitScanModeIndex = kKitScnFirst + 0;
// MIX's DCK byte is the duck depth in percent, 0-100, as KitTrack::duck is, so the two are one
// number and a mixer turn and a parameter turn agree to the step.
constexpr int kKitMixDuckIndex = kKitMixFirst + 3;
constexpr int kKitScanModes = 10;                            // static_asserted in dsp/va.hpp
constexpr uint8_t kKitScanModeMax = uint8_t(kKitScanModes - 1);
// What a kit from before SCN loads as, and what a fresh track holds: no scan, SPD at 1 Hz, END
// on the last frame, CRV straight.
constexpr uint8_t kKitScnDefault[kKitScnParams] = {0, 28, 127, 64};

// --- the LFO's WAV and DST bytes: numbers, not bands (format decision C, 2026-11-26) ----------
//
// WAV is the shape's number, 0-5 (dsp/lfo.hpp's LfoWave), and DST is 0 for OFF or 1-16 for a
// sound parameter. Until this they were bands of 0-127 (six and seventeen), so a seventh shape or
// a destination past the sound page would have moved every band edge and re-read every stored
// byte as something else. A file written before this marks no layout and is converted once on
// read (`kit_lfo_from_band`): in the kit, the scenes, the macros and the steps' locks.
constexpr int kKitLfoWaveIndex = kKitSoundParams + 0;
constexpr int kKitLfoDestIndex = kKitSoundParams + 3;
constexpr int kKitLfoWaves = 6;                              // static_asserted in dsp/lfo.hpp
constexpr uint8_t kKitLfoWaveMax = uint8_t(kKitLfoWaves - 1);
constexpr uint8_t kKitLfoDestMax = uint8_t(kKitSoundParams);  // OFF, then the 16
// The marker byte the layout sections hold: 1 = WAV and DST are numbers.
constexpr uint8_t kLfoLayoutNumbers = 1;

// The highest value a parameter byte may hold when the machine is not known (a scene, a lock, a
// random range): 127 for all but the LFO's WAV and DST and MIX's DCK (percent; kDuckDepthMax,
// static_asserted beside it). Slot 40 is a number, 0-9, on the WAVE pair alone (SCN's MOD); on
// KICK it is TAP, a level, so the limit there needs the machine (kit_param_max(machine, index),
// below the machine predicates). The WAVE voice reads a MOD past its last mode as the last
// (va_scan_mode).
constexpr uint8_t kit_param_max(int index) {
    return index == kKitLfoWaveIndex    ? kKitLfoWaveMax
           : index == kKitLfoDestIndex  ? kKitLfoDestMax
           : index == kKitMixDuckIndex  ? uint8_t(100)
                                        : uint8_t(127);
}

// A byte of the old band layout as the number it meant: WAV in six bands, DST in seventeen; any
// other parameter unchanged. Integer multiply-shift, as dsp/lfo.hpp decoded the bands.
constexpr uint8_t kit_lfo_from_band(int index, uint8_t byte) {
    const int b = byte > 127 ? 127 : int(byte);
    return index == kKitLfoWaveIndex   ? uint8_t((b * kKitLfoWaves) >> 7)
           : index == kKitLfoDestIndex ? uint8_t((b * (kKitSoundParams + 1)) >> 7)
                                       : byte;
}

// What a kit from before the OSC page loads as: a saw, OSC 2 off, the sub at 102 (the 0.4 it was
// fixed at) and no drive -- the old voice without its fixed synced-pulse bite, which the OSC
// page's SYN zone now does properly (dsp/va.cpp).
constexpr uint8_t kKitOscLegacy[kKitOscParams] = {0, 0, 102, 0};

// How many machines a track can host, mirroring dsp/'s machine list the same way and for the
// same reason as kKitParams: docs/SPEC.md, "Machines (v1)" -- KICK, SNARE, HAT, PERC, SAMPLE,
// GRAIN, VA MONO and VA POLY -- plus MID, which plays nothing here and sends MIDI (dsp/extmidi.hpp),
// and the wavetable pair WAVE MONO and WAVE POLY (dsp/va.hpp, dsp/wavetable.hpp), and FM4
// (dsp/fmpoly.hpp). The file format needs the domain of KitTrack::machine, because a
// kit naming machine 12 has to become something this build can host rather than an index into
// app/'s machine pool. app/ asserts that the two agree.
constexpr int kMachines = 12;

// Which machine a track hosts, as the number KIT.BIN stores.
//
// **These ids are PERMANENT.** They are on disk the moment a kit is saved, so renumbering them
// would make every existing project play the wrong machines -- the same rule core/scale.hpp
// states for its scale ids, and for the same reason. New machines go on the END.
//
// The order is docs/SPEC.md's "Machines (v1)" list, read left to right, so a reader comparing
// the two sees the same sequence. A kit naming an id this build does not have plays NOTHING
// rather than being reinterpreted as an index into app/'s pool: a silent track is recoverable
// and a wrong pointer is not.
enum class MachineId : uint8_t {
    kick = 0,
    snare,
    hat,
    perc,
    sample,
    grain,
    va_mono,
    va_poly,
    midi,        // MID: no audio; the track's notes and eight CCs go to MIDI OUT
    wave_mono,   // WMN: the VA MONO voice with a wavetable oscillator (dsp/va.hpp)
    wave_poly,   // WPL: and the VA POLY machine with it, sharing the POLY voice budget
    fm,          // FM4: four-operator FM, six voices, in the POLY voice budget too (dsp/fmpoly.hpp)
    count
};
static_assert(int(MachineId::count) == kMachines,
              "kMachines is the domain KIT.BIN stores: it has to match the id list exactly");

// The three-letter name for the screen, or "---" for an id this build does not have.
const char *machine_name(uint8_t id);

// Does this track read a step's note as a PITCH IN THE KEY, so the sequencer should fold the
// note into the scale before it arrives?
//
// docs/SPEC.md: "melodic tracks fold notes into the scale". That sentence needs a notion of
// which tracks are melodic, and this is it:
//
//   - The two VAs and GRAIN always fold. They read `note` as a pitch, and a part written on
//     them is a melody.
//   - SAMPLE folds only when it is UNSLICED (SLC = 1), where the note transposes the whole
//     window and the track plays like an instrument. With SLC > 1 the note picks the SLICE, and
//     folding it would play a different slice -- not a musical operation at all -- so a sliced
//     sample never folds. Roland's decision, 2026-11-22.
//   - MID never folds. The note goes to someone else's instrument, which may be a drum machine
//     mapping notes to sounds, so it leaves exactly as written -- a chord step still sends its
//     chord, which `chord_expand` folds as it builds it.
//   - The DRUM machines read `note` as a pitch too (dsp/kick.cpp tunes the body from it), but
//     folding it would RETUNE them: a kick written at D on a C minor track would move, and
//     nobody writing a drum part is thinking in degrees.
//
// `slices` is the Sampler's slice count as its last `prepare` derived it (locks and scenes
// included); it is read only for SAMPLE. Here rather than in the engine because it is a property
// of the machine, and core/ is where `MachineId` lives. An id this build does not have does not
// fold -- it plays nothing anyway.
constexpr bool machine_folds_note(uint8_t id, int slices) {
    return id == uint8_t(MachineId::va_mono) || id == uint8_t(MachineId::va_poly) ||
           id == uint8_t(MachineId::wave_mono) || id == uint8_t(MachineId::wave_poly) ||
           id == uint8_t(MachineId::fm) ||
           id == uint8_t(MachineId::grain) || (id == uint8_t(MachineId::sample) && slices <= 1);
}

// What picking a new file in the sample browser sets on a SAMPLE track, so the file plays WHOLE
// from its first frame: STA 0, LEN 127, SLC one slice and DEC 127 (hold, the end of the sample
// ends the note). Without it the track kept whatever the knobs held -- the factory LOOP track's
// eight slices, or 64s from another machine, which is STA half way in and nine slices -- so a new
// file started at what sounded like a random point and DEC cut it short. Roland, 2026-11-23.
// PIT, ATK, PLY and LVL are left alone: they are how the track plays, not where in the file.
// Only a pick does this; a project or kit load keeps the values it saved. Slot numbers are
// dsp/sample.cpp's (SRC 0-3, AMP 8-11), which core/ cannot include.
struct ParamReset {
    uint8_t slot;
    uint8_t value;
};
inline constexpr ParamReset kSamplePickResets[] = {
    {1, 0},      // STA: the first frame
    {2, 127},    // LEN: all of it
    {3, 0},      // SLC: one slice, so the trig note pitches instead of picking a slice
    {9, 127},    // DEC: hold
};
inline constexpr int kSamplePickResetCount =
    int(sizeof kSamplePickResets / sizeof kSamplePickResets[0]);

// Does this machine read the ASR page (ATK SUS REL FSU)? The VAs, the WAVE pair, which share the
// VA voice, FM4, which reads it with its own fourth knob (FSU is its index sustain), GRAIN (ATK
// SUS REL) and SAMPLE, which reads SUS and REL only: its attack has always been on AMP, so the
// page's ATK and fourth knob are not its own (dsp/sample.cpp). Everything that shows or saves
// the page asks here, so a machine that starts reading it is one line.
constexpr bool machine_reads_asr(uint8_t id) {
    return id == uint8_t(MachineId::va_mono) || id == uint8_t(MachineId::va_poly) ||
           id == uint8_t(MachineId::wave_mono) || id == uint8_t(MachineId::wave_poly) ||
           id == uint8_t(MachineId::fm) || id == uint8_t(MachineId::grain) ||
           id == uint8_t(MachineId::sample);
}

// GRAIN: the granular player, whose ASR and OSC pages mean something of their own.
constexpr bool machine_is_grain(uint8_t id) { return id == uint8_t(MachineId::grain); }
// And the OSC page: the synths and GRAIN (SCN PSP), not SAMPLE.
constexpr bool machine_reads_osc(uint8_t id) {
    return machine_reads_asr(id) && id != uint8_t(MachineId::sample);
}
// KICK reads the ASR page's four slots as a page of its own, PNCH (KNK KND TCK DRP, dsp/kick.hpp):
// not an envelope, so it is not in machine_reads_asr, which everything about held notes asks.
constexpr bool machine_is_kick(uint8_t id) { return id == uint8_t(MachineId::kick); }
// SNARE and HAT read the ASR page's slots as a page of their own too (2026-11-29): SNARE's CLAP
// (BRS HUM VBR: bursts, unevenness, velocity to brightness, dsp/snare.hpp) and HAT's CYM (TLV TDC
// THP: a high-passed tail band with its own decay, dsp/hat.hpp), with OPN on HAT's fourth slot
// (the open hit's decay, 2026-11-30). 0 is the machine as it always was.
constexpr bool machine_is_snare(uint8_t id) { return id == uint8_t(MachineId::snare); }
constexpr bool machine_is_hat(uint8_t id) { return id == uint8_t(MachineId::hat); }
// PERC reads them as NOIS (2026-11-30): NSE NDC NCL, a noise layer beside the FM pair
// (dsp/perc.hpp). 0 is the machine as it always was, and a kit from before the page opens with
// the three at 0 (kit_read, kKitDrumPagesPerc).
constexpr bool machine_is_perc(uint8_t id) { return id == uint8_t(MachineId::perc); }
constexpr bool machine_has_drum_page(uint8_t id) {
    return machine_is_snare(id) || machine_is_hat(id) || machine_is_perc(id);
}
// Does this machine have the page at all, as an envelope or as a drum's own (KICK's PNCH,
// SNARE's CLAP, HAT's CYM)? What shows, names, saves and presets the page's bytes asks here.
constexpr bool machine_has_asr_page(uint8_t id) {
    return machine_reads_asr(id) || machine_is_kick(id) || machine_has_drum_page(id);
}
// And the OSC page: the synths and GRAIN, and KICK's CUT (CHK, dsp/kick.hpp) on its first slot.
constexpr bool machine_has_osc_page(uint8_t id) {
    return (machine_reads_asr(id) && id != uint8_t(MachineId::sample)) || machine_is_kick(id);
}
// SAMPLE's ASR page is SUS and REL alone: ATK is AMP's, and there is no fourth. SNARE's fourth
// is BND (2026-12-09); PERC's is free.
constexpr bool machine_reads_asr_slot(uint8_t id, int slot) {
    return machine_is_kick(id) || machine_is_hat(id) || machine_is_snare(id) ||
           (machine_has_drum_page(id) && slot < 3) ||
           (machine_reads_asr(id) && (id != uint8_t(MachineId::sample) || slot == 1 || slot == 2));
}

// The WAVE pair: the VA voice with a wavetable where its oscillators were.
constexpr bool machine_is_wave(uint8_t id) {
    return id == uint8_t(MachineId::wave_mono) || id == uint8_t(MachineId::wave_poly);
}
// The SCN page (the wavetable scan) is the WAVE pair's alone.
constexpr bool machine_reads_scn(uint8_t id) { return machine_is_wave(id); }
// The VA pair's ANLG page, in the SCN slots: DRF, the oscillators' drift and (VA POLY) the
// voices' cutoff spread, on slot 40 (dsp/va.cpp); the other three are free.
constexpr bool machine_reads_drift(uint8_t id) {
    return id == uint8_t(MachineId::va_mono) || id == uint8_t(MachineId::va_poly);
}
// HAT's AIR page, in the SCN slots: AIR, where NOI's noise joins the band-pass, on slot 40
// (dsp/hat.cpp); the other three are free.
constexpr bool machine_reads_air(uint8_t id) { return id == uint8_t(MachineId::hat); }
// Does this machine have the page at all, as the scan, as KICK's TAPS (dsp/kick.hpp), as the
// VAs' ANLG or HAT's AIR? What shows, names, saves and presets the page's bytes asks here.
// FM4's is OPS: WAV, the modulator pair's wave, and ACC (dsp/fm.hpp).
constexpr bool machine_has_scn_page(uint8_t id) {
    return machine_reads_scn(id) || machine_is_kick(id) || id == uint8_t(MachineId::fm) ||
           machine_reads_drift(id) || machine_reads_air(id);
}
// FM4's WAV is a number like SCN's MOD, in the same slot: SIN SIN2 HALF DBL.
constexpr int kKitFmWaves = 4;                               // static_asserted in dsp/fm.hpp
constexpr uint8_t kKitFmWaveMax = uint8_t(kKitFmWaves - 1);

// The highest value a parameter byte may hold on this machine: kit_param_max(index), and SCN's
// MOD stops at its last mode on the machines that scan, as FM4's WAV does at its last wave. Knobs, the kit's reader and a loaded
// sound clamp to it, so a knob does not wind past the last mode. KICK's TAP shares the slot and
// is a level, 0-127: until 2026-11-30 every machine stopped at 9 there, which held TAP at 7%.
constexpr uint8_t kit_param_max(uint8_t machine, int index) {
    return index != kKitScanModeIndex            ? kit_param_max(index)
           : machine_reads_scn(machine)          ? kKitScanModeMax
           : machine == uint8_t(MachineId::fm)   ? kKitFmWaveMax
                                                 : kit_param_max(index);
}

// FM4: four sine operators in one of eight algorithms (dsp/fm.hpp).
constexpr bool machine_is_fm(uint8_t id) { return id == uint8_t(MachineId::fm); }

// The POLY machines, which share the 12-voice budget and read WID (KitTrack::width).
constexpr bool machine_is_poly(uint8_t id) {
    return id == uint8_t(MachineId::va_poly) || id == uint8_t(MachineId::wave_poly) ||
           id == uint8_t(MachineId::fm);
}

// The machines that play WID themselves, in stereo: the POLY machines' voices and GRAIN's grains
// each take a place (core/width.hpp). On every other machine WID widens the highs in the chain.
constexpr bool machine_plays_width(uint8_t id) {
    return machine_is_poly(id) || id == uint8_t(MachineId::grain);
}

// --- one filter on the synth machines (D8) --------------------------------------------------
//
// The VAs and the WAVE pair have a filter of their own (CUT RES on SRC, ENV on AMP), and they
// used to have the insert chain's whole filter on top of it: two cutoffs on one track, which
// confused on the unit. On these machines the insert filter shrinks to ONE byte, TON, and the
// byte that frees takes the filter envelope's own decay, FDE. No byte is added or moved:
//
//     slot 4  FDE  filter decay. 0 is the old tie, 0.55 x DEC (and what every kit from before
//                  this loads as); 1-127 is its own time, DEC's curve, 15 ms to 2.4 s
//     slot 5  TON  one tone knob in the insert chain: 64 flat (the filter is skipped), below it
//                  a 12 dB low-pass closing from 18 kHz to 250 Hz, above it a 12 dB high-pass
//                  rising from 20 Hz to 1.5 kHz
//     slot 6  SAT  the insert chain's drive, moved here from slot 4: after the voice's filter,
//                  0 off (and what every kit from before 2026-12-06 holds, since this slot was
//                  zeroed). The OSC page's DRV is the voice's own, before its filter.
//     slot 7  ACC  VA MONO and WAVE MONO: the accent sweep (dsp/va.cpp), 0 off. Unused on the
//                  POLY pair.
//
// FM4 has no filter of its own, so it keeps the insert filter.
constexpr bool machine_has_voice_filter(uint8_t id) {
    return id == uint8_t(MachineId::va_mono) || id == uint8_t(MachineId::va_poly) ||
           id == uint8_t(MachineId::wave_mono) || id == uint8_t(MachineId::wave_poly);
}
constexpr int kSlotFdec = 4;
constexpr int kSlotTone = 5;
constexpr int kSlotSat = 6;
constexpr int kSlotSweep = 7;
constexpr uint8_t kToneFlat = 64;
// TON's two curves, which dsp/chain.cpp maps and kit_tone_from_insert inverts. 6.1699 octaves is
// 18 kHz down to 250 Hz; 6.2288 is 20 Hz up to 1.5 kHz.
constexpr float kToneLpTopHz = 18000.0f;
constexpr float kToneLpOctaves = 6.1699f;
constexpr float kToneHpLowHz = 20.0f;
constexpr float kToneHpOctaves = 6.2288f;

// The EDIT pages of such a machine show the filter section together, so FLTR is that machine's
// filter: CUT RES ENV FDE. SRC keeps the voice (TUN MOD, or TBL POS) and TON; AMP keeps DEC GLD
// LVL (or DEC MOT LVL). Only the order on screen changes -- the bytes, the locks, the macros and
// the files keep their slots -- so this map is the whole of it. Every other machine, and every
// page from LFO on, is page x 4 + knob.
constexpr int edit_slot(uint8_t machine, int page, int knob) {
    constexpr int8_t kVoiceFilter[3][4] = {{0, 1, 5, 6}, {2, 3, 9, 4}, {8, 7, 10, 11}};
    // GRAIN's AMP shows DEC first, as every other machine does (Roland, 2026-11-26): knob A turns
    // slot 10, B and C PIT and SHP. Only where the knobs are; the bytes stay where KIT.BIN has them.
    constexpr int8_t kGrainAmp[4] = {10, 8, 9, 11};
    if (machine_is_grain(machine) && page == 2 && knob >= 0 && knob <= 3) return kGrainAmp[knob];
    if (!machine_has_voice_filter(machine) || page < 0 || page > 2 || knob < 0 || knob > 3) {
        return page * 4 + knob;
    }
    return kVoiceFilter[page][knob];
}

// The page a slot shows on: edit_slot's inverse.
constexpr int edit_page_of(uint8_t machine, int slot) {
    for (int page = 0; page < 3; page++) {
        for (int knob = 0; knob < 4; knob++) {
            if (edit_slot(machine, page, knob) == slot) return page;
        }
    }
    return slot / 4;
}

// What an older kit's insert filter becomes on such a machine: the nearest TON, from its CUT
// (slot 5) and MOD (slot 7) bytes as dsp/chain.cpp mapped them (20 Hz to 18 kHz; OFF LP12 LP24
// BP12 BP24 HP12 HP24 in seven equal zones). OFF is flat; a low-pass, and a band-pass, whose top
// cut is the part you hear most, become TON's low-pass at the same cutoff; a high-pass becomes
// its high-pass. RES and DRV have no TON equivalent and are dropped. Pure arithmetic: core/ has
// no libm, and both curves are linear in octaves.
constexpr uint8_t kit_tone_from_insert(uint8_t cut, uint8_t mod) {
    const int zone = (int(mod) * 7) / 128;
    if (zone == 0) return kToneFlat;
    const float octaves = 9.8138f * float(cut > 127 ? 127 : cut) * (1.0f / 127.0f);  // over 20 Hz
    if (zone >= 5) {
        const int v = int(64.0f + 63.0f * octaves * (1.0f / kToneHpOctaves) + 0.5f);
        return uint8_t(v > 127 ? 127 : (v < 65 && cut > 0 ? 65 : v));
    }
    const float below = 9.8138f - octaves;             // octaves under 18 kHz
    const int v = int(64.0f - 64.0f * below * (1.0f / kToneLpOctaves) + 0.5f);
    return uint8_t(v < 0 ? 0 : (v > 63 && cut < 127 ? 63 : v));
}

// An older kit track's slots 4-7 rewritten for one filter: FDE tied, TON from the insert filter.
inline void kit_track_to_voice_filter(uint8_t *params) {
    const uint8_t tone = kit_tone_from_insert(params[5], params[7]);
    params[kSlotFdec] = 0;
    params[kSlotTone] = tone;
    params[6] = 0;
    params[7] = 0;
}

// A sample path, including its terminator. Enaga's paths are absolute and UTF-8
// ("/SAMPLES/Kick 01.wav"), and long names are supported, so this has to hold a real one rather
// than an 8.3 name.
constexpr int kSamplePathBytes = 112;

// docs/SPEC.md: "Chains: up to 64 entries per project, each a pattern plus a repeat count."
constexpr int kChainEntries = 64;
// The most passes one entry repeats for from the CHAIN page (the file allows up to 255). Kept at
// 16 by Roland's decision on 2026-11-22: a longer section is two entries of the same pattern.
constexpr int kChainRepeatsMax = 16;

// --- the kit --------------------------------------------------------------

// The sidechain duck's settings (dsp/chain.hpp's Duck), as bytes the kit stores. The factory
// values are the ones the duck was fixed at before it became editable (v0.1.0): every track but
// track 1 ducks 35% under track 1's trigs, 3 ms in, 40 ms held, 120 ms out. A KIT.BIN written
// before the duck section existed reads back as exactly these.
//
// Depth is a percentage so that the default is exactly 0.35 and the screen shows what the file
// holds. The times are in steps the encoder can walk: 1 ms for the attack, 5 ms for hold and
// release. The source track's own depth is kept but ignored -- a track never ducks under itself --
// so moving the source and moving it back loses nothing.
constexpr uint8_t kDuckDepthMax = 100;           // percent
constexpr uint8_t kDuckDepthDefault = 35;
constexpr uint8_t kDuckAttackMin = 1;            // ms; dsp/chain.cpp clamps at 0.5 ms anyway
constexpr uint8_t kDuckAttackMax = 50;
constexpr uint8_t kDuckAttackDefault = 3;
constexpr uint8_t kDuckHoldMax = 100;            // x 5 ms: 0-500 ms
constexpr uint8_t kDuckHoldDefault = 8;          // 40 ms
constexpr uint8_t kDuckReleaseMin = 2;           // x 5 ms: 10 ms-1 s
constexpr uint8_t kDuckReleaseMax = 200;
constexpr uint8_t kDuckReleaseDefault = 24;      // 120 ms
constexpr int kDuckTimeStepMs = 5;

// The duck's settings that are one per kit rather than one per track.
struct KitDuck {
    uint8_t source = 0;                          // the track whose trigs fire it, 0-7
    uint8_t attack_ms = kDuckAttackDefault;
    uint8_t hold = kDuckHoldDefault;             // x kDuckTimeStepMs
    uint8_t release = kDuckReleaseDefault;       // x kDuckTimeStepMs
};

// --- zones ----------------------------------------------------------------
//
// A SAMPLE track can hold up to 16 files, its zones, and a trig's note picks which one plays:
// C4 zone 1, C#4 zone 2, the note map SLC 2-16 uses (docs/DESIGN_NOTES.md, "Zones"). A track
// with no zones plays its `sample` path as it always has. With zones, zone 1's path IS the
// track's `sample` (core/zones.hpp keeps the two the same, and KIT.BIN writes zone 1 into the
// track section), so a build without zones plays the first one.
//
// Every field's numbers are what KIT.BIN's section 19 stores, so PERMANENT. START and END are
// frames of the file as loaded (48 kHz), END 0 meaning "to the end". LVL and TUN are signed
// whole dB and semitones; GAIN is the gain a NORM found, in half dB, on top of LVL; FLAGS bit 0
// says the file was collected into the project folder (the samples step,
// docs/DESIGN_NOTES.md).
constexpr int kZonesMax = 16;
constexpr int8_t kZoneLevelMin = -24;            // dB
constexpr int8_t kZoneLevelMax = 6;
constexpr int8_t kZoneTuneMin = -24;             // semitones
constexpr int8_t kZoneTuneMax = 24;
constexpr uint8_t kZoneGainMax = 96;             // x 0.5 dB: up to +48 dB
constexpr uint8_t kZoneChokeGroups = 4;          // CHK 1-4, 0 none
constexpr uint8_t kZoneFlagLocal = 0x01;         // the file sits in the project's SAMPLES folder
constexpr uint8_t kZoneFlagsKnown = kZoneFlagLocal;

// MODE, with BAR's bar count folded in so that it is one byte.
constexpr uint8_t kZoneModeOne = 0;      // START to END once
constexpr uint8_t kZoneModeLoop = 1;     // START..END repeated while the note is held
constexpr uint8_t kZoneModeBar1 = 2;     // repeated, repitched to last 1 bar at the tempo
constexpr uint8_t kZoneModeBar2 = 3;
constexpr uint8_t kZoneModeBar4 = 4;
constexpr uint8_t kZoneModeBar8 = 5;
constexpr uint8_t kZoneModes = 6;

struct KitZone {
    char path[kSamplePathBytes] = {};
    uint32_t start = 0;          // frames
    uint32_t end = 0;            // frames; 0 = to the end of the file
    int8_t level = 0;            // dB, kZoneLevelMin..kZoneLevelMax
    int8_t tune = 0;             // semitones, kZoneTuneMin..kZoneTuneMax
    uint8_t mode = kZoneModeOne;
    uint8_t choke = 0;           // 0 none, 1-kZoneChokeGroups
    uint8_t gain = 0;            // x 0.5 dB, 0..kZoneGainMax
    uint8_t flags = 0;           // kZoneFlag*
};

// Clamped into their domains, as KIT.BIN reads them: a damaged byte is an odd zone, never an
// out-of-range read further down.
constexpr int8_t zone_level_sanitized(int8_t db) {
    return db < kZoneLevelMin ? kZoneLevelMin : db > kZoneLevelMax ? kZoneLevelMax : db;
}
constexpr int8_t zone_tune_sanitized(int8_t semis) {
    return semis < kZoneTuneMin ? kZoneTuneMin : semis > kZoneTuneMax ? kZoneTuneMax : semis;
}
constexpr uint8_t zone_mode_sanitized(uint8_t mode) {
    return mode < kZoneModes ? mode : kZoneModeOne;
}
constexpr uint8_t zone_choke_sanitized(uint8_t group) {
    return group <= kZoneChokeGroups ? group : uint8_t(0);
}
constexpr uint8_t zone_gain_sanitized(uint8_t gain) {
    return gain <= kZoneGainMax ? gain : kZoneGainMax;
}
constexpr uint8_t zone_flags_sanitized(uint8_t flags) {
    return uint8_t(flags & kZoneFlagsKnown);
}

// SLC MAN's points (KitTrack::slice_man): up to 15, so 16 slices, the note map SLC has always
// had (C4 slice 1). `file_frames` is the length of the file they were placed on: a file that
// loads at another length (replaced on the card) drops them. count 0 is no MAN.
constexpr int kSliceManMax = 15;
struct KitSliceMan {
    uint8_t count = 0;
    uint32_t file_frames = 0;
    uint32_t at[kSliceManMax] = {};
};

// One track's sound, as the project stores it.
struct KitTrack {
    uint8_t params[kKitParams] = {};
    uint8_t machine = 0;                        // which machine the track hosts
    // The audio path reads the fields from here to `lfo_slow` every block or every note (the
    // drum bus, run_lfos, publish_heard, prepare_chain, fire): together beside `params` they
    // take a track's first line or two of the cache, where spread over the track they took two
    // or three (tests/test_project.cpp pins it). KIT.BIN is written and read field by field, so
    // their order here is not the file's.
    // LFO TRIG (dsp/lfo.hpp): when the track's LFO starts a cycle -- kLfoTrigFree, Retrig or
    // OneShot. A kit setting on the LFO page (push RAT), not a parameter: there is no 33rd byte
    // for a lock to name, and the 32 a track has are all spoken for.
    uint8_t lfo_trig = 0;
    // The two mod slots (core/modslot.hpp): a source, a destination and a depth each, learnt on
    // the LFO page. Kit settings for the same reason as TRIG; KIT.BIN's optional section 10.
    KitModSlot mod[kModSlots];
    // CHOKE (S4): 0 none, or a group 1-kChokeGroups. A note on this track cuts every other
    // track of the same group with a 64-frame fade (Engine::choke_group). A kit setting, not a
    // parameter, for TRIG's reason; KIT.BIN's optional section 11.
    uint8_t choke = 0;
    // The arp's kit settings (core/arp.hpp): VAR, RHYTHM, ACCENT and RATCHET, pushed round on the
    // ARP page or set by an ARPS preset. Not parameters, for TRIG's reason; KIT.BIN's optional
    // section 12.
    KitArp arp;
    // SLAP, the track's own short echo (dsp/chain.hpp, 2026-11-29): separate from send A, so a
    // rim's 1/16 and a dub chord's dotted 1/8 can differ. Four kit settings on MIXER's SLAP page
    // (the selected track); the level is also EDIT's MIX page SLP, parameter 46, and the other
    // three are kit settings for TRIG's reason. KIT.BIN's optional section 17.
    //   slap         level 0-127: 0 off (the stage is skipped), 127 the echo as loud as the track
    //   slap_time    which division (kSlapDivisions): 1/32 ... 1/4
    //   slap_feedback 0-127: one echo at 0, up to 0.9 a pass at 127
    //   slap_tone    0-127: the band-pass every echo goes through, 200 Hz ... 6 kHz
    uint8_t slap = 0;
    uint8_t slap_time = 2;        // kSlapDefaultTime, 1/16
    uint8_t slap_feedback = 40;   // kSlapDefaultFeedback, two or three echoes
    uint8_t slap_tone = 64;       // kSlapDefaultTone, about 1.1 kHz
    // LFO SLOW (2026-11-29): how much slower the track's LFO runs than its RAT says, an index
    // into kLfoSlowFactor -- x1 (as it always ran), x4, x16 -- so a synced 8 bars becomes 32 or
    // 128 and a free 16 s cycle 64 s or 256 s: modulation over a whole arrangement. A kit setting
    // on the LFO page (push WAV), not a parameter, for TRIG's reason; KIT.BIN's optional
    // section 18.
    uint8_t lfo_slow = 0;
    float level = 1.0f;                         // the mixer fader
    char sample[kSamplePathBytes] = {};         // empty when the track plays no file
    // SLC AUTO: 1 cuts a SAMPLE track's slices at the hits found in its sample
    // (core/onsets.hpp), 0 into equal slices. Not a parameter, so no lock, scene or LFO moves
    // it: it says what kind of sample this is, like the path beside it.
    uint8_t slice_mode = 0;
    // How far this track ducks under the sidechain duck, in percent: 0 never, 100 fully. Also
    // EDIT's MIX page DCK, parameter 47, in the same percent.
    uint8_t duck = kDuckDepthDefault;
    // How much of the track goes to the chorus, send C (dsp/buses.hpp), 0-127: 0 none, 127 all,
    // post-fader as SNA and SNB are. Turned on MIXER's CHO 1-4 / 5-8 or as EDIT's MIX page CHO,
    // parameter 45 (kit_mix_to_params); KIT.BIN's optional section 14.
    uint8_t chorus = 0;
    // WID, the stereo width of a POLY track (VA POLY, WAVE POLY, FM4), 0-127, in zones:
    //   0       mono, as every track played before: the machine renders one channel
    //   1-63    the voices fanned across the stereo field, wider as it rises; a single note
    //           stays in the middle (core/width.hpp has the fan)
    //   64-127  unison: every note takes two voices, detuned apart (more as it rises) and
    //           panned hard left and right
    // Turned on MIXER's WID 1-4 / 5-8 or as EDIT's MIX page WID, parameter 44.
    // On every other (mono) machine 1-127 widens the track's highs in its insert chain, no zones
    // (dsp/chain.hpp, ChainMix::width; 2026-11-29). KIT.BIN's optional section 15.
    uint8_t width = 0;
    // The zones (above): 0 plays `sample` as a single file. Like `sample`, the main context's:
    // only Storage and the screens write them, and the audio side never reads them here.
    // KIT.BIN's optional section 19, written only by a kit that has zones.
    uint8_t zone_count = 0;
    KitZone zones[kZonesMax];
    // SLC MAN (PREP's SLICE page): the slice points placed by hand, in frames of the file, and
    // the file's length when they were placed. Like slice_mode, the audio side's: Cmd::slice_man
    // writes them there and in the sampler. KIT.BIN's optional section 20, written only by a kit
    // with a MAN track.
    KitSliceMan slice_man;
};

// MIX's four parameter bytes (WID CHO SLP DCK, kKitMixFirst) and KitTrack's fields are the same
// four numbers: the fields are what KIT.BIN, the factory and the showcases write, the bytes what
// a lock, a scene or a macro names. These keep them equal. `kit_mix_to_params` after anything
// that set the fields (a load, a default kit); `kit_mix_from_param` after a parameter turn.
constexpr uint8_t kit_mix_field(const KitTrack &track, int k) {
    return k == 0   ? (track.width <= 127 ? track.width : uint8_t(127))
           : k == 1 ? (track.chorus <= 127 ? track.chorus : uint8_t(127))
           : k == 2 ? (track.slap <= 127 ? track.slap : uint8_t(127))
                    : (track.duck <= 100 ? track.duck : uint8_t(100));
}
inline void kit_mix_to_params(KitTrack &track) {
    for (int k = 0; k < kKitMixParams; k++) track.params[kKitMixFirst + k] = kit_mix_field(track, k);
}
inline void kit_mix_from_param(KitTrack &track, int param, uint8_t value) {
    const uint8_t top = kit_param_max(param);
    const uint8_t v = value > top ? top : value;
    if (param == kKitMixFirst + 0) track.width = v;
    else if (param == kKitMixFirst + 1) track.chorus = v;
    else if (param == kKitMixFirst + 2) track.slap = v;
    else if (param == kKitMixFirst + 3) track.duck = v;
}
static_assert(kDuckDepthMax == 100, "kit_param_max and kit_mix_field hold DCK at 100 percent");

constexpr int kLfoSlows = 3;
constexpr uint32_t kLfoSlowFactor[kLfoSlows] = {1, 4, 16};
// A byte past the last is damage and reads as x1, as an absent one does.
constexpr uint8_t lfo_slow_sanitized(uint8_t v) { return v < kLfoSlows ? v : uint8_t(0); }

// SLAP's divisions, shortest first, in clock ticks (96 PPQN) and as the screen names them. The
// index is what KIT.BIN stores, so PERMANENT.
constexpr int kSlapDivisions = 8;
constexpr uint8_t kSlapTicks[kSlapDivisions] = {12, 16, 24, 32, 36, 48, 72, 96};
constexpr const char *kSlapDivisionNames[kSlapDivisions] = {"1/32", "1/16T", "1/16", "1/8T",
                                                            "1/16D", "1/8", "1/8D", "1/4"};
constexpr uint8_t kSlapMax = 127;
constexpr uint8_t kSlapDefaultTime = 2;
constexpr uint8_t kSlapDefaultFeedback = 40;
constexpr uint8_t kSlapDefaultTone = 64;
// TON's band-pass, 200 Hz at 0 to 6 kHz at 127, exponential: log2(6000 / 200) octaves.
constexpr float kSlapToneLowHz = 200.0f;
constexpr float kSlapToneOctaves = 4.9069f;
// Where a push on SLAP's A sets the level from OFF: an echo you hear.
constexpr uint8_t kSlapToggle = 48;
// A byte past its field's top is damage and reads as the top.
constexpr uint8_t slap_sanitized(uint8_t v) { return v <= kSlapMax ? v : kSlapMax; }
constexpr uint8_t slap_time_sanitized(uint8_t v) {
    return v < kSlapDivisions ? v : uint8_t(kSlapDivisions - 1);
}

// The chorus send (KitTrack::chorus): 0-127, a byte past it is damage and reads as the top.
constexpr uint8_t kChorusSendMax = 127;
// What a push on MIXER's CHO 1-4 / 5-8 sets a track's send to from OFF: half, a chorus you hear.
constexpr uint8_t kChorusSendToggle = 64;
constexpr uint8_t chorus_send_sanitized(uint8_t send) {
    return send <= kChorusSendMax ? send : kChorusSendMax;
}

// The stereo width (KitTrack::width): 0-127, past it is damage and reads as the top.
constexpr uint8_t kWidthMax = 127;
constexpr uint8_t kWidthUnison = 64;    // from here up, unison
// Where a push on MIXER's WID 1-4 / 5-8 steps a track: OFF, a wide spread, unison, OFF.
constexpr uint8_t kWidthSpreadStep = 48;
constexpr uint8_t kWidthUnisonStep = 96;
constexpr uint8_t width_sanitized(uint8_t width) { return width <= kWidthMax ? width : kWidthMax; }

// Choke groups (KitTrack::choke): 1-4, 0 none. A byte past the last group reads as none.
constexpr uint8_t kChokeGroups = 4;
constexpr uint8_t choke_group_sanitized(uint8_t group) {
    return group <= kChokeGroups ? group : uint8_t(0);
}

// LFO TRIG's values, as KIT.BIN stores them: PERMANENT. dsp/lfo.hpp's LfoTrig mirrors them and
// app/ asserts the two agree. Anything else reads as FREE.
constexpr uint8_t kLfoTrigFree = 0;
constexpr uint8_t kLfoTrigRetrig = 1;
constexpr uint8_t kLfoTrigOneShot = 2;
constexpr uint8_t kLfoTrigs = 3;

constexpr uint8_t kSliceEqual = 0;
constexpr uint8_t kSliceAuto = 1;
// SLC MAN: the points in KitTrack::slice_man. KIT.BIN's section 4 stores it as AUTO, so an older
// build cuts at the found hits, the nearest thing it can play; section 20 holds the points.
constexpr uint8_t kSliceMan = 2;

struct Kit {
    KitTrack tracks[kTracks];
    KitDuck duck;
};

// --- chains ---------------------------------------------------------------

// One entry of the chain: a pattern, played `repeats` times before the next entry.
//
// `repeats` of 0 means the entry is unused, which is also what zeroed memory means -- a chain
// of 64 zeroed entries is an empty chain rather than 64 infinite repeats of pattern A01.
//
// `mutes` is song mode's: 0 leaves the mutes as they are, 1-8 recalls that stored mute state
// (`ProjectSettings::mute_states`) as the entry starts, so a chain can hold sections -- an intro
// without the kick, a breakdown -- and not only patterns. Zeroed, it changes nothing.
struct ChainEntry {
    uint8_t bank = 0;
    uint8_t slot = 0;
    uint8_t repeats = 0;
    uint8_t mutes = 0;
};

// The highest `ChainEntry::mutes`: one per stored mute state.
constexpr uint8_t kChainMutesMax = 8;

// A chain entry's song-section fields (PROJECT.BIN section 10), beside `ChainEntry` rather than in
// it so that section 2's layout, and every reader of it, stays as it was. Every field's 0 is
// `--`, "leave it as it is", so a zeroed SectionExtra is an entry exactly as an older build
// plays it, and that is what a file without section 10 reads as. Applied as the entry starts
// (Engine::chain_entry_started), beside the mute recall; the hands take over at once and the
// next entry applies its own fields again.
//
// `cap` and `ChainEntry::mutes` never both hold: CAP is an exact mute mask stored here, and an
// entry with it keeps `mutes` at 0, so section 5 says `--` to a build that does not know CAP.
struct SectionExtra {
    uint8_t cap = 0;        // 1: `mask` is the entry's mute state (MUT CAP)
    uint8_t mask = 0;       // bit t = track t muted
    uint8_t scene = 0;      // SCN: 0 --, 1-16 that scene on morph side B
    uint8_t morph = 0;      // MRP: kSectionMorph*
    uint8_t energy = 0;     // NRG: 0 --, 1-129 = ENERGY -64 .. +64
    uint8_t transpose = 0;  // TRN: 0 --, 1-25 = TRANSPOSE -12 .. +12 (byte 7 of the record,
                            // which builds before TRN wrote 0 and ignore)
    uint16_t bpm = 0;       // BPM: 0 --, else centi-BPM, kTempoCentiMin .. kTempoCentiMax
    uint8_t kit = 0;        // KIT: 0 --, 1-8 that song kit (the project's KIT_1.BIN ..
                            // KIT_8.BIN), recalled on the boundary. In the file it follows the
                            // 64 records, at the end of section 10, so older builds read past it
};
static_assert(sizeof(SectionExtra) == 10, "64 of them sit in the Project, beside the chain");

constexpr uint8_t kSectionMorphNone = 0;
constexpr uint8_t kSectionMorphSnap = 1;   // the morph jumps to B on the boundary
constexpr uint8_t kSectionMorphRide = 2;   // it rides to B over the whole entry
constexpr uint8_t kSectionMorphBack = 3;   // it rides back to A over the whole entry
constexpr uint8_t kSectionMorphSnapA = 4;  // the morph jumps to A on the boundary
constexpr uint8_t kSectionMorphMax = kSectionMorphSnapA;
constexpr uint8_t kSectionScenesMax = 16;
// NRG's byte for ENERGY 0, and its highest (+64).
constexpr uint8_t kSectionEnergyZero = 65;
constexpr uint8_t kSectionEnergyMax = 129;
// TRN's byte for TRANSPOSE 0, and its highest (+12): the amount in the unit the FUNC menu's
// TRANSPOSE row has, scale steps or semitones, as a LOCK holds it.
constexpr uint8_t kSectionTransposeZero = 13;
constexpr uint8_t kSectionTransposeMax = 25;
// A project's own kits, which a section's KIT recalls: KIT_1.BIN .. KIT_8.BIN in its folder, in
// KIT.BIN's format (app/storage.hpp, "the kit library", has where they live).
constexpr uint8_t kSongKits = 8;

// True when the entry sets nothing beyond what an older build plays.
constexpr bool section_empty(const SectionExtra &e) {
    return e.cap == 0 && e.scene == 0 && e.morph == 0 && e.energy == 0 && e.bpm == 0 &&
           e.transpose == 0 && e.kit == 0;
}

// --- the project ----------------------------------------------------------

// The tempo's domain, in centi-BPM. Enaga's clock takes 20-300 BPM (docs/ENAGA_API.md), so a
// project cannot usefully hold anything else and a damaged byte is clamped into it. Here rather
// than in project.cpp because app/ sets the tempo from the same range: a UI that let the user
// past these would have the value quietly changed by the next load.
constexpr uint16_t kTempoCentiMin = 2000;     // 20.00 BPM
constexpr uint16_t kTempoCentiMax = 30000;    // 300.00 BPM

// How many send and master fields a file holds. Stated here rather than taken from
// dsp/buses.hpp's enums because core/ cannot include dsp/ -- dsp/buses.hpp reaches Enaga and
// CLAUDE.md says core/ never does. dsp/buses.hpp static_asserts that the two agree, so the day
// a field is added the build stops here rather than writing a short section.
constexpr int kSendFields = 26;
// What a PROJECT.BIN written before the ambient modes holds; the other nine follow the master's.
constexpr int kSendFieldsV1 = 10;
// And before the chorus (send C): the ambient modes' nine after the master's, no chorus bytes.
constexpr int kSendFieldsV2 = 19;
// And before the reverb's duck (RDK, 2026-11-28): the chorus's four were the last.
constexpr int kSendFieldsV3 = 23;
// And before the return's rumble stage (RDR RLP, 2026-11-29): RDK was the last. The two new
// bytes go at the very END of the mixer section, after PSH, with CLP and MNO after them.
constexpr int kSendFieldsV4 = 24;
constexpr int kMasterFields = 14;
// What a PROJECT.BIN written before the kill EQ holds: the DJ filter, compressor, limiter and
// level. The three EQ bands were appended after them, so a short mixer section is an older file.
constexpr int kMasterFieldsV1 = 4;
// And before PSH, the push into the limiter (2026-11-28): the kill EQ's three were the last. The
// eighth byte is written at the END of the mixer section, after the sends, so that every byte an
// older build reads stays where it was (core/project.cpp).
constexpr int kMasterFieldsV2 = 7;
// And before CLP and MNO (2026-11-29): PSH was the last.
constexpr int kMasterFieldsV3 = 8;
// And before the drum bus (DRV BOM GLU, 2026-11-29): CLP and MNO were the last.
constexpr int kMasterFieldsV4 = 10;
// And before OTT, the drum bus's low-band lift (2026-11-29): GLU was the last.
constexpr int kMasterFieldsV5 = 13;

// The delay's default division: dotted 1/8, index 5 of dsp/buses.hpp's table, as the byte an
// encoder at that position produces. Named here because `ProjectSettings` needs it as an
// initialiser and a bare 64 next to nine other numbers says nothing.
constexpr uint8_t kDefaultDelayDivision = 64;
// The LONG delay's default multiplier: X2, index 1 of dsp/buses.hpp's six, as a band's middle.
constexpr uint8_t kDefaultDelayMultiplier = 32;

// EVOLVE's saved mutation when a file has none: VELOCITY, core/mutate.hpp's Mutation::velocity.
// A number here rather than the enum because core/project.hpp does not include core/mutate.hpp;
// tests/test_project.cpp checks the two agree.
constexpr uint8_t kEvolveKindDefault = 4;
// The highest byte the kind may hold (Mutation::mix), and the highest period index.
constexpr uint8_t kEvolveKindMax = 8;
constexpr uint8_t kEvolvePeriodMax = 4;

// --- the line input ---------------------------------------------------------
//
// The audio input as a mixer strip of its own (the jam review's idea 4): whatever is plugged into
// INPUT, an outboard synth or drum machine, plays through STRATA's mix with a fader, pan, the
// three sends, a duck depth and a tone knob, and so reaches the master effects, the looper,
// REPEAT and JAM REC. A PROJECT setting, not a kit one, for MIDI OUT's reason: it is cabling,
// and recalling a kit must not cut the synth on stage. PROJECT.BIN's optional section 9.
//
// One byte per field, in this order, which reaches the file: new fields go on the END.
enum class InputField : uint8_t {
    on = 0,     // 0 off (the strip costs nothing and the input is not heard), 1 on
    level,      // the fader, 0-127; kInputLevelUnity is 0 dB
    pan,        // 0-127, 64 centre, as a track's PAN
    delay,      // send A, 0-127, post-fader
    reverb,     // send B, 0-127, post-fader
    chorus,     // send C, 0-127, post-fader
    duck,       // how far the kit's duck takes it down, 0-100 percent as a track's DCK
    tone,       // TON (D8): 64 flat, below a low-pass, above a high-pass
    source,     // which jack: kInputSources' index
    gain,       // the source's front-end level: 0 LOW, 1 NORMAL, 2 HIGH (enaga_input_level)
    count
};
constexpr int kInputFields = int(InputField::count);
constexpr uint8_t kInputLevelUnity = 100;
// The sources, in the order SRC walks them: LINE (stereo), LINE L (mono), MIC, DYN MIC, HI-Z, USB.
// STRATA's own numbering, so the file does not depend on Enaga's enum; app/ maps it.
constexpr uint8_t kInputSources = 6;
constexpr uint8_t kInputGains = 3;
constexpr uint8_t kInputGainNormal = 1;

// One field's byte, clamped to that field's domain; the reader and the engine both use it, so a
// damaged file and a stray command land on the same legal value.
constexpr uint8_t input_field_sanitized(int field, uint8_t byte) {
    return field == int(InputField::on)       ? uint8_t(byte != 0 ? 1 : 0)
           : field == int(InputField::duck)   ? uint8_t(byte > kDuckDepthMax ? kDuckDepthMax : byte)
           : field == int(InputField::source) ? uint8_t(byte < kInputSources ? byte : 0)
           : field == int(InputField::gain)   ? uint8_t(byte < kInputGains ? byte : kInputGainNormal)
                                              : uint8_t(byte > 127 ? 127 : byte);
}

// Settings that belong to the project rather than to a pattern.
struct ProjectSettings {
    uint16_t tempo_centi_bpm = 13000;    // 130.00 BPM; Enaga's clock takes BPM x 100
    uint8_t root = 60;
    uint8_t scale = 0;
    // No swing here. The file kept a project-wide swing that nothing read; the sequencer only
    // ever used the PATTERN's (core/pattern.hpp), so the field is gone and its byte in
    // PROJECT.BIN is reserved (core/project.cpp).
    uint8_t quantize = 100;              // the live-record quantize amount, 0-100
    // REC MODE, what a recorded note does to a step of a chord track that already plays:
    // false REPLACE (the first note of a pass takes the step over), true ADD (it joins the
    // step's notes). core/stepnotes.hpp holds the notes.
    bool rec_add = false;
    uint8_t mute_states[8] = {};         // 8 stored mute states, one bit per track

    // docs/SPEC.md: 64 MiB by default since 2026-11-23 (it was 32, raisable per project to 64).
    // Stored in MiB rather than bytes: a byte count would let a file ask for 4 GiB. The app
    // applies it as a floor of the default (app/storage.cpp), so a stored 32 means 64 today.
    uint8_t sample_budget_mib = 64;

    uint8_t chain_length = 0;            // how many chain entries are in use
    bool chain_enabled = false;
    // Song mode: the chain plays through ONCE and the transport stops at its end, back on entry
    // 1, instead of looping. Off, a chain loops as it always has.
    bool chain_song = false;

    // What was live when the project was saved: the mutes as they stood (one bit per track,
    // bit t = track t muted) and which scenes sat in the morph's slots A and B. Restored on
    // open, so a set comes back the way it was left rather than all unmuted. The engine owns
    // them while the project is open; these are its copies for the file. The scene ids are
    // kept as read and validated by the engine, which knows how many scenes there are.
    uint8_t live_mutes = 0;
    uint8_t scene_a = 0;
    uint8_t scene_b = 1;

    // Each track's MIDI OUT channel: 0 off, 1-16 the channel as printed on gear. A track with a
    // channel sends every note it plays there (core/midiout.hpp). In the PROJECT rather than the
    // kit because it is cabling -- which outboard synth listens where -- not a sound: recalling a
    // kit must not re-route the synths on stage.
    uint8_t midi_out[kTracks] = {};

    // PROG CHG OUT: every change of the playing pattern sends a program change, 0-127 for
    // A01-H16, on the user's MIDI CH (Enaga's setting) -- the same number a program change in
    // queues, so a second STRATA or any sequencer that follows program changes changes with it.
    // Off by default: a synth listening on that channel would otherwise change its sound.
    // Cabling, so in the project with the channels above, saved on the end of their section.
    bool program_out = false;

    // TEMPO GUARD (FUNC menu): on, a plain turn or tap of VALUE shows the tempo and leaves it,
    // so a brushed knob cannot move the BPM during a set (review 2026-11-29, proposal 9). The
    // nudge, VariSpeed and a section's BPM still play. Saved on the end of the MIDI section,
    // after PROG CHG OUT: a set setting, like it. Off by default and in an older file.
    bool tempo_guard = false;

    // KEYS LAYOUT (FUNC menu; review 2026-11-29, proposal 5): false the pads are a piano, true
    // they are the key's scale -- the lower eight its degrees and the octave, the upper pads the
    // lower pad to their left an octave up, and on a chord track (the POLY three, MID) a lower
    // pad its degree's triad. How the player plays, so saved with TEMPO GUARD on the end of the
    // MIDI section. PIANO in an older file.
    bool keys_scale = false;

    // EVOLVE (core/evolve.hpp), saved so a set comes back evolving (Roland, 2026-11-27). Each
    // track's period as kEvolvePeriod's index (0 OFF, then 1, 2, 4 or 8 loops), and the mode,
    // mutation and amount every track shares. The mutation and amount are also PERFORM's MUTATE
    // setting. HOME is not saved: a track that opens evolving takes the pattern as loaded as its
    // HOME. Bytes with the enums' values, which core/evolve.hpp and core/mutate.hpp keep put.
    uint8_t evolve_period[kTracks] = {};
    uint8_t evolve_mode = 0;             // EvolveMode: 0 ORBIT, 1 DRIFT
    uint8_t evolve_kind = kEvolveKindDefault;
    uint8_t evolve_amount = 50;
    // GEN's TYPE per track (core/generate.hpp), saved on the end of EVOLVE's section: 0 none
    // chosen yet (the track offers its machine's type), else 1 + GenType. A machine switch puts
    // it back to 0, so a track switched from KCK to VA POLY offers POLY.
    uint8_t gen_type[kTracks] = {};

    // Track Launch (core/launch.hpp): what each lane plays, 0 its own part in the playing
    // pattern or 1-128 the same track of pattern A01-H16 (lane_source), and which lanes are
    // pinned (bit t = lane t), so a set comes back with the parts it was playing. Saved in
    // PROJECT.BIN's optional section 8; the queued launches are live state and are not.
    uint8_t lane_source[kTracks] = {};
    uint8_t lane_pinned = 0;

    // The two send effects and the master bus, as encoder bytes rather than as the floats the
    // mixer runs on. One byte per field, in dsp/buses.hpp's `SendField` and `MasterField`
    // order, which is why those two enums are declared permanent: these indices reach a file.
    //
    // Bytes, not floats, for three reasons. The encoder produces a byte, so a knob round-trips
    // through a save EXACTLY rather than coming back a quantisation step away. A byte cannot
    // hold a NaN or an infinity, so a damaged file cannot hand the mixer a coefficient that
    // poisons every later block. And the serializer has no float method, so storing one would
    // mean bit-casting through a buffer -- which is the thing CLAUDE.md forbids.
    //
    // dsp/buses.hpp owns the byte -> value mapping, because only it knows what each field
    // means; `delay_division` is not even a time until the tempo is known.
    // The bytes that reproduce dsp/buses.hpp's documented defaults through that mapping:
    // dotted 1/8, 40% feedback, mid tone, ping-pong on, full return, no delay into the reverb,
    // a 2 s reverb, mid damping, a 180 Hz input high-pass, full return.
    uint8_t sends[kSendFields] = {kDefaultDelayDivision, 53, 64, 127, 127, 0, 58, 64, 61, 127,
                                  // The ambient modes: off (classic), and where their knobs
                                  // start when switched on -- X2, a little wow, half diffusion,
                                  // a 120 Hz low cut; a big hall, some sweep, no shimmer.
                                  0, kDefaultDelayMultiplier, 57, 64, 58, 0, 96, 51, 0,
                                  // The chorus (send C): a 0.6 Hz sweep, half depth, full
                                  // return, none of it into the reverb. Nothing sounds until a
                                  // track sends to it (KitTrack::chorus), which no track does.
                                  69, 64, 127, 0,
                                  // The reverb's return never ducked (RDK 0), and no rumble
                                  // stage on it (RDR and RLP off).
                                  0, 0, 0};
    // Centre (flat) DJ filter, the glue compressor at 0.3, the limiter at 0.8, unity out, and the
    // kill EQ's three bands at their flat (bypassed) centre.
    // No push, no clipper (CLP), full-width lows (MNO off).
    // No drum bus (DRV BOM GLU at 0).
    uint8_t master[kMasterFields] = {64, 38, 101, 127, 64, 64, 64, 0, 0, 0, 0, 0, 0, 0};
    // The kill EQ's kill switches, bit 0 LOW, bit 1 MID, bit 2 HIGH. Live only: PROJECT.BIN
    // keeps their byte, after the master bytes, but writes it as 0 and ignores it on read
    // (Roland, 2026-11-22), so a project never opens with a band killed.
    uint8_t eq_kills = 0;

    // The line input's strip (InputField order): off, the fader at 0 dB, centred, no sends, no
    // duck, the tone flat, stereo LINE at NORMAL. Off by default, so a project from before it,
    // and a new one, sound exactly as they did and the input is never heard by surprise.
    uint8_t input[kInputFields] = {0, kInputLevelUnity, 64, 0, 0, 0, 0, 64, 0, kInputGainNormal};
};

struct Project {
    ProjectSettings settings;
    Kit kit;
    ChainEntry chain[kChainEntries];
    // Each chain entry's section fields, index for index with `chain`.
    SectionExtra chain_extra[kChainEntries];
    // The PERF lane (core/perflane.hpp): timed moves on the chain's entries.
    PerfLane perf_lane;
    Pattern patterns[kBanks][kPatternsPerBank];

    // Which pattern is playing. The sequencer plays `live()`, in place.
    uint8_t bank = 0;
    uint8_t slot = 0;

    // Per bank, set by an edit and cleared by a save, so a save writes only what changed.
    // Not serialized: a freshly loaded project has nothing dirty.
    bool bank_dirty[kBanks] = {};

    Pattern &live() { return patterns[bank][slot]; }
    const Pattern &live() const { return patterns[bank][slot]; }
};

// About 1.03 MiB, which is a member of something long-lived and never a local: a stack frame is
// capped at 16 KiB (CLAUDE.md).
static_assert(sizeof(Pattern) * kProjectPatterns > 1000000,
              "if a Pattern shrank, the figures in docs/SPEC.md want revisiting");

// An empty project: every pattern cleared, the kit zeroed, no chain, bank A slot 1 live.
void project_init(Project &project);

// True when `bank` and `slot` name a pattern that exists. Used on every value read from a file
// and on every queued change, because an out-of-range index would read past the array.
//
// Inline, like `bank_letter` below, so that core/queue.cpp needs this HEADER and not
// core/project.cpp. The two modules are written independently and a link-time dependency
// between them would mean neither could be built until both were finished.
constexpr bool project_index_valid(int bank, int slot) {
    return bank >= 0 && bank < kBanks && slot >= 0 && slot < kPatternsPerBank;
}

// Bank letters for the screen and for file names: 'A'..'H'. '?' for an invalid index.
constexpr char bank_letter(int bank) {
    return bank >= 0 && bank < kBanks ? char('A' + bank) : '?';
}

// --- file names -----------------------------------------------------------

// Writes the bank's file name ("BANK_A.BIN") into `out`, NUL-terminated, at most `max` bytes
// including the terminator. False, with `out` untouched, for an invalid bank or too small a
// buffer. app/ joins it to the project folder; core/ does not know what a path is.
bool bank_file_name(int bank, char *out, int max);

// --- versions and sections ------------------------------------------------
//
// The container is core/serialize.hpp's (magic, version, section table, CRC-32 over the
// payload). Section ids are per FILE TYPE, so a project's ids and a pattern's ids are separate
// numbering spaces and these do not collide with kSectionPatternHeader and friends.
//
// Permanent, like the pattern's: a new section takes the next free number, and a section that
// goes away leaves its number burnt.

constexpr uint16_t kProjectVersion = 1;
// The mixer section's kill-switch byte, never saved, carries one flag in its top bit: the master
// was saved with CLP's ceiling at full scale (2026-12-09). A file without it has the older CLP's
// bytes, which the reader moves to keep their loudness (core/loud.hpp).
constexpr uint8_t kMixerClipCeilingBit = 0x80;
constexpr uint16_t kSectionProjectSettings = 1;
constexpr uint16_t kSectionProjectChain = 2;
// The sends and the master. OPTIONAL on read: a PROJECT.BIN written before it existed has two
// sections and still loads, with the defaults above. That is what the format was built for --
// the section table is a lookup by id, so an older build reading a file with this section
// simply does not ask for it. The version therefore does NOT move: the meaning of no existing
// byte has changed, which is the only thing kProjectVersion tracks.
constexpr uint16_t kSectionProjectMixer = 3;
// The live mutes and the A/B scene choice. Optional on read for the same reason as the mixer:
// an older file without it opens with everything unmuted and scenes 1 and 2, as it always did.
constexpr uint16_t kSectionProjectLive = 4;
// Song mode: the SONG switch and each chain entry's mute recall (`ChainEntry::mutes`). Optional
// on read: an older file has a looping chain with no mute recalls, which is what zeroes mean.
constexpr uint16_t kSectionProjectSong = 5;
// Each track's MIDI OUT channel (core/midiout.hpp): eight bytes, 0 off or 1-16, then PROG CHG OUT
// (one byte, 1 on). Optional on read like the ones above: an older file has every track's MIDI out
// off, which is what it played; a section of eight bytes is from before PROG CHG OUT, which is off.
constexpr uint16_t kSectionProjectMidi = 6;
// EVOLVE (core/evolve.hpp): each track's period and the shared mode, mutation and amount.
// Optional on read like the ones above: an older file has every track's EVOLVE off, ORBIT,
// VELOCITY at 50, which is what a fresh project has.
constexpr uint16_t kSectionProjectEvolve = 7;
// Track Launch (core/launch.hpp): each lane's source, then the pin mask. Optional on read like
// the ones above: an older file has every lane on its own part, which is how it played; an older
// build ignores the section and plays the playing pattern whole.
constexpr uint16_t kSectionProjectLaunch = 8;
// The line input's strip (ProjectSettings::input): kInputFields bytes. Optional on read like the
// ones above: an older file has the strip off, which is how it played; an older build ignores the
// section and never hears the input. A shorter section is a file from before a field was added,
// and the missing fields take their defaults.
constexpr uint16_t kSectionProjectInput = 9;
// The chain's song sections (SectionExtra): a layout byte (0), then 8 bytes for each of the 64
// entries: CAP flag, mask, SCN, MRP, NRG, BPM (u16, little end first, as every u16 here),
// reserved. Optional on read like the ones above: an older file has every field `--`, and an
// older build ignores the section and plays pattern, repeats and mute recall.
constexpr uint16_t kSectionProjectSections = 10;
// The PERF lane (core/perflane.hpp, its layout there). Written only when the lane has a move, so
// a project without one is the same file byte for byte as before it; optional on read like the
// ones above: an older file has no moves, and an older build ignores the section.
constexpr uint16_t kSectionProjectLane = 11;

constexpr uint16_t kKitVersion = 1;
constexpr uint16_t kSectionKitTracks = 1;
// The LFO's four bytes per track (core/project.hpp, kKitLfoParams). OPTIONAL on read, like the
// project's mixer section: a KIT.BIN from before the LFO has one section and loads with every
// LFO off (all four bytes 0), which is also what zeroed bytes mean to dsp/lfo.hpp. The version
// does not move: no existing byte changed its meaning.
constexpr uint16_t kSectionKitLfo = 2;
// The arpeggiator's four bytes per track (kKitArpParams), OPTIONAL in the same way: a KIT.BIN
// from before the arp loads with every arp OFF.
constexpr uint16_t kSectionKitArp = 3;
// SLC AUTO, one byte per track (KitTrack::slice_mode). Optional on read like the LFO and the
// arp: a KIT.BIN from before it loads with every track slicing equally, as slicing always did.
constexpr uint16_t kSectionKitSlices = 4;
// The VA machines' ASR page, four bytes per track (kKitAsrParams: ATK SUS REL FSU). Optional on
// read like the others: a KIT.BIN from before it loads with all four 0, which dsp/va.cpp reads as
// exactly the envelope the VAs always had (2.5 ms attack, no sustain, 60 ms release).
constexpr uint16_t kSectionKitAsr = 5;
// The sidechain duck: each track's depth, then the kit's source, attack, hold and release
// (KitTrack::duck, KitDuck). Optional on read: a KIT.BIN from before it loads with the duck as it
// was fixed before, which is what KitDuck's defaults are.
constexpr uint16_t kSectionKitDuck = 6;
// The VA machines' OSC page, four bytes per track (kKitOscParams: WAV OS2 SUB DRV). Optional on
// read: a KIT.BIN from before it loads kKitOscLegacy on every track.
constexpr uint16_t kSectionKitOsc = 7;
// The filter layout, one byte: kKitFilterLayout when the VA and WAVE tracks' slots 4-7 are FDE
// and TON (D8, machine_has_voice_filter). Optional on read: a KIT.BIN from before it holds the
// insert filter there, which loads mapped onto TON.
constexpr uint16_t kSectionKitFilter = 8;
constexpr uint8_t kKitFilterLayout = 1;
// LFO TRIG, one byte per track (KitTrack::lfo_trig). Optional on read: a KIT.BIN from before it
// loads every LFO as FREE, which is how every LFO ran before.
constexpr uint16_t kSectionKitLfoTrig = 9;
// The mod slots, 3 bytes a slot, two slots a track (KitTrack::mod). Optional on read: a KIT.BIN
// from before them loads every slot OFF, which changes no sound.
constexpr uint16_t kSectionKitMod = 10;
// The choke groups, one byte per track (KitTrack::choke). Optional on read: a KIT.BIN from before
// them loads every track in no group, which is how every track played before.
constexpr uint16_t kSectionKitChoke = 11;
// The arp's kit settings, 4 bytes a track (KitTrack::arp: VAR RHYTHM ACCENT RATCHET). Optional
// on read: a KIT.BIN from before it loads every arp with all four 0, the arp as it always played.
constexpr uint16_t kSectionKitArpExt = 12;
// The LFO layout, one byte: kLfoLayoutNumbers when WAV and DST are numbers (format decision C).
// Optional on read: a KIT.BIN without it holds the old bands, which load converted
// (kit_lfo_from_band). An older build reading a newer kit reads the numbers as low bands: SIN
// and OFF mostly, which the release notes say.
constexpr uint16_t kSectionKitLfoLayout = 13;
// The chorus sends, one byte per track (KitTrack::chorus). Optional on read: a KIT.BIN from
// before the chorus loads every track sending nothing to it, which is how every track played.
// An older build ignores the section.
constexpr uint16_t kSectionKitChorus = 14;
// The stereo widths, one byte per track (KitTrack::width). Optional on read: a KIT.BIN from before
// them loads every track mono, which is how every track played. An older build ignores it.
constexpr uint16_t kSectionKitWidth = 15;
// The WAVE machines' SCN page, four bytes per track (kKitScnParams: MOD SPD END CRV). Optional on
// read: a KIT.BIN from before it loads kKitScnDefault on every track, which scans nothing. An
// older build ignores it.
constexpr uint16_t kSectionKitScn = 16;
// SLAP, four bytes per track (KitTrack::slap, slap_time, slap_feedback, slap_tone). Optional on
// read: a KIT.BIN from before it loads every track's SLAP off, at the default time, feedback and
// tone. An older build ignores it. Also the mark of a kit written after v0.6.0: without it,
// kit_read zeroes the drum pages and a mono track's WID, which v0.6.0 never read.
constexpr uint16_t kSectionKitSlap = 17;
// LFO SLOW, one byte per track (KitTrack::lfo_slow). Optional on read: a KIT.BIN from before it
// runs every LFO at x1. An older build ignores it.
constexpr uint16_t kSectionKitLfoSlow = 18;
// The zones (KitTrack::zones). Written only when a track has zones, so a kit without any is the
// same file byte for byte as before zones existed. Variable length:
//   1 byte   the track count, 8
//   1 byte   the bytes in one zone record, 126 here; a reader takes the fields it knows and skips
//            the rest, so a later field goes on the end of the record
//   per track: 1 byte zone count (0-16), then that many records:
//     112 path (as the track section's), 4 START, 4 END (u32 frames), then one byte each:
//     LVL, TUN (signed), MODE, CHK, GAIN, FLAGS
// Optional on read: a KIT.BIN without it has no zones. An older build ignores it and plays zone 1,
// which the track section holds as the track's sample.
constexpr uint16_t kSectionKitZones = 19;
constexpr uint32_t kKitZoneRecordBytes = uint32_t(kSamplePathBytes) + 4 + 4 + 6;
// SLC MAN's points (KitTrack::slice_man), after the zones' section when both are there:
//   1 byte   the track count, 8
//   per track: 1 byte point count (0 = not MAN), 4 bytes the file's frames, then the points,
//            4 bytes each, ascending
// Optional on read: a KIT.BIN without it has no MAN track. An older build ignores it and reads
// section 4's AUTO.
constexpr uint16_t kSectionKitSliceMan = 20;
constexpr uint32_t kKitSliceManMaxBytes = 1 + uint32_t(kTracks) * (1 + 4 + 4 * uint32_t(kSliceManMax));

constexpr uint16_t kBankVersion = 1;
constexpr uint16_t kSectionBankPatterns = 1;

// --- round trips ----------------------------------------------------------
//
// Each of the three returns and reports in the same style as `pattern_write` / `pattern_read`:
// a buffer the caller owns, a result enum, and the byte count. Loading is value-tolerant but
// structure-strict, exactly as docs/SPEC.md decided for patterns -- an out-of-range tempo or a
// chain entry naming a pattern that cannot exist is clamped or dropped, while a bad magic,
// an unknown version, a bad CRC or a malformed section table is refused.

// PROJECT.BIN: settings, the chain, and which pattern was live. `project_read` touches nothing
// else -- the patterns come from the bank files, and app/ reads this file first, so a damaged
// PROJECT.BIN (a few hundred bytes) must not cost 128 patterns that are about to load.
uint32_t project_bytes();
// The file `project_write` makes of this project: project_bytes() plus the PERF lane's section
// when it has moves (at most project_bytes() + kSectionEntryBytes + kPerfLaneMaxBytes).
uint32_t project_bytes(const Project &project);
SerializeResult project_write(const Project &project, uint8_t *buffer, uint32_t capacity,
                              uint32_t *written = nullptr);
SerializeResult project_read(Project &project, const uint8_t *buffer, uint32_t size);

// KIT.BIN: the eight tracks' sounds. Its size depends on the zones: `kit_bytes(kit)` is the
// file `kit_write` makes of this kit. A kit with no zones is kKitPlainBytes, as every KIT.BIN was
// before them; one with 16 zones and 15 MAN points on every track is kKitMaxBytes (a section
// entry and the zones, another and the points).
constexpr uint32_t kKitPlainBytes = 1615;
constexpr uint32_t kKitMaxBytes = kKitPlainBytes + kSectionEntryBytes + 2 +
                                  uint32_t(kTracks) * (1 + uint32_t(kZonesMax) * kKitZoneRecordBytes) +
                                  kSectionEntryBytes + kKitSliceManMaxBytes;
uint32_t kit_bytes(const Kit &kit);
SerializeResult kit_write(const Kit &kit, uint8_t *buffer, uint32_t capacity,
                          uint32_t *written = nullptr);
// `pages`, when given, takes the machine pages' generation the file was written at (below).
SerializeResult kit_read(Kit &kit, const uint8_t *buffer, uint32_t size, uint8_t *pages = nullptr);

// --- the machine pages' generation ------------------------------------------------------------
//
// A machine that starts reading a byte it never read before gives the byte a meaning older files
// did not put there. KIT.BIN says which pages it knew in one byte at the end of LFO SLOW's section
// (core/project.cpp), and everything else that holds a track's parameter bytes -- the scenes, the
// steps' locks, the macros' ranges, a user sound -- goes by the same number through
// kit_page_upgrade, so an older file opens as it played.
//
// 1: PERC reads the ASR page's slots as NOIS (2026-11-30).
constexpr uint8_t kKitDrumPagesPerc = 1;
// 2: FM4 reads the SCN page's first slot as WAV (2026-11-30). The same story: an FM4 track that
// was once a WAVE track can hold a scan mode there, which would now pick a wave.
constexpr uint8_t kKitPagesFmWave = 2;
// 3: FM4 reads the page's second slot as ACC, the accent's lift of the index (2026-11-30). Every
// FM4 track from before it holds SCN's default SPD there (28), which would now brighten its accents.
constexpr uint8_t kKitPagesFmAccent = 3;
// 4: VA MONO and VA POLY read the page's first slot as DRF, the ANLG page's drift (2026-12-09). A
// VA track from before it holds SCN's default MOD there (0), or the scan mode a WAVE machine
// left on the track, which would now drift its oscillators a little.
constexpr uint8_t kKitPagesVaDrift = 4;
// 5: FM4 reads the page's last two slots as RT4 and DC4, operator 4's own ratio and index decay
// (2026-12-09). An FM4 track from before it holds SCN's default END and CRV there (127, 64),
// which would now put operator 4 at 14:1 with a fast decay.
constexpr uint8_t kKitPagesFmOp4 = 5;
// 6: GRAIN reads its OSC page's third slot as INT, where PSP's octave share goes (2026-12-09). The
// slot was free, so a GRAIN track from before it can hold what another machine left there,
// which would now send its shimmer down.
constexpr uint8_t kKitPagesGrainInt = 6;
// 7: KICK's KNK reaches twice as far, 30 x f0 at the top (2026-12-09, dsp/kick.cpp): the same
// byte from before it is half as much knock.
constexpr uint8_t kKitPagesKnockWide = 7;
// 8: HAT reads the SCN page's first slot as AIR, and SNARE its CLAP page's fourth as BND, the
// clap's noise band opened (2026-12-09). A HAT track can hold a scan mode a WAVE machine left
// there, which would now move its noise; SNARE's slot was never read.
constexpr uint8_t kKitPagesDrumAir = 8;
constexpr uint8_t kKitPagesWritten = kKitPagesDrumAir;
// A user sound bank from before it carried the number was written at 3 (core/usersounds.hpp).
constexpr uint8_t kKitPagesUnmarkedSounds = kKitPagesFmAccent;

// `value`, parameter `param` of a track playing `machine`, as a file of generation `generation`
// held it, made to mean what that file played: 0 for a page the machine did not read then, half
// for KICK's KNK. A value of the current generation comes back as it is.
uint8_t kit_page_upgrade(uint8_t machine, int param, uint8_t value, uint8_t generation);

// BANK_x.BIN: 16 patterns, each one `pattern_write`'s own container back to back, which is what
// `pattern_read`'s `consumed` was built for. A pattern that fails to read leaves that slot empty
// and the rest of the bank still loads -- one damaged pattern should cost one pattern.
//
// `kBankMaxBytes` sizes a static buffer that `bank_write` can never refuse.
constexpr uint32_t kBankMaxBytes =
    kHeaderBytes + kSectionEntryBytes + uint32_t(kPatternsPerBank) * kPatternMaxBytes;

uint32_t bank_bytes(const Project &project, int bank);
SerializeResult bank_write(const Project &project, int bank, uint8_t *buffer, uint32_t capacity,
                           uint32_t *written = nullptr);

// `refused` receives how many of the 16 patterns were damaged and left empty, which the UI shows
// rather than pretending the bank loaded cleanly. It is 0 on any result other than `ok`: the
// file itself failed rather than a pattern in it, and then all 16 slots are left empty.
//
// A successful read clears the bank's dirty flag, including for the slots it refused -- what is
// in RAM is what is in the file, and marking it dirty would let the next save overwrite a
// damaged file. Neither of these takes a bank index no pattern exists at: both report
// `malformed` for one, since SerializeResult has no value for "no such bank".
SerializeResult bank_read(Project &project, int bank, const uint8_t *buffer, uint32_t size,
                          int *refused = nullptr);

// A bank saved beside a kit of machine pages' generation `generation` (kit_read's `pages`): each
// step's lock on a page its track's machine in `project.kit` reads since then goes back to what
// it played (kit_page_upgrade). A random range is a width, not a value: only KNK's is halved.
// A generation that is current changes nothing.
void bank_pages_upgrade(Project &project, int bank, uint8_t generation);

}  // namespace strata
