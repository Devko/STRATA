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

}  // namespace strata
