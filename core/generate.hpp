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
// Nothing here allocates. It runs once per press, in the main context on a copy of the pattern
// (core/genjob.hpp), or in the audio context through the command ring when that copy no longer
// matches: one pass over at most 64 steps, multiplies and shifts; the one modulo in the loop runs
// once a bar at most, and POLY expands at most eight voicings of a chord per hit to pick one.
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

// ## The ensemble (review of 2026-11-30, proposal 2)
//
// Generated alone, every track shares the key and nothing else: two MONO lines walk from the same
// C3, the bass leans on the beats under the kick, a sliced loop plays one slice and a clap gets
// a snare's ghosts. So GEN and GEN ALL hand each track a GenContext read off the rest of the
// pattern, and the part takes a ROLE in it:
//
//   BASS    the MONO track with the most SUB (the lower track on a tie), when there are two MONO
//           tracks or it has a SUB of kGenBassSub or more. It starts from C2 (kGenBassBase) on an
//           empty track, its anchors are the off-beat 8ths from kGenFloorDensity, its weights
//           favour the off-beats and the 16ths, and it keeps off every step the kick plays.
//   ANSWER  every other MONO track while there is a bass: the walk at least an octave over the
//           bass's bottom note (C3 on an empty track), its hits only in the bass's gaps.
//   PLAIN   the rest, as GEN always wrote them.
//
// A PERC part on a track of slices or zones spreads its hits over them through the note (note
// 60 is slice or zone 1): slices play in their place in the loop (a hit at a quarter of the bar
// takes the slice a quarter in) with LEAP the chance of another one, zones by a figure drawn per
// place in the half bar, so the part repeats as a groove rather than at random. A SNARE part on
// a clap (CLP of kGenClapLevel or more) writes at most kGenClapGhosts ghosts. A HATS part on a
// HAT with OPN up (dsp/hat.hpp) writes its off-beat 8ths two steps long, which plays them open,
// and every other hit one step, closed (proposal 3).
//
// GEN ALL writes the kicks first, then the bass against them, then the answers against the bass,
// then the rest; GEN on one track reads the others as they stand.

enum class GenRole : uint8_t { plain = 0, bass, answer };

constexpr uint8_t kGenBassBase = 36;         // C2: where a BASS part with no notes starts
constexpr uint8_t kGenBassSub = 40;          // a lone MONO track with this much SUB is a bass
constexpr uint8_t kGenClapLevel = 32;        // SNARE's CLP from here is a clap
constexpr int kGenClapGhosts = 2;
constexpr uint8_t kGenSliceNote = 60;        // the note of slice and zone 1

struct GenContext {
    GenRole role = GenRole::plain;
    uint64_t avoid = 0;          // bit i: step i of the part takes no hit (the kick's or the bass's)
    int floor_note = -1;         // ANSWER: the lowest note the walk may start from
    uint8_t slices = 0;          // 2 or more: a PERC part spreads its hits over them
    bool zones = false;          // and they are zones rather than slices of one file
    bool clap = false;           // SNARE: at most kGenClapGhosts ghosts
    bool open_hats = false;      // HATS: the off-beats long (open), the rest one step
};

// What GEN knows of each track: the engine fills one a track.
struct GenTrackInfo {
    bool skip = false;           // muted or playing another pattern's lane: GEN ALL leaves it,
                                 // and its hits do not count for the others
    GenType type = GenType::mono;
    uint8_t sub = 0;             // the OSC page's SUB (0 on a machine without one)
    uint8_t clp = 0;             // SNARE's CLP (0 on any other machine)
    uint8_t opn = 0;             // HAT's OPN (0 on any other machine)
    uint8_t slices = 0;          // the sampler's slice or zone count
    bool zones = false;
};

// The bass among `info`'s tracks, or -1.
int gen_bass_track(const GenTrackInfo (&info)[kTracks]);

// `track`'s hits as a mask over `length` steps, its own pattern repeated when it is shorter.
uint64_t gen_hits_over(const Pattern &pattern, int track, int length);

// The context `track` is written in, read off the pattern as it stands.
GenContext gen_context(const Pattern &pattern, const GenTrackInfo (&info)[kTracks], int track);

// Writes a new part of `type` on `track` (the steps of its own length) and reports whether
// anything changed. A drum type leaves the notes as they are (a PERC part over slices or zones
// writes the notes that pick them).
bool generate_track(Pattern &pattern, int track, GenType type, const GenSettings &settings,
                    uint32_t variant, const GenContext &context = GenContext{});

// GEN ALL: every track not skipped, in the order above. Returns how many changed.
int generate_all(Pattern &pattern, const GenTrackInfo (&info)[kTracks], const GenSettings &settings,
                 uint32_t variant);

}  // namespace strata
