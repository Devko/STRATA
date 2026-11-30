// PREP's TRIM page, the kit-side half (docs/DESIGN_NOTES.md, "Prep"): where START and END land,
// what NORM sets GAIN to, and which frames a zoomed view shows. Plain data in, plain data out:
// the screen (app/ui_prep.hpp) reads the PCM the loader put in the pool and writes the zone
// record, which the sampler already plays (core/zones.hpp, zone_window; GAIN in its level).
//
// The PCM is the pool's: int16, interleaved, 1 or 2 channels, `frames` frames per channel, at
// 48 kHz. A stereo frame is judged by L + R, the mono sum, so a zero crossing is where the sum
// changes sign and a frame's level is the larger of |L| and |R|.
//
// Main context only. Integer only except prep_norm_gain, no divide in a loop, no allocation.
#pragma once

#include <cstdint>

#include "onsets.hpp"
#include "project.hpp"

namespace strata {

// START and END snap to the nearest zero crossing within this many frames (1 ms at 48 kHz).
constexpr uint32_t kPrepSnapFrames = 48;

// TRIM's silence floor: -50 dBFS of int16 full scale (32768 x 10^(-50/20) = 103.6).
constexpr int kPrepSilence = 104;

// NORM's target, in half dB below full scale: -1 dBFS.
constexpr int kPrepNormTargetHalfDb = -2;

// The ZOOM steps: the whole file, then x4 to x256 around the last marker moved.
constexpr int kPrepZooms = 5;
constexpr uint32_t prep_zoom_factor(int zoom) {
    return zoom <= 0 ? 1u : zoom == 1 ? 4u : zoom == 2 ? 16u : zoom == 3 ? 64u : 256u;
}

struct PrepPcm {
    const int16_t *data = nullptr;
    uint32_t frames = 0;
    int channels = 1;            // 1 or 2
};

// The frame nearest `at` within kPrepSnapFrames where the signal crosses zero: the first frame of
// the pair whose mono sums differ in sign, or a frame that is exactly 0. `at` itself when there
// is none (a DC offset, a square wave's flat top) or no PCM. Ties go to the earlier frame.
uint32_t prep_snap_zero(const PrepPcm &pcm, uint32_t at);

// The first frame in [from, to) louder than kPrepSilence, or `to` when none is.
uint32_t prep_first_sound(const PrepPcm &pcm, uint32_t from, uint32_t to);

// One past the last frame in [from, to) louder than kPrepSilence, or `from` when none is: an END
// that keeps the whole tail of the last sound.
uint32_t prep_last_sound(const PrepPcm &pcm, uint32_t from, uint32_t to);

// The exact peak of [from, to), a slice per main-loop pass: begin(), then step() until it says
// done. A quiet take needs the exact sample, not the overview's 8-bit columns.
class PrepPeak {
public:
    static constexpr uint32_t kFramesPerStep = 48000;   // a second of PCM a pass

    void begin(uint32_t from, uint32_t to);
    // True once the whole range has been read; peak() is then |the loudest sample|, 0-32768.
    bool step(const PrepPcm &pcm);
    bool done() const { return at_ >= to_; }
    int peak() const { return peak_; }

private:
    uint32_t at_ = 0;
    uint32_t to_ = 0;
    int peak_ = 0;
};

// The GAIN (x 0.5 dB, 0..kZoneGainMax) that brings `peak` as close to `target_half_db` (half dB
// relative to full scale, 0 or below) as it can without passing it. 0 for silence (nothing to
// bring up) and for a window already at or over the target: NORM never cuts.
uint8_t prep_norm_gain(int peak, int target_half_db);

// The frames a view of `columns` columns shows at `zoom`: the whole file at zoom 0, otherwise
// file/factor frames centred on `focus` and kept inside the file. `per_column` is at least 1.
struct PrepView {
    uint32_t first = 0;
    uint32_t frames = 0;
    uint32_t per_column = 1;
};
PrepView prep_view(uint32_t file_frames, int zoom, uint32_t focus, int columns);

// The waveform of `view` as `columns` columns of the mono sum's lowest and highest value, scaled
// to int8 (a sample >> 8, the sum halved): what the screen draws. A column reads at most
// kPrepColumnReads frames, evenly spaced, so a whole 30 s take costs a few thousand reads, not a
// million; a column past the file is 0, 0.
constexpr uint32_t kPrepColumnReads = 64;
void prep_columns(const PrepPcm &pcm, const PrepView &view, int columns, int8_t *lo, int8_t *hi);

// A marker turned `detents` (negative: earlier) by one column of `view` each, kept in
// [0, file_frames]. `snap` moves it on to the nearest zero crossing; FUNC turns without.
uint32_t prep_move(const PrepPcm &pcm, const PrepView &view, uint32_t at, int detents, bool snap);

// --- PREP's SLICE page: SLC MAN's points (KitTrack::slice_man) ---------------------------------

// SLC's slice count from its byte, as the sampler reads it (dsp/sample.cpp, prepare): 1 to 16.
int prep_slc_count(uint8_t value);

// The cuts a slice mode makes in the window [first, end), ascending, without `first` itself:
// what the track slices at now, and where MAN starts from. EQUAL: SLC's even cuts. AUTO: the
// found hits ranked under SLC - 1 inside the window (none: the even cuts, as the sampler falls
// back). MAN: the points inside the window. At most kSliceManMax; returns how many.
int prep_slice_cuts(uint8_t mode, uint32_t first, uint32_t end, int slc, const SlicePoints &hits,
                    const KitSliceMan &man, uint32_t *out);

// `at` added in place, the points kept ascending: its index, or -1 when MAN is full or a point
// is already there.
int prep_slice_add(KitSliceMan &man, uint32_t at);

// The point at `index` taken out, the rest closing up. False past the last.
bool prep_slice_remove(KitSliceMan &man, int index);

// Where the point at `index` may go: strictly between its neighbours (the window's ends for the
// first and last), so the points stay ascending and no slice is empty.
uint32_t prep_slice_clamp(const KitSliceMan &man, int index, uint32_t at, uint32_t first,
                          uint32_t end);

// The found hit nearest `at`, in `hit`; false when the file has none.
bool prep_nearest_hit(const SlicePoints &hits, uint32_t at, uint32_t &hit);

// --- PREP's WRITE page: START..END with GAIN into a new file ------------------------------------

// The new file's name: the source's stem with "-E<n>" and ".WAV" (KICK.WAV, 1: KICK-E1.WAV). A
// stem already ending "-E<digits>" loses it first, so a second WRITE gives KICK-E2, not
// KICK-E1-E1. The stem is cut to fit `max_chars`; false when not even one character would.
bool prep_write_name(const char *source, int n, int max_chars, char *out, int out_bytes);

// `frames` frames of `pcm` from `from`, times `gain`, as little-endian int16 into `out`
// (frames x channels x 2 bytes), rounded and clamped. A gain of exactly 1 copies bit for bit.
// Returns the bytes written. The caller keeps from + frames inside the PCM.
uint32_t prep_render(const PrepPcm &pcm, uint32_t from, uint32_t frames, float gain, uint8_t *out);

// SLC MAN's points for the written file: shifted back by `start`, those outside (start, end)
// dropped, the length the new file's.
void prep_slices_after_write(KitSliceMan &man, uint32_t start, uint32_t end);

}  // namespace strata
