// GEN: a new part for one track, written from the pattern's seed, in one of six TYPES.
//
// Roland, 2026-11-27: "an option to generate pattern, like drum and melodic pattern? random and
// on scale". The Euclidean generator (core/mutate.hpp) writes a rhythm and nothing else; this
// writes a PART -- where the hits fall, how hard they are, and on a melodic track which notes of
// the key they play.
//
// ## The types (Roland, 2026-11-29)
//
// "Would it make sense to split drums into different types and melody into mono and poly?"
// Each type knows what its part is for, so a generated kick sounds like a kick part and not like
// a random drum line:
//
//   KICK   four on the floor from DENSITY 40, the one and the three from kGenDownbeatDensity,
//          and pickups (the 16th before a beat, most of all the last one of the bar) on top
//   SNARE  the backbeats, two and four, from kGenDownbeatDensity; ghosts on the 16ths; FILL
//          (the LEAP knob) is the chance of a rising 16th fill at the end of the part
//   HATS   the off-beat 8ths from kGenDownbeatDensity, the 16ths filled in by DENSITY, strong
//          and weak hits alternating; FILL is the chance a hit off the off-beats ratchets
//   PERC   a 3+3+2 figure off the beats, one per part, from kGenDownbeatDensity, and 16ths and
//          off-beats around it; never leans on the beats where the kick is
//   MONO   a walk through the key (below): the bass or lead line
//   POLY   stabs on the off-beats with a chord from the key on each (below)
//
// The type is the user's, per track (core/project.hpp, `gen_type`); a track that has never had
// one chosen, or whose machine has just changed, offers the one that suits its machine
// (`gen_type_for_machine`). Nothing picks a type behind the user's back: the machine's is only
// the starting value of the row. Any type runs on any track: KICK on a bass track writes a kick
// rhythm and keeps the notes, MONO on a drum track writes notes the machine plays as its pitch.
//
// ## The rhythm: metric weights, not coin flips
//
// Every step gets a chance from where it sits in the bar, scaled by DENSITY. A plain coin per
// step gives as many hits on the "a" of four as on the one, which sounds like noise rather than
// like a part; weighting the positions is what makes a random rhythm groove. Each type has its
// own weights (core/generate.cpp, `type_weight`), and its anchors -- the hits its part is built
// on -- are certain from kGenDownbeatDensity rather than drawn. MONO keeps the weights GEN
// started with, per 16-step bar:
//
//   the one                100
//   the other three beats   80
//   the off-beat 8ths       50
//   the 16ths between       25
//
// and the chance is `weight * density / 60`, capped at 100. At DENSITY 50 that is about six hits
// a bar, at 100 about eleven and at 20 two or three. The bar is sixteen STEPS whatever the
// track's speed, which is what the grid shows. Below kGenDownbeatDensity DENSITY means what it
// says: a sparse part may start late, or have none of its anchors.
//
// ## Velocity: accents and ghosts from the same weights
//
// A drum part's anchors are strong (a kick's beats 112-127, a snare's backbeats 105-125, the
// hats' off-beats 95-115) and everything around them softer, down to ghosts (a snare's 35-60).
// A melodic hit varies less (80-120): a bass line with ghost notes in it sounds broken rather
// than played.
//
// ## The notes: a walk through the key
//
// A melodic part is a random walk in SCALE DEGREES of the pattern's key, between the root at the
// track's own octave and RANGE octaves above it, so every note is in the scale by construction
// and the part sits where the track already plays. LEAP is the chance in 100 that a move jumps
// two to five degrees instead of stepping one (or staying). A walk that would leave the range is
// reflected back into it rather than clamped, so it does not stick to the edges. On the one of
// each bar the walk lands on a root (of whichever octave it is nearest) more often than not:
// that is what makes a random line sound like it is in a key rather than merely of one.
//
// The octave comes from the track: the first trig's note, rooted down to the key's root. A track
// with no trigs starts MONO from C3 (48), a bass octave, rather than from the middle C a fresh
// step holds, and POLY from C4 (60), where a chord is not mud.
//
// Gates are mostly one step, now and then half a step or two; LEAP also gives a chance of a
// slide into the next note, MONO machines' only (the flag does nothing elsewhere), and a third of
// its jumps are a whole octave. Some off-beat notes are accented (`kStepAccent`), which MONO owns
// on the hits it writes.
//
// ## POLY: stabs and chords
//
// Few hits, on the off-beats and the 16ths before the beats, mostly short. Each one takes a chord
// TYPE in the step's chord byte (core/chord.hpp), not played-in notes, so no lock slot is spent:
// a major stack, which the fold makes the key's own triad on every degree, or under CHROMATIC a
// minor one; RANGE 2 or 3 makes them four-note sevenths (MAJ7 or MIN7 the same way). Never more
// than four notes, so a part of stabs stays inside the shared POLY voice budget. The roots walk a
// short progression in degrees of the key, one chord a bar (a half bar on a one-bar part); LEAP
// is the chance the part has one at all rather than staying on the root chord. Each chord takes
// the inversion (of its root, or of the root an octave down) that keeps it closest to the one
// before, so the voices move little.
//
// ## WHAT
//
//   BOTH    a new rhythm, and on a melodic track new notes on it
//   RHYTHM  a new rhythm; a step that gains a hit takes its note from the part, as Euclid does
//   NOTES   the rhythm kept, new notes (and velocities) on the hits already there
//
// NOTES with a drum type has nothing to do and reports no change.
//
// ## What it leaves alone
//
// Exactly what `euclid_generate` leaves alone, for the same reason: locks, conditions, ratchets,
// micro-timing and probability. A step that loses its trig loses only the trig bit, so GEN then
// undo, or GEN over a part with its locks programmed, keeps the sound. A step whose note moves
// takes its chord with it (core/stepnotes.hpp). Two exceptions, each the type's own job: HATS
// with FILL above 0 writes the ratchet of every hit it keeps (1, 2 or 3), and POLY writes the
// chord byte and clears notes played into the steps it voices, which would stack on its chord.
//
// ## Seeded
//
// Every draw comes from the pattern seed, the track, the step, what is being drawn and a
// `variant` the caller counts, never from a running RNG (core/mutate.hpp says why). The same
// press on the same pattern gives the same part; the next press gives another one.
//
// Nothing here allocates. It runs in the audio context through the command ring, once per press:
// one pass over at most 64 steps, multiplies and shifts; the one modulo in the loop runs once a
// bar at most, and POLY expands at most eight voicings of a chord per hit to pick one.
#pragma once

