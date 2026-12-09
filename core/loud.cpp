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

constexpr uint8_t between(int position, int at0, int at1, int v0, int v1) {
    const int span = at1 - at0;
    return uint8_t(v0 + ((v1 - v0) * (position - at0) * 2 + span) / (2 * span));
}

constexpr int clamp_position(int position) {
    return position < 0 ? 0 : (position > kLoudMax ? kLoudMax : position);
}

// Every position's four bytes, worked out by the compiler. The set_loud command reads them in the
// audio context (app/engine.cpp), where working them out at run time cost too much: a turn from
// off the curve searched all 128 positions, four integer divisions each, which the C674x does in
// software (scenario_loud's peak rose 6.8 points with cl6x).
struct Curve {
    LoudBytes at[kLoudMax + 1];
};

constexpr Curve make_curve(const Corner *corners) {
    Curve curve{};
    int i = 0;
    for (int p = 0; p <= kLoudMax; p++) {
        while (i + 2 < kCornerCount && p > corners[i + 1].at) i++;
        const Corner &a = corners[i];
        const Corner &b = corners[i + 1];
        curve.at[p].push = between(p, a.at, b.at, a.push, b.push);
        curve.at[p].clip = between(p, a.at, b.at, a.clip, b.clip);
        curve.at[p].mono = between(p, a.at, b.at, a.mono, b.mono);
        curve.at[p].glue = between(p, a.at, b.at, a.glue, b.glue);
    }
    return curve;
}

constexpr Curve kCurve = make_curve(kCorners);
constexpr Curve kCurveBefore = make_curve(kCornersBefore);

// PSH never falls as the position rises, on either curve, so a search can stop at the first
// position that pushes harder than the master.
constexpr bool push_rises(const Curve &curve) {
    for (int p = 1; p <= kLoudMax; p++) {
        if (curve.at[p].push < curve.at[p - 1].push) return false;
    }
    return true;
}
static_assert(push_rises(kCurve) && push_rises(kCurveBefore), "PSH rises with the position");

// The first position of `curve` whose bytes the master's four are, or -1.
int position_on(const Curve &curve, const uint8_t *master) {
    const uint8_t push = master[kLoudPushField];
    for (int p = 0; p <= kLoudMax && curve.at[p].push <= push; p++) {
        const LoudBytes &bytes = curve.at[p];
        if (bytes.push == push && bytes.clip == master[kLoudClipField] &&
            bytes.mono == master[kLoudMonoField] && bytes.glue == master[kLoudGlueField]) {
            return p;
        }
    }
    return -1;
}

}  // namespace

LoudBytes loud_curve(int position) { return kCurve.at[clamp_position(position)]; }

void loud_apply(uint8_t *master, int position) {
    const LoudBytes bytes = loud_curve(position);
    master[kLoudPushField] = bytes.push;
    master[kLoudClipField] = bytes.clip;
    master[kLoudMonoField] = bytes.mono;
    master[kLoudGlueField] = bytes.glue;
}

int loud_position(const uint8_t *master) { return position_on(kCurve, master); }

int loud_start(const uint8_t *master) {
    const int exact = loud_position(master);
    if (exact >= 0) return exact;
    // Off the curve: the first position that pushes as hard as the master's own PSH.
    for (int p = 0; p <= kLoudMax; p++) {
        if (kCurve.at[p].push >= master[kLoudPushField]) return p;
    }
    return kLoudMax;
}

void loud_migrate_clip_ceiling(uint8_t *master) {
    const int before = position_on(kCurveBefore, master);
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
