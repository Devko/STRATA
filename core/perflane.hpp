// The PERF lane: timed performance moves that play with the chain.
//
// Roland, 2026-12-07: the YouTube showcases should play the live tools without hands on the
// panel. A section (core/project.hpp, SectionExtra) sets a few controls on its boundary; the
// lane holds moves INSIDE a section, at a step: a performance effect riding up, ENERGY rising
// over eight bars, a FILL on the last bar, a beat repeat, LIVE RND, a mute state. The showcase
// generators' host renders already scripted these as bar -> command lists (tools/showcases/);
// the lane is that list in the project, so the unit plays what the renders play.
//
// ## Where a move sits
//
// On a chain ENTRY and a step from that entry's start: `at` counts sixteenths at 1x (24 ticks)
// over the whole entry, its repeats included, so a move on the third pass of a four-pass entry
// is at 2 x the pattern's master length plus its step. Keyed to the entry rather than to a song
// bar so that inserting or removing a chain entry carries its moves along (chain_insert and
// chain_remove do it), and a move never lands in the wrong section.
//
// ## How it plays
//
// Only while the chain plays (app/engine.cpp, perf_lane_tick). Each entry's moves fire on their
// steps; a STOP and PLAY, or a jump, picks the entry's moves up where the chain is: the pass it
// kept, or the song position's step (app/engine.cpp, perf_lane_into). A move
// with a length RAMPS: the control rides from where it is to the move's value over `len` steps.
// FILL and REPEAT hold for `len` steps and let go. The hands win: touching a control the lane
// is riding (VALUE on the effect, ENERGY, the morph, a macro, FILL, REPEAT) stops the lane's
// ride or hold on it, and the lane's next move on it takes it again. A ramp runs on over a
// section boundary unless the new section sets that control itself (NRG, MRP).
//
// ## In the file
//
// PROJECT.BIN's section 11, written only when the lane has a move, so a project without one is
// the same file byte for byte as before the lane existed, and an older build, which never asks
// for section 11, plays the project without the moves (core/project.hpp).
//
// core/ includes no Enaga header.
#pragma once

#include <cstdint>

