// LOUD: one knob for the master's loudness (the second review's proposal 12, from 2026-11-29's
// "one LOUD macro"). It moves four master bytes together along one tuned curve:
//
//     PSH  the push into the soft clip and the limiter      (MasterField::push)
//     CLP  the soft clipper's drive                         (MasterField::clip)
//     MNO  the lows in mono                                 (MasterField::mono_low)
//     GLU  the drum bus's glue under the kick               (MasterField::drum_glue)
//
// The four bytes stay the truth, on their own pages, in PROJECT.BIN as they always were. LOUD
// stores nothing: its position is read back from them (loud_position), and a byte moved by hand
// takes the four off the curve, which MIXER shows as OWN until LOUD is turned again. So a file
// from any build opens and sounds the same, and a project's own master is never overwritten
// until the knob is touched.
//
// The factory master (core/factory.cpp: PSH 40, CLP 16, MNO 60, GLU 40) is a point on the curve,
// LOUD 40, so the demo opens on it. A new project (all four 0) is LOUD 0, OFF.
//
// Here rather than in dsp/ so it is host-tested without Enaga (core/ never includes it).
#pragma once

#include <cstdint>

namespace strata {

// dsp/buses.hpp's MasterField indices, which core/ cannot include (tests/test_loud.cpp checks
// them against the enum).
constexpr int kLoudPushField = 7;
constexpr int kLoudClipField = 8;
constexpr int kLoudMonoField = 9;
constexpr int kLoudGlueField = 12;

constexpr int kLoudMax = 127;
constexpr int kLoudFactory = 40;     // core/factory.cpp's master
constexpr int kLoudClick = 2;        // one detent, as a master knob's (kMasterFieldClick)

struct LoudBytes {
    uint8_t push, clip, mono, glue;
};

// The four bytes at a LOUD position, 0..kLoudMax (clamped).
LoudBytes loud_curve(int position);

// Writes loud_curve(position) into a ProjectSettings::master array.
void loud_apply(uint8_t *master, int position);

// The position whose curve the master's four bytes are exactly, or -1 when they are off it (one
// was turned on its own page).
int loud_position(const uint8_t *master);

// Where a turn of LOUD starts from: loud_position, or, off the curve, the position of the
// master's own PSH, so the first click lands near the level the master already has.
int loud_start(const uint8_t *master);

}  // namespace strata
