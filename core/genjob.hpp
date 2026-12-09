// GEN off the audio path: the part written in the main context on a copy of the pattern, and
// taken by the audio side only if nothing it was written from has moved since.
//
// generate_track and generate_all (core/generate.hpp) are about 13 KiB of code that runs once a
// press. Run in the audio context, all of it came in from DDR in the press's block: GEN ALL's
// block read 55-70% in the emulator (GCC-only) and 100-120% under the unit model, one GEN on a
// track 40-55% and 65-100% (docs/BUDGET.md, "GEN off the audio path"), so a press on the unit
// could cost a block, which is heard as a click.
//
// ## The hand-over
//
//   main    copies the live pattern and the tracks' GenTrackInfo into a GenJob, writes the part
//           on the copy (gen_job_run), and posts the command marked as carrying it
//           (app/engine.hpp, Engine::gen_offer)
//   audio   takes the command off the ring in the block it always did. If the live pattern and
//           the tracks' info are what the copy was made from (gen_job_fits), the written
//           pattern replaces the live one; if not, the audio side writes the part itself, as it
//           always has.
//
// Either way the result is generate_track's or generate_all's on the pattern as it stands in the
// block the command lands, with the same seed, settings and variant: the same notes, the same
// block, the same undo level and the same refusals as before. Only where the work runs moves.
//
// ## Why a copy that may tear is safe
//
// The main context reads the live pattern while the audio side may be writing it: a command
// posted just before (an edit, the undo mark), an EVOLVE turn on a pass boundary, a pattern
// change on a bar. So the copy can tear, or be a block old. It is never trusted: the audio side
// compares every byte of it with the live pattern before taking the result, and the generator is
// a pure function of the pattern, the tracks' info, the settings and the variant. A copy that
// matches is a copy of exactly the pattern the audio side would have written the part on; one
// that does not costs the old spike, once.
//
// The comparison costs about 8 KiB read twice and the result 8 KiB copied, a few thousand cycles
// against the generator's 200,000.
#pragma once

#include "generate.hpp"
#include "pattern.hpp"

#include <cstdint>

namespace strata {

struct GenJob {
    bool all = false;                    // GEN ALL; otherwise GEN on `track`
    uint8_t track = 0;
    GenSettings settings{};
    uint32_t variant = 0;
    // What GEN read of each track (app/engine.cpp, Engine::gen_infos), with GEN's own track not
    // skipped (it writes the track it was asked to even when muted).
    GenTrackInfo info[kTracks] = {};
    Pattern before;                      // the copy the part was written from
    Pattern after;                       // and the copy with the part on it
    int changed = 0;                     // generate_all's count, or 1 if generate_track changed
};

// Main context: `after` from `before`, as the audio side would write it: generate_all over
// `info`, or generate_track on `track` with its TYPE from `info` and its ensemble context.
void gen_job_run(GenJob &job);

// Audio context: true when `job` was written for this command (all, track, settings, variant)
// from exactly `live` and `info`, so `after` is what writing the part now would give.
bool gen_job_fits(const GenJob &job, bool all, int track, const GenSettings &settings,
                  uint32_t variant, const Pattern &live, const GenTrackInfo (&info)[kTracks]);

// Every byte of two patterns, a word at a time. Enaga's memcmp goes a byte at a time, about six
// cycles each: 50,000 cycles for a pattern, which is the spike this file exists to remove.
bool pattern_same(const Pattern &a, const Pattern &b);

}  // namespace strata
