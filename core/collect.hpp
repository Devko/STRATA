// Collecting a project's samples into its own folder (docs/DESIGN_NOTES.md, "Collect"): the
// kit-side half, which knows nothing of the card. app/storage.cpp copies the files; these say
// which files, what the copies are called, and how the kit points at them afterwards.
//
// A collected file is marked LOCAL (kZoneFlagLocal on its zone). Its path is still written out
// in full, so an older build plays the copy, but a build that knows the flag looks for the file's
// name in the OPEN project's SAMPLES folder instead: renaming the project, or copying its folder
// to another card, keeps the sound. A plain track (no zone list) that is collected becomes a
// one-zone track, which plays exactly as the plain file (core/zones.hpp), because the flag lives
// in the zone record.
//
// The main context's, like the paths themselves (core/project.hpp, KitTrack::zones).
#pragma once

#include "project.hpp"

namespace strata {

// The files a collect copies: every distinct path the kit plays that is not local and not
// already in the project's own SAMPLES folder. Up to every zone of every track.
struct CollectPlan {
    static constexpr int kMax = kTracks * kZonesMax;
    char source[kMax][kSamplePathBytes];
    int count = 0;
};

// The file name at the end of `path` (after its last '/'), or `path` itself.
const char *collect_leaf_of(const char *path);

// True when `path` lies inside `folder` (no trailing '/'), compared as FAT compares names:
// without case.
bool collect_in_folder(const char *path, const char *folder);

// The copy's file name: `source`'s, with "-<n>" before the extension when `suffix` is 2 or more
// (KICK.WAV, KICK-2.WAV), shortened to at most `max_chars` characters by cutting the stem, never
// the extension. False when even a one-character stem would not fit.
bool collect_name(const char *source, int suffix, int max_chars, char *out, int out_bytes);

// `folder` + "/" + `leaf` into `out` (kSamplePathBytes). False when it would not fit.
bool collect_join(const char *folder, const char *leaf, char *out);

// Fills `plan` from `kit`; `own` is this project's SAMPLES folder. Returns plan.count.
int collect_plan(const Kit &kit, const char *own, CollectPlan &plan);

// Every zone or plain track that plays `source` (and is not local) now plays `copy`, local.
// Returns how many records changed.
int collect_mark(Kit &kit, const char *source, const char *copy);

// Files already in `own` but not marked (put there by a rename, or picked from the folder)
// become local without a copy. Returns how many records changed.
int collect_adopt(Kit &kit, const char *own);

// Every local record's full path rewritten to `folder` + its file name: what a save writes, so
// the path names the folder the project is in now. `keep_local` false also clears the flag, for
// a kit that leaves the project (the kit library, a SAVE AS away from the folder).
int collect_rebase(Kit &kit, const char *folder, bool keep_local);

// Any record local?
bool collect_any_local(const Kit &kit);

// Whether the track's file (zone 1, or its plain sample) is local.
bool collect_track_local(const KitTrack &track);

// The path to open for one stored path: `own` + its file name when `local`, otherwise `path`
// itself. False when it would not fit, or `path` is empty.
bool collect_resolve_path(const char *path, bool local, const char *own, char *out);

// The path to open for the track's file: `own` + its name when it is local, otherwise the
// stored path. False when it would not fit, or there is no file.
bool collect_resolve(const KitTrack &track, const char *own, char *out);

}  // namespace strata