namespace strata {

struct Project;

// What a move does. The numbers are PROJECT.BIN's: permanent, a new kind takes the next one.
enum class MoveKind : uint8_t {
    none = 0,
    fx,         // a: the effect (core/perffx.hpp's PerfFx: 0 none, 1-15 but 13 the morph);
                //    b: its amount 0-127. `none` rides the playing effect down to 0 and lets go.
    energy,     // a: ENERGY as section NRG's byte, 1-129 (-64 .. +64)
    morph,      // a: the scene morph, 0 side A .. 127 side B
    macro,      // a: the macro 0-3, b: its position 0-127
    fill,       // FILL held for `len` steps (at least 1)
    repeat,     // beat repeat held for `len` steps: a: its RepeatLength (dsp/repeat.hpp, 0-6),
                //    b: 1 pitch down
    live_rnd,   // a: LIVE RND's unit 0 OFF .. 5 RND16, b: the armed tracks (bit t = track t)
    mutes,      // a: 0 a stored mute state, b its slot 0-7; 1 an exact mask, b (bit t = muted)
    count
};

struct PerfMove {
    uint8_t entry = 0;     // the chain entry, 0-63
    uint8_t kind = 0;      // MoveKind
    uint16_t at = 0;       // sixteenths from the entry's start, its repeats included
    uint8_t a = 0;
    uint8_t b = 0;
    uint16_t len = 0;      // a ramp's or a hold's length in sixteenths; 0 is a jump
};
static_assert(sizeof(PerfMove) == 8, "256 of them sit in the Project");

constexpr int kPerfLaneMoves = 256;
// The furthest `at` and `len`: an entry is at most 64 steps x 16 repeats.
constexpr uint16_t kPerfLaneStepsMax = 1023;
// The ramps the engine runs at once: the effect, ENERGY, the morph and the four macros.
constexpr int kPerfLaneRamps = 7;
constexpr int kPerfLaneRampFx = 0;
constexpr int kPerfLaneRampEnergy = 1;
constexpr int kPerfLaneRampMorph = 2;
constexpr int kPerfLaneRampMacro = 3;   // + the macro, 0-3

struct PerfLane {
    uint16_t count = 0;
    PerfMove moves[kPerfLaneMoves];
};

void perf_lane_clear(PerfLane &lane);

// True when a move is one the engine can play: a known kind, values in their ranges, `entry`
// under 64 and `at` and `len` at most kPerfLaneStepsMax. The reader drops a move that is not.
bool perf_move_valid(const PerfMove &move);

// Adds a move in order (by entry, then step; after the moves already on that step, so moves on
// one step play in the order they were added). False, changing nothing, for an invalid move or
// a full lane.
bool perf_lane_add(PerfLane &lane, const PerfMove &move);

// The first move on `entry` or a later one: `count` when there is none.
int perf_lane_first(const PerfLane &lane, int entry);

// The chain changed (core/queue.cpp): an entry inserted at `at` moves every move from `at` on
// one entry later; one removed at `at` drops its moves and moves the later ones back; and a
// chain of `length` entries drops the moves past its end.
void perf_lane_entry_inserted(PerfLane &lane, int at);
void perf_lane_entry_removed(PerfLane &lane, int at);
void perf_lane_trim(PerfLane &lane, int length);

// For generators: a move at song bar `bar` (from the chain's first entry, 16 steps a bar) and
// `step` 0-15 in it, placed on the entry that plays then. False when the chain is shorter.
bool perf_lane_add_at_bar(Project &project, int bar, int step, PerfMove move);

// --- the file (PROJECT.BIN section 11) ----------------------------------------
//
//   1 byte   the layout, 0
//   1 byte   the bytes in one move record, 8 here; a reader takes the fields it knows from the
//            front and skips the rest, so a later field goes on the end of the record
//   2 bytes  the count (u16, little end first)
//   per move: entry, at (u16), kind, a, b, len (u16)
constexpr uint8_t kPerfLaneLayout = 0;
constexpr uint32_t kPerfLaneRecordBytes = 8;
constexpr uint32_t kPerfLaneHeadBytes = 4;
constexpr uint32_t kPerfLaneMaxBytes = kPerfLaneHeadBytes + uint32_t(kPerfLaneMoves) * kPerfLaneRecordBytes;

// The section's size for this lane: 0 when it has no move (and then it is not written).
uint32_t perf_lane_bytes(const PerfLane &lane);
// Writes the section into `out`, which holds at least perf_lane_bytes(lane). Returns the bytes.
uint32_t perf_lane_write(const PerfLane &lane, uint8_t *out);
// Reads a section of `size` bytes. A layout this build does not know reads as no moves; an
// invalid move is dropped and the rest load, sorted. False when the section is too short for
// what it declares (damage).
bool perf_lane_read(PerfLane &lane, const uint8_t *in, uint32_t size);

// --- a ramp ------------------------------------------------------------------
//
// A control from `from` to `to` over `length` ticks, one value a tick. The rate is worked out
// once, at the start, because this chip has no integer divide and a tick comes every 2 ms at
// 300 BPM (the scene morph's section ride does the same, app/engine.cpp).
struct MoveRamp {
    bool on = false;
    int16_t from = 0;
    int16_t to = 0;
    uint32_t start = 0;
    uint32_t length = 1;
    int32_t rate = 0;      // 1/65536 of a unit a tick
};

void move_ramp_start(MoveRamp &ramp, int from, int to, uint32_t length_ticks, uint32_t tick);
// The value at `tick`; at or past the end it is `to` exactly and the ramp is off.
int move_ramp_at(MoveRamp &ramp, uint32_t tick);

}  // namespace strata
