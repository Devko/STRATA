// A SAMPLE track's zone list (core/project.hpp, KitZone): adding, removing and moving zones, and
// the rule that ties the list to the track's `sample` path.
//
// The rule: with zones, zone 1's path is the track's `sample`, always. Every function here that
// changes the list puts it back, so the loader, the SMP line and a build without zones (which
// reads only `sample`) all see zone 1. Without zones, `sample` is the track's one file, as it
// was before zones existed.
//
// The main context's, like the path: Storage and the screens call these, the audio side never
// reads the list (core/project.hpp, KitTrack::zones).
#pragma once

#include "project.hpp"

namespace strata {

// The zone a new KitZone starts as: the whole file, ONE, no level, tune or choke.
void zone_reset(KitZone &zone);

// Appends `path` as the next zone and returns its index, or -1 for a full list, an empty path or
// one longer than kSamplePathBytes allows. A track with a sample and no zones keeps that sample
// as zone 1, so the first add on a one-file track makes two zones.
int zone_add(KitTrack &track, const char *path);

// Removes zone `index`, closing the gap; the zones after it move one note down. Removing the
// last zone leaves the track with no file at all. False for an index the track does not have.
bool zone_remove(KitTrack &track, int index);

// Swaps zone `index` with its neighbour, `step` -1 (towards zone 1) or +1, which changes the
// note each plays on. False at either end or for an index the track does not have.
bool zone_move(KitTrack &track, int index, int step);

// Puts `path` on zone `index`, which keeps its settings (a file swapped under its sound): SAMPLES'
// OK when ZONES opened it for that zone. Zone 1's is the track's `sample` too. False for an index
// the track does not have, an empty path or one longer than kSamplePathBytes allows.
bool zone_set_path(KitTrack &track, int index, const char *path);

// Drops every zone and leaves `sample` as it is: what a single file put on the track does
// (SAMPLES' OK, a resample into the track).
void zones_clear(KitTrack &track);

// A plain track's one file as zone 1, with the whole file's sound (zone_reset), so it has a
// record to carry a mark or a trim; it plays exactly as before (zone_plays_as_file). False, and
// nothing changes, for a track that already has zones or names no file.
bool zone_make_one(KitTrack &track);

// True when the track is one zone that plays its whole file as is: START 0, END 0, no level,
// tune, choke or gain, ONE. A collected plain track is such a zone (core/collect.hpp), and the
// loader reads it as the plain file it plays as, so a file too long for RAM still streams (a
// zone never does). Only the FLAGS may be set.
bool zone_plays_as_file(const KitTrack &track);

// True when the two tracks would load the same files the same way: the same zone count and the
// same paths in the same order, or both with no zones and the same `sample`, and both or neither
// loaded as the plain file (zone_plays_as_file). Other per-zone settings are not files, so a kit
// recall that only changes them reloads nothing.
bool zones_same_files(const KitTrack &a, const KitTrack &b);

// Copies the zone list (and with it `sample`) from `from` to `to`: what a kit recall does with
// the track's files.
void zones_copy(KitTrack &to, const KitTrack &from);

// --- playing zones (zones PR 2) ---------------------------------------------------------------
//
// The audio side never reads KitTrack::zones. What it plays a zone with reaches it in two ways,
// both through an inbox the main context fills just before a command (app/engine.hpp):
// the loader's ZoneLayout with Cmd::set_sample, and the recalled kit with Cmd::kit_recall.

// A zone's record without its path: what the sampler plays it with.
struct ZoneSound {
    uint32_t start = 0;          // frames into the zone's file
    uint32_t end = 0;            // frames; 0 = to the end of the file
    int8_t level = 0;            // dB
    int8_t tune = 0;             // semitones
    uint8_t mode = kZoneModeOne;
    uint8_t choke = 0;
    uint8_t gain = 0;            // x 0.5 dB
};

// The record's sound, sanitized as KIT.BIN reads it.
ZoneSound zone_sound(const KitZone &zone);

// Where the loader put each zone's file in the track's one buffer, and what each plays with.
// `count` 0 is a track without zones: the buffer is its one file.
struct ZoneLayout {
    uint8_t count = 0;
    uint32_t base[kZonesMax] = {};     // the file's first frame in the buffer
    uint32_t frames[kZonesMax] = {};   // the file's frames, at 48 kHz
    ZoneSound sound[kZonesMax];
};

// The zone a trig note plays: C4 (60) zone 1, C#4 zone 2, and a note past the last zone wraps
// to the first, as the design doc has it (notes below C4 wrap down from the last). 0 for a track
// with no zones. No integer divide: notes are 0-127, so it subtracts.
int zone_for_note(int note, int count);

// The bar count of a BAR mode, 0 for ONE and LOOP.
constexpr uint32_t zone_bars(uint8_t mode) {
    return mode == kZoneModeBar1   ? 1u
           : mode == kZoneModeBar2 ? 2u
           : mode == kZoneModeBar4 ? 4u
           : mode == kZoneModeBar8 ? 8u
                                   : 0u;
}

// The part of a file of `file_frames` a zone plays, as `first` (frames into the file) and
// `length`. END 0 or past the file is the file's end; END at or under START is nothing
// (length 0), as the design says. START past the file is nothing too.
void zone_window(const ZoneSound &sound, uint32_t file_frames, uint32_t &first, uint32_t &length);

// --- editing a zone's sound (ZONES, app/ui_zones.hpp) -------------------------------------
//
// One field of a zone's record, as Cmd::zone_set carries it to the audio side: START and END in
// frames, LVL and TUN as their signed byte, MODE, CHK and GAIN as theirs.
enum class ZoneField : uint8_t { start, end, level, tune, mode, choke, gain, count };

// The field's value as the record holds it (a signed byte as its int8 bits in a uint32).
uint32_t zone_field(const ZoneSound &sound, ZoneField field);
// Writes the field, sanitized as KIT.BIN reads it. A field past `count` changes nothing.
void zone_set_field(ZoneSound &sound, ZoneField field, uint32_t value);
// The same, onto the record in the kit; false for an index the track does not have.
bool zone_set_field(KitTrack &track, int index, ZoneField field, uint32_t value);

// MODE's next step, as push A on ZONES walks it: ONE, LOOP, BAR 1, 2, 4, 8, ONE.
constexpr uint8_t zone_mode_next(uint8_t mode) {
    return mode + 1u < kZoneModes ? uint8_t(mode + 1u) : kZoneModeOne;
}
// And CHK's, as push B: OFF, 1, 2, 3, 4, OFF.
constexpr uint8_t zone_choke_next(uint8_t group) {
    return group < kZoneChokeGroups ? uint8_t(group + 1u) : uint8_t(0);
}

// START or END moved by `delta` frames on a file of `file_frames` (0: not known yet), as A and B
// turn them. END 0 is "to the end": turning it down starts from the file's end, and turning it up
// past the end (or at all, with no length known) gives 0 again. START stops at 0 and at the
// file's end. Both stay in u32.
uint32_t zone_start_moved(uint32_t start, int32_t delta, uint32_t file_frames);
uint32_t zone_end_moved(uint32_t end, int32_t delta, uint32_t file_frames);

}  // namespace strata
