#include "loud.hpp"

namespace strata {

namespace {

// The curve, as corners joined by straight lines. PSH is the position itself (0 to +12 dB), so
// every position has its own PSH and loud_position reads one back without a search. The other
// three come in early and climb slower:
//   - MNO, the lows in mono under about 85 Hz, is on by LOUD 16 and stays there: it makes room
//     rather than level, and a club wants it from the first click.
//   - CLP holds the peaks the push makes, and climbs slowest: it brings its drive back down, so
//     a hard CLP spends the headroom PSH made (CLP 72 at the top gave -9 LUFS with the peaks at
//     -6 dB; CLP 32 gives -7.2 with them at -2.7).
//   - GLU follows PSH up to the factory's point and climbs slower above it, because a hard glue
//     on top of a hard clip pumps.
// Measured on A01 by host render (docs/DESIGN_NOTES.md, "LOUD").
struct Corner {
    uint8_t at, clip, mono, glue;
};
constexpr Corner kCorners[] = {
    {0, 0, 0, 0},
    {16, 4, 60, 12},
    {40, 16, 60, 40},
    {80, 24, 64, 56},
    {127, 32, 70, 72},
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

}  // namespace

LoudBytes loud_curve(int position) {
    const int p = clamp_position(position);
    int i = 0;
    while (i + 2 < kCornerCount && p > kCorners[i + 1].at) i++;
    const Corner &a = kCorners[i];
    const Corner &b = kCorners[i + 1];
    LoudBytes out;
    out.push = uint8_t(p);
    out.clip = between(p, a.at, b.at, a.clip, b.clip);
    out.mono = between(p, a.at, b.at, a.mono, b.mono);
    out.glue = between(p, a.at, b.at, a.glue, b.glue);
    return out;
}

void loud_apply(uint8_t *master, int position) {
    const LoudBytes bytes = loud_curve(position);
    master[kLoudPushField] = bytes.push;
    master[kLoudClipField] = bytes.clip;
    master[kLoudMonoField] = bytes.mono;
    master[kLoudGlueField] = bytes.glue;
}

int loud_position(const uint8_t *master) {
    const int p = master[kLoudPushField];
    if (p > kLoudMax) return -1;
    const LoudBytes bytes = loud_curve(p);
    return bytes.clip == master[kLoudClipField] && bytes.mono == master[kLoudMonoField] &&
                   bytes.glue == master[kLoudGlueField]
               ? p
               : -1;
}

int loud_start(const uint8_t *master) {
    const int exact = loud_position(master);
    return exact >= 0 ? exact : clamp_position(master[kLoudPushField]);
}

}  // namespace strata
