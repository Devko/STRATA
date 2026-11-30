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

// Drops every zone and leaves `sample` as it is: what a single file put on the track does
// (SAMPLES' OK, a resample into the track).
void zones_clear(KitTrack &track);

// True when the two tracks would load the same files: the same zone count and the same paths in
// the same order, or both with no zones and the same `sample`. Per-zone settings are not files,
// so a kit recall that only changes them reloads nothing.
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

}  // namespace strata
