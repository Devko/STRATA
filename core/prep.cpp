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

// --- SLICE ---------------------------------------------------------------------------------

int prep_slc_count(uint8_t value) {
    const int v = value > 127 ? 127 : int(value);
    return 1 + (v * 15 + 63) / 127;
}

int prep_slice_cuts(uint8_t mode, uint32_t first, uint32_t end, int slc, const SlicePoints &hits,
                    const KitSliceMan &man, uint32_t *out) {
    if (end <= first) return 0;
    int n = 0;
    if (mode == kSliceMan) {
        const int count = man.count > kSliceManMax ? kSliceManMax : int(man.count);
        for (int i = 0; i < count; i++) {
            if (man.at[i] > first && man.at[i] < end) out[n++] = man.at[i];
        }
        return n;
    }
    const int slices = slc < 1 ? 1 : (slc > kSliceManMax + 1 ? kSliceManMax + 1 : slc);
    if (mode == kSliceAuto && slices > 1) {
        const int count = hits.count > SlicePoints::kMax ? 0 : int(hits.count);
        for (int i = 0; i < count && n < kSliceManMax; i++) {
            if (int(hits.rank[i]) >= slices - 1) continue;
            if (hits.at[i] > first && hits.at[i] < end) out[n++] = hits.at[i];
        }
        if (n > 0) return n;
    }
    const uint64_t span = uint64_t(end - first);
    for (int i = 1; i < slices; i++) {
        // A divide per cut on the main context, at most fifteen of them.
        const uint32_t at = first + uint32_t(span * uint64_t(i) / uint64_t(slices));
        if (at > first && at < end && (n == 0 || at > out[n - 1])) out[n++] = at;
    }
    return n;
}

int prep_slice_add(KitSliceMan &man, uint32_t at) {
    int count = man.count > kSliceManMax ? kSliceManMax : int(man.count);
    if (count >= kSliceManMax) return -1;
    int index = 0;
    while (index < count && man.at[index] < at) index++;
    if (index < count && man.at[index] == at) return -1;
    for (int i = count; i > index; i--) man.at[i] = man.at[i - 1];
    man.at[index] = at;
    man.count = uint8_t(count + 1);
    return index;
}

bool prep_slice_remove(KitSliceMan &man, int index) {
    const int count = man.count > kSliceManMax ? kSliceManMax : int(man.count);
    if (index < 0 || index >= count) return false;
    for (int i = index; i + 1 < count; i++) man.at[i] = man.at[i + 1];
    man.at[count - 1] = 0;
    man.count = uint8_t(count - 1);
    return true;
}

uint32_t prep_slice_clamp(const KitSliceMan &man, int index, uint32_t at, uint32_t first,
                          uint32_t end) {
    const int count = man.count > kSliceManMax ? kSliceManMax : int(man.count);
    const uint32_t lo = index > 0 && index - 1 < count ? man.at[index - 1] : first;
    const uint32_t hi = index + 1 < count ? man.at[index + 1] : end;
    if (hi <= lo + 1) return index < count ? man.at[index] : lo;   // no room: it stays
    if (at <= lo) return lo + 1;
    if (at >= hi) return hi - 1;
    return at;
}

bool prep_nearest_hit(const SlicePoints &hits, uint32_t at, uint32_t &hit) {
    const int count = hits.count > SlicePoints::kMax ? 0 : int(hits.count);
    bool found = false;
    uint32_t best = 0;
    for (int i = 0; i < count; i++) {
        const uint32_t d = hits.at[i] > at ? hits.at[i] - at : at - hits.at[i];
        if (!found || d < best) {
            best = d;
            hit = hits.at[i];
            found = true;
        }
    }
    return found;
}

// --- WRITE -------------------------------------------------------------------------------

bool prep_write_name(const char *source, int n, int max_chars, char *out, int out_bytes) {
    const char *leaf = source;
    for (const char *p = source; *p != '\0'; p++) {
        if (*p == '/') leaf = p + 1;
    }
    int total = 0;
    while (leaf[total] != '\0') total++;
    int stem = total;
    for (int i = 0; i < total; i++) {
        if (leaf[i] == '.') stem = i;
    }
    if (total - stem > 5) stem = total;
    // An earlier WRITE's "-E<digits>" comes off.
    int digits = 0;
    while (digits < stem && leaf[stem - 1 - digits] >= '0' && leaf[stem - 1 - digits] <= '9') {
        digits++;
    }
    if (digits > 0 && stem - digits >= 3 && (leaf[stem - digits - 1] == 'E' ||
                                             leaf[stem - digits - 1] == 'e') &&
        leaf[stem - digits - 2] == '-') {
        stem -= digits + 2;
    }

    char tail[8];
    int tail_n = 0;
    tail[tail_n++] = '-';
    tail[tail_n++] = 'E';
    char num[4];
    int d = 0;
    int v = n < 1 ? 1 : (n > 999 ? 999 : n);
    while (v > 0 && d < 4) {
        num[d++] = char('0' + v % 10);
        v /= 10;
    }
    while (d > 0) tail[tail_n++] = num[--d];
    const char ext[] = ".WAV";
    const int ext_n = 4;

    const int room = max_chars < out_bytes - 1 ? max_chars : out_bytes - 1;
    if (stem + tail_n + ext_n > room) stem = room - tail_n - ext_n;
    if (stem < 1) return false;
    int o = 0;
    for (int i = 0; i < stem; i++) out[o++] = leaf[i];
    for (int i = 0; i < tail_n; i++) out[o++] = tail[i];
    for (int i = 0; i < ext_n; i++) out[o++] = ext[i];
    out[o] = '\0';
    return true;
}

uint32_t prep_render(const PrepPcm &pcm, uint32_t from, uint32_t frames, float gain, uint8_t *out) {
    if (pcm.data == nullptr || from >= pcm.frames) return 0;
    if (frames > pcm.frames - from) frames = pcm.frames - from;
    const int channels = pcm.channels == 2 ? 2 : 1;
    const uint32_t count = frames * uint32_t(channels);
    const int16_t *in = pcm.data + size_t(from) * size_t(channels);
    const bool unity = gain == 1.0f;
    for (uint32_t i = 0; i < count; i++) {
        int32_t v = in[i];
        if (!unity) {
            const float scaled = float(v) * gain;
            const float rounded = scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f;
            v = rounded >= 32767.0f ? 32767 : (rounded <= -32768.0f ? -32768 : int32_t(rounded));
        }
        const uint16_t u = uint16_t(int16_t(v));
        out[2 * i] = uint8_t(u & 0xFFu);
        out[2 * i + 1] = uint8_t(u >> 8);
    }
    return count * 2u;
}

void prep_slices_after_write(KitSliceMan &man, uint32_t start, uint32_t end) {
    const int count = man.count > kSliceManMax ? kSliceManMax : int(man.count);
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (man.at[i] > start && man.at[i] < end) man.at[n++] = man.at[i] - start;
    }
    for (int i = n; i < kSliceManMax; i++) man.at[i] = 0;
    man.count = uint8_t(n);
    man.file_frames = end > start ? end - start : 0u;
}

}  // namespace strata
