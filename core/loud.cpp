#include "loud.hpp"

namespace strata {

namespace {

// The curve, as corners joined by straight lines. CLP climbs slowest and MNO comes in first:
//   - MNO, the lows in mono under about 85 Hz, is on by LOUD 16 and stays there: it makes room
//     rather than level, and a club wants it from the first click.
//   - CLP drives the mix into a curve whose ceiling is full scale (2026-12-09), so it adds level
//     of its own, and PSH climbs slower than the position to keep each point as loud as before:
//     at the top PSH 77 and CLP 32 give -6.9 LUFS on A01 with the peaks at the limiter and a
//     crest of 8.3 dB, where the old CLP's ceiling of -3 dB took PSH 127 to it and left 5.7 dB.
//   - GLU follows the position up to the factory's point and climbs slower above it, because a
//     hard glue on top of a hard clip pumps.
// Measured on A01 by host render (docs/DESIGN_NOTES.md, "LOUD").
struct Corner {
    uint8_t at, push, clip, mono, glue;
};
constexpr Corner kCorners[] = {
    {0, 0, 0, 0, 0},
    {16, 16, 4, 60, 12},
    {40, 20, 16, 60, 40},
    {80, 48, 24, 64, 56},
    {127, 77, 32, 70, 72},
};
// The curve before CLP's fixed ceiling, when PSH was the position itself: what a file from before
// it holds (loud_migrate_clip_ceiling).
constexpr Corner kCornersBefore[] = {
    {0, 0, 0, 0, 0},
    {16, 16, 4, 60, 12},
    {40, 40, 16, 60, 40},
    {80, 80, 24, 64, 56},
    {127, 127, 32, 70, 72},
};
constexpr int kCornerCount = int(sizeof(kCorners) / sizeof(kCorners[0]));
static_assert(kCorners[kCornerCount - 1].at == kLoudMax, "the curve ends at the top");

uint8_t between(int position, int at0, int at1, int v0, int v1) {
    const int span = at1 - at0;
    return uint8_t(v0 + ((v1 - v0) * (position - at0) * 2 + span) / (2 * span));
}

int clamp_position(int position) {
    return position < 0 ? 0 : (position > kLoudMax ? kLoudMax : position);
}

LoudBytes curve_of(const Corner *corners, int position) {
    const int p = clamp_position(position);
    int i = 0;
    while (i + 2 < kCornerCount && p > corners[i + 1].at) i++;
    const Corner &a = corners[i];
    const Corner &b = corners[i + 1];
    LoudBytes out;
    out.push = between(p, a.at, b.at, a.push, b.push);
    out.clip = between(p, a.at, b.at, a.clip, b.clip);
    out.mono = between(p, a.at, b.at, a.mono, b.mono);
    out.glue = between(p, a.at, b.at, a.glue, b.glue);
    return out;
}

bool on(const LoudBytes &bytes, const uint8_t *master) {
    return bytes.push == master[kLoudPushField] && bytes.clip == master[kLoudClipField] &&
           bytes.mono == master[kLoudMonoField] && bytes.glue == master[kLoudGlueField];
}

// The first position of `corners` whose bytes the master's four are, or -1.
int position_on(const Corner *corners, const uint8_t *master) {
    for (int p = 0; p <= kLoudMax; p++) {
        if (on(curve_of(corners, p), master)) return p;
    }
    return -1;
}

}  // namespace

LoudBytes loud_curve(int position) { return curve_of(kCorners, position); }

void loud_apply(uint8_t *master, int position) {
    const LoudBytes bytes = loud_curve(position);
    master[kLoudPushField] = bytes.push;
    master[kLoudClipField] = bytes.clip;
    master[kLoudMonoField] = bytes.mono;
    master[kLoudGlueField] = bytes.glue;
}

int loud_position(const uint8_t *master) { return position_on(kCorners, master); }

int loud_start(const uint8_t *master) {
    const int exact = loud_position(master);
    if (exact >= 0) return exact;
    // Off the curve: the first position that pushes as hard as the master's own PSH.
    for (int p = 0; p <= kLoudMax; p++) {
        if (loud_curve(p).push >= master[kLoudPushField]) return p;
    }
    return kLoudMax;
}

void loud_migrate_clip_ceiling(uint8_t *master) {
    const int before = position_on(kCornersBefore, master);
    if (before >= 0) {
        loud_apply(master, before);
        return;
    }
    // Off the curve: CLP now adds its drive where it used to take it back, so PSH gives it back
    // (the two bytes are the same 12 dB scale, dsp/buses.cpp), and a quiet passage keeps its
    // level. Under that, PSH stops at 0 and the master comes out louder by the rest.
    const int push = int(master[kLoudPushField]) - int(master[kLoudClipField]);
    master[kLoudPushField] = uint8_t(push < 0 ? 0 : push);
}

}  // namespace strata