#include "pattern.hpp"

#include <cstdint>

namespace strata {

enum class GenWhat : uint8_t { both = 0, rhythm, notes, count };

const char *gen_what_name(GenWhat what);

// The six types, in the order the track menu offers them. Saved (core/project.hpp, `gen_type`)
// as 1 + this value, 0 meaning "none chosen: the machine's", so the values are permanent.
enum class GenType : uint8_t { kick = 0, snare, hats, perc, mono, poly, count };

constexpr uint8_t kGenTypeMachine = 0;       // the saved byte for "the machine's type"

const char *gen_type_name(GenType type);

constexpr bool gen_type_melodic(GenType type) {
    return type == GenType::mono || type == GenType::poly;
}

// The type that suits a machine: KCK KICK, SNR SNARE, HAT HATS, PRC PERC, a sliced SAMPLE PERC,
// VA POLY, WAVE POLY and FM4 POLY, everything else MONO. `slices` as `machine_folds_note` reads it.
GenType gen_type_for_machine(uint8_t machine, int slices);

// The saved byte as a type: 1-6 the user's choice, 0 or anything out of range the machine's.
GenType gen_type_resolve(uint8_t saved, uint8_t machine, int slices);

constexpr int kGenRangeMin = 1;              // octaves
constexpr int kGenRangeMax = 3;
constexpr int kGenDownbeatDensity = 25;      // from here a part's anchors are certain
constexpr int kGenFloorDensity = 40;         // from here KICK is four on the floor
constexpr uint8_t kGenDefaultBase = 48;      // C3: where a MONO part with no notes starts
constexpr uint8_t kGenPolyBase = 60;         // C4: and a POLY one, where chords sit

// The four GEN knobs, settled at control rate (CLAUDE.md: settings come from a static make).
struct GenSettings {
    uint8_t density = 50;                    // 0..100
    uint8_t range = 1;                       // octaves, kGenRangeMin..kGenRangeMax
    uint8_t leap = 25;                       // 0..100: the chance a move jumps; FILL on drums
    GenWhat what = GenWhat::both;

    // Every argument clamped, so an encoder or a damaged byte cannot ask for anything the
    // generator has to refuse.
    static GenSettings make(int density, int range, int leap, int what);
};

// The chance in 100 that step `index` of a MONO part gets a hit at `density`, from its place in
// a 16-step bar. Exposed for the tests and for nothing else.
int gen_hit_chance(int index, int density);

// Writes a new part of `type` on `track` (the steps of its own length) and reports whether
// anything changed. A drum type leaves the notes as they are.
bool generate_track(Pattern &pattern, int track, GenType type, const GenSettings &settings,
                    uint32_t variant);

}  // namespace strata
