#include "prep.hpp"

#include "project.hpp"

namespace strata {

namespace {

int mono(const PrepPcm &pcm, uint32_t frame) {
    const int16_t *f = pcm.data + (pcm.channels == 2 ? 2 * frame : frame);
    return pcm.channels == 2 ? int(f[0]) + int(f[1]) : int(f[0]);
}

int level(const PrepPcm &pcm, uint32_t frame) {
    const int16_t *f = pcm.data + (pcm.channels == 2 ? 2 * frame : frame);
    const int l = f[0] < 0 ? -int(f[0]) : int(f[0]);
    if (pcm.channels != 2) return l;
    const int r = f[1] < 0 ? -int(f[1]) : int(f[1]);
    return l > r ? l : r;
}

bool usable(const PrepPcm &pcm) {
    return pcm.data != nullptr && pcm.frames > 0 && (pcm.channels == 1 || pcm.channels == 2);
}

bool crosses(const PrepPcm &pcm, uint32_t i) {
    const int a = mono(pcm, i);
    if (a == 0) return true;
    if (i + 1 >= pcm.frames) return false;
    const int b = mono(pcm, i + 1);
    return (a > 0 && b < 0) || (a < 0 && b > 0);     // b == 0 is its own frame's crossing
}

}  // namespace

uint32_t prep_snap_zero(const PrepPcm &pcm, uint32_t at) {
    if (!usable(pcm) || at >= pcm.frames) return at;
    for (uint32_t d = 0; d <= kPrepSnapFrames; d++) {
        if (d <= at && crosses(pcm, at - d)) return at - d;
        if (d > 0 && at + d < pcm.frames && crosses(pcm, at + d)) return at + d;
    }
    return at;
}

uint32_t prep_first_sound(const PrepPcm &pcm, uint32_t from, uint32_t to) {
    if (!usable(pcm)) return to;
    const uint32_t end = to < pcm.frames ? to : pcm.frames;
    for (uint32_t i = from; i < end; i++) {
        if (level(pcm, i) > kPrepSilence) return i;
    }
    return to;
}

uint32_t prep_last_sound(const PrepPcm &pcm, uint32_t from, uint32_t to) {
    if (!usable(pcm)) return from;
    uint32_t i = to < pcm.frames ? to : pcm.frames;
    while (i > from) {
        i--;
        if (level(pcm, i) > kPrepSilence) return i + 1;
    }
    return from;
}

void PrepPeak::begin(uint32_t from, uint32_t to) {
    at_ = from;
    to_ = to > from ? to : from;
    peak_ = 0;
}

bool PrepPeak::step(const PrepPcm &pcm) {
    if (!usable(pcm)) {
        at_ = to_;
        return true;
    }
    if (to_ > pcm.frames) to_ = pcm.frames > at_ ? pcm.frames : at_;
    const uint32_t stop = to_ - at_ > kFramesPerStep ? at_ + kFramesPerStep : to_;
    int peak = peak_;
    for (uint32_t i = at_; i < stop; i++) {
        const int l = level(pcm, i);
        peak = l > peak ? l : peak;
    }
    peak_ = peak;
    at_ = stop;
    return done();
}

uint8_t prep_norm_gain(int peak, int target_half_db) {
    if (peak <= 0) return 0;
    // The target as a sample value, and each half dB as a factor: no log, no pow (no libm).
    constexpr float kHalfDbUp = 1.0592537f;       // 10^(0.5 / 20)
    constexpr float kHalfDbDown = 0.9440609f;     // 10^(-0.5 / 20)
    float target = 32768.0f;
    for (int i = 0; i > target_half_db && i > -2 * 96; i--) target *= kHalfDbDown;
    float level = float(peak);
    int steps = 0;
    while (steps < kZoneGainMax && level * kHalfDbUp <= target) {
        level *= kHalfDbUp;
        steps++;
    }
    return uint8_t(steps);
}

PrepView prep_view(uint32_t file_frames, int zoom, uint32_t focus, int columns) {
    PrepView view;
    if (columns < 1) columns = 1;
    const uint32_t factor = prep_zoom_factor(zoom);
    uint32_t frames = file_frames / factor;
    if (frames < uint32_t(columns)) frames = file_frames < uint32_t(columns) ? file_frames
                                                                            : uint32_t(columns);
    const uint32_t half = frames / 2;
    uint32_t first = focus > half ? focus - half : 0;
    if (first + frames > file_frames) first = file_frames - frames;
    view.first = first;
    view.frames = frames;
    view.per_column = frames / uint32_t(columns);
    if (view.per_column < 1) view.per_column = 1;
    return view;
}

void prep_columns(const PrepPcm &pcm, const PrepView &view, int columns, int8_t *lo, int8_t *hi) {
    for (int x = 0; x < columns; x++) {
        lo[x] = 0;
        hi[x] = 0;
    }
    if (!usable(pcm)) return;
    const uint32_t per = view.per_column;
    const uint32_t stride = per > kPrepColumnReads ? per / kPrepColumnReads : 1u;
    uint32_t first = view.first;
    for (int x = 0; x < columns; x++, first += per) {
        if (first >= pcm.frames) break;
        const uint32_t end = first + per < pcm.frames ? first + per : pcm.frames;
        int low = 32767, high = -32768;
        for (uint32_t i = first; i < end; i += stride) {
            const int v = pcm.channels == 2 ? mono(pcm, i) >> 1 : mono(pcm, i);
            low = v < low ? v : low;
            high = v > high ? v : high;
        }
        lo[x] = int8_t(low >> 8);
        hi[x] = int8_t(high >> 8);
    }
}

uint32_t prep_move(const PrepPcm &pcm, const PrepView &view, uint32_t at, int detents, bool snap) {
    const uint32_t step = view.per_column;
    const uint32_t limit = pcm.frames;
    uint32_t to = at;
    if (detents < 0) {
        const uint32_t back = uint32_t(-detents) * step;
        to = back > at ? 0 : at - back;
    } else if (detents > 0) {
        const uint32_t ahead = uint32_t(detents) * step;
        to = ahead > limit - (at < limit ? at : limit) ? limit : at + ahead;
    }
    if (to > limit) to = limit;
    if (!snap || to == at) return to;
    const uint32_t snapped = prep_snap_zero(pcm, to);
    // A snap never undoes the turn: one that lands back on (or behind) the old place keeps the
    // unsnapped frame, so a slow turn at a deep zoom still moves.
    if ((detents > 0 && snapped <= at) || (detents < 0 && snapped >= at)) return to;
    return snapped;
}

}  // namespace strata
