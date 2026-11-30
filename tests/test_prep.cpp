// core/prep.hpp: PREP's TRIM page without the screen. Where a snapped marker lands, where the
// silence of a take ends, what NORM sets GAIN to, and which frames a zoomed view shows.
#include "check.hpp"

#include <cstring>

#include "prep.hpp"
#include "project.hpp"

using namespace strata;

namespace {

int16_t g_pcm[2 * 4096];

PrepPcm mono_pcm(uint32_t frames) {
    for (uint32_t i = 0; i < frames; i++) g_pcm[i] = 0;
    return PrepPcm{g_pcm, frames, 1};
}

// A ramp that crosses zero once, from -n to +n over 2n + 1 frames, starting at `at`.
void ramp_through_zero(uint32_t at, int n, int step) {
    for (int i = 0; i <= 2 * n; i++) g_pcm[at + uint32_t(i)] = int16_t((i - n) * step);
}

}  // namespace

TEST(prep_snap_finds_the_nearest_zero_crossing_within_a_millisecond) {
    PrepPcm pcm = mono_pcm(1000);
    for (uint32_t i = 0; i < 1000; i++) g_pcm[i] = 500;      // DC: nothing to snap to
    CHECK_EQ(int(prep_snap_zero(pcm, 400)), 400);
    // A sign change between 419 and 420: the first frame of the pair.
    for (uint32_t i = 420; i < 1000; i++) g_pcm[i] = -500;
    CHECK_EQ(int(prep_snap_zero(pcm, 400)), 419);
    CHECK_EQ(int(prep_snap_zero(pcm, 440)), 419);
    CHECK_EQ(int(prep_snap_zero(pcm, 419 + int(kPrepSnapFrames))), 419);
    // Past 1 ms it stays put.
    CHECK_EQ(int(prep_snap_zero(pcm, 419 + int(kPrepSnapFrames) + 1)), 419 + 49);
    // An exact zero is a crossing, and of two at the same distance the earlier wins.
    g_pcm[410] = 0;
    CHECK_EQ(int(prep_snap_zero(pcm, 414)), 410);
    g_pcm[418] = 0;
    CHECK_EQ(int(prep_snap_zero(pcm, 414)), 410);
    CHECK_EQ(int(prep_snap_zero(pcm, 415)), 418);
    // Out of range or no PCM: unchanged.
    CHECK_EQ(int(prep_snap_zero(pcm, 1000)), 1000);
    CHECK_EQ(int(prep_snap_zero(PrepPcm{}, 7)), 7);
}

TEST(prep_snap_judges_a_stereo_frame_by_its_mono_sum) {
    PrepPcm pcm{g_pcm, 100, 2};
    for (uint32_t i = 0; i < 100; i++) {
        g_pcm[2 * i] = int16_t(i < 50 ? 300 : -300);         // L crosses at 49/50
        g_pcm[2 * i + 1] = 1000;                             // R holds the sum above zero
    }
    CHECK_EQ(int(prep_snap_zero(pcm, 45)), 45);
    for (uint32_t i = 0; i < 100; i++) g_pcm[2 * i + 1] = int16_t(i < 60 ? 100 : -100);
    // The sum: 400 to 49, 200 to 59 (-300 + 100 = -200 from 50): it changes sign at 49/50.
    CHECK_EQ(int(prep_snap_zero(pcm, 45)), 49);
}

TEST(prep_finds_where_the_silence_of_a_take_ends_and_starts_again) {
    PrepPcm pcm = mono_pcm(2000);
    for (uint32_t i = 0; i < 2000; i++) g_pcm[i] = int16_t(i & 1 ? 60 : -60);   // hiss under -50
    CHECK_EQ(int(prep_first_sound(pcm, 0, 2000)), 2000);
    CHECK_EQ(int(prep_last_sound(pcm, 0, 2000)), 0);
    g_pcm[300] = int16_t(kPrepSilence + 1);
    g_pcm[1500] = int16_t(-kPrepSilence - 1);
    g_pcm[1200] = int16_t(kPrepSilence);                      // at the floor: still silence
    CHECK_EQ(int(prep_first_sound(pcm, 0, 2000)), 300);
    CHECK_EQ(int(prep_last_sound(pcm, 0, 2000)), 1501);
    // Inside a window only.
    CHECK_EQ(int(prep_first_sound(pcm, 301, 1400)), 1400);
    CHECK_EQ(int(prep_last_sound(pcm, 0, 1500)), 301);
    // A range past the file reads only the file.
    CHECK_EQ(int(prep_last_sound(pcm, 0, 9000)), 1501);
}

TEST(prep_peak_reads_the_exact_peak_a_slice_at_a_time) {
    PrepPcm pcm = mono_pcm(4096);
    g_pcm[100] = 900;
    g_pcm[4000] = -32768;
    PrepPeak peak;
    peak.begin(0, 3000);
    while (!peak.step(pcm)) {
    }
    CHECK_EQ(peak.peak(), 900);
    peak.begin(0, 4096);
    int passes = 0;
    while (!peak.step(pcm)) passes++;
    CHECK_EQ(peak.peak(), 32768);
    CHECK_EQ(passes, 0);                      // 4096 frames is one pass
    peak.begin(5, 5);
    CHECK(peak.done());
    CHECK_EQ(peak.peak(), 0);
}

TEST(prep_norm_brings_the_peak_to_the_target_without_passing_it) {
    // Full scale needs nothing, and NORM never cuts a window already over the target.
    CHECK_EQ(int(prep_norm_gain(32768, kPrepNormTargetHalfDb)), 0);
    CHECK_EQ(int(prep_norm_gain(32000, kPrepNormTargetHalfDb)), 0);
    CHECK_EQ(int(prep_norm_gain(0, kPrepNormTargetHalfDb)), 0);
    // Half scale is -6.02 dB: 5.02 dB to -1 dBFS, 10 half-dB steps (5.0 dB), 6.0 dB to 0 dBFS.
    CHECK_EQ(int(prep_norm_gain(16384, -2)), 10);
    CHECK_EQ(int(prep_norm_gain(16384, 0)), 12);
    // Just under -40 dBFS to -1 dBFS: 39 dB, 78 steps.
    CHECK_EQ(int(prep_norm_gain(327, -2)), 78);
    CHECK_EQ(int(prep_norm_gain(328, -2)), 77);     // a hair over -40 dBFS
    // Very quiet: GAIN tops out.
    CHECK_EQ(int(prep_norm_gain(3, -2)), int(kZoneGainMax));
    // Never past the target, whatever the peak under it.
    for (int peak = 1; peak <= 29204; peak += 97) {
        const int steps = prep_norm_gain(peak, -2);
        float level = float(peak);
        for (int i = 0; i < steps; i++) level *= 1.0592537f;
        CHECK(level <= 32768.0f * 0.8912509f * 1.0001f);
        // ...and less than half a dB under it, unless GAIN topped out.
        CHECK(steps == kZoneGainMax || level * 1.0592537f > 32768.0f * 0.8912509f * 0.9999f);
    }
}

TEST(prep_view_zooms_around_the_marker_and_stays_in_the_file) {
    PrepView v = prep_view(48000, 0, 30000, 128);
    CHECK_EQ(int(v.first), 0);
    CHECK_EQ(int(v.frames), 48000);
    CHECK_EQ(int(v.per_column), 375);
    v = prep_view(48000, 1, 30000, 128);
    CHECK_EQ(int(v.frames), 12000);
    CHECK_EQ(int(v.first), 24000);
    v = prep_view(48000, 2, 47000, 128);               // near the end: held inside
    CHECK_EQ(int(v.frames), 3000);
    CHECK_EQ(int(v.first), 45000);
    v = prep_view(48000, 4, 0, 128);
    CHECK_EQ(int(v.first), 0);
    CHECK_EQ(int(v.frames), 187);
    CHECK_EQ(int(v.per_column), 1);
    v = prep_view(100, 4, 50, 128);                    // smaller than the screen
    CHECK_EQ(int(v.first), 0);
    CHECK_EQ(int(v.frames), 100);
    CHECK_EQ(int(v.per_column), 1);
    v = prep_view(0, 0, 0, 128);
    CHECK_EQ(int(v.frames), 0);
    CHECK_EQ(int(v.per_column), 1);
}

TEST(prep_move_turns_a_column_a_detent_and_snaps_without_turning_back) {
    PrepPcm pcm = mono_pcm(4096);
    for (uint32_t i = 0; i < 4096; i++) g_pcm[i] = 1000;
    const PrepView view = prep_view(4096, 0, 0, 128);        // 32 frames a column
    CHECK_EQ(int(view.per_column), 32);
    CHECK_EQ(int(prep_move(pcm, view, 100, 1, true)), 132);
    CHECK_EQ(int(prep_move(pcm, view, 100, -2, true)), 36);
    CHECK_EQ(int(prep_move(pcm, view, 10, -1, true)), 0);
    CHECK_EQ(int(prep_move(pcm, view, 4090, 3, true)), 4096);
    // A crossing near the new place pulls it there...
    for (uint32_t i = 0; i < 140; i++) g_pcm[i] = -1000;
    ramp_through_zero(140, 4, 100);                          // zero at 144, and no other
    CHECK_EQ(int(prep_move(pcm, view, 100, 1, true)), 144);
    CHECK_EQ(int(prep_move(pcm, view, 100, 1, false)), 132);
    // ...but never back past where it was.
    const PrepView deep = prep_view(4096, 4, 150, 128);      // 1 frame a column
    CHECK_EQ(int(prep_move(pcm, deep, 144, 1, true)), 145);
    CHECK_EQ(int(prep_move(pcm, deep, 145, -1, true)), 144);
}

TEST(prep_columns_draw_the_low_and_high_of_each_column_and_nothing_past_the_file) {
    PrepPcm pcm = mono_pcm(4096);
    for (uint32_t i = 0; i < 4096; i++) g_pcm[i] = int16_t(i < 2048 ? 256 * 100 : -256 * 50);
    g_pcm[10] = -256 * 20;
    int8_t lo[130], hi[130];
    const PrepView whole = prep_view(4096, 0, 0, 128);       // 32 frames a column
    prep_columns(pcm, whole, 128, lo, hi);
    CHECK_EQ(int(lo[0]), -20);
    CHECK_EQ(int(hi[0]), 100);
    CHECK_EQ(int(lo[1]), 100);
    CHECK_EQ(int(hi[127]), -50);
    // Past the file: flat.
    const PrepView wide{4000, 4096, 32};
    prep_columns(pcm, wide, 130, lo, hi);
    CHECK_EQ(int(hi[2]), -50);                               // 4064..4095, the last
    CHECK_EQ(int(hi[3]), 0);
    CHECK_EQ(int(lo[129]), 0);
    // Stereo: the sum, halved, so full scale stays full scale.
    PrepPcm st{g_pcm, 100, 2};
    for (uint32_t i = 0; i < 200; i++) g_pcm[i] = 32767;
    const PrepView v = prep_view(100, 0, 0, 100);
    prep_columns(st, v, 100, lo, hi);
    CHECK_EQ(int(hi[0]), 127);
    // A long column reads a sample of its frames, not all.
    PrepPcm big{g_pcm, 4096, 1};
    for (uint32_t i = 0; i < 4096; i++) g_pcm[i] = 0;
    g_pcm[2048 + 64] = 256 * 90;                             // on the stride of 2048 / 64 = 32
    const PrepView two{0, 4096, 2048};
    prep_columns(big, two, 2, lo, hi);
    CHECK_EQ(int(hi[1]), 90);
}

// --- SLICE ---

TEST(prep_slc_count_matches_the_sampler) {
    CHECK_EQ(prep_slc_count(0), 1);
    CHECK_EQ(prep_slc_count(127), 16);
    // The sampler's float rounding, for every byte (dsp/sample.cpp, prepare).
    for (int v = 0; v < 128; v++) {
        const float unit = float(v) * (1.0f / 127.0f);
        const int want = 1 + int(unit * 15.0f + 0.5f);
        CHECK_EQ(prep_slc_count(uint8_t(v)), want);
    }
}

TEST(prep_slice_cuts_even_auto_and_man) {
    SlicePoints hits;
    hits.count = 3;
    hits.at[0] = 1000; hits.rank[0] = 2;
    hits.at[1] = 3000; hits.rank[1] = 0;
    hits.at[2] = 5000; hits.rank[2] = 1;
    KitSliceMan man;
    uint32_t out[kSliceManMax];

    // EVEN: SLC 4 over 0..8000.
    CHECK_EQ(prep_slice_cuts(kSliceEqual, 0, 8000, 4, hits, man, out), 3);
    CHECK_EQ(out[0], 2000u);
    CHECK_EQ(out[2], 6000u);
    // AUTO, SLC 3: the two strongest, in place order.
    CHECK_EQ(prep_slice_cuts(kSliceAuto, 0, 8000, 3, hits, man, out), 2);
    CHECK_EQ(out[0], 3000u);
    CHECK_EQ(out[1], 5000u);
    // AUTO with no hit inside the window: the even cuts, as the sampler falls back.
    CHECK_EQ(prep_slice_cuts(kSliceAuto, 6000, 8000, 2, hits, man, out), 1);
    CHECK_EQ(out[0], 7000u);
    // SLC 1: no cuts, EVEN or AUTO.
    CHECK_EQ(prep_slice_cuts(kSliceAuto, 0, 8000, 1, hits, man, out), 0);
    // MAN: the points inside the window, SLC aside.
    man.count = 3;
    man.at[0] = 500; man.at[1] = 4000; man.at[2] = 9000;
    CHECK_EQ(prep_slice_cuts(kSliceMan, 0, 8000, 1, hits, man, out), 2);
    CHECK_EQ(out[1], 4000u);
}

TEST(prep_slice_points_add_remove_and_clamp_in_order) {
    KitSliceMan man;
    CHECK_EQ(prep_slice_add(man, 4000), 0);
    CHECK_EQ(prep_slice_add(man, 1000), 0);
    CHECK_EQ(prep_slice_add(man, 2000), 1);
    CHECK_EQ(prep_slice_add(man, 2000), -1);          // already there
    CHECK_EQ(int(man.count), 3);
    CHECK_EQ(man.at[2], 4000u);
    // Between its neighbours, never on them.
    CHECK_EQ(prep_slice_clamp(man, 1, 500, 0, 8000), 1001u);
    CHECK_EQ(prep_slice_clamp(man, 1, 9000, 0, 8000), 3999u);
    CHECK_EQ(prep_slice_clamp(man, 2, 9000, 0, 8000), 7999u);
    CHECK_EQ(prep_slice_clamp(man, 0, 0, 100, 8000), 101u);
    CHECK(prep_slice_remove(man, 1));
    CHECK_EQ(int(man.count), 2);
    CHECK_EQ(man.at[1], 4000u);
    CHECK_EQ(man.at[2], 0u);
    CHECK(!prep_slice_remove(man, 2));
    // Fifteen and no more.
    for (uint32_t i = 0; i < 20; i++) prep_slice_add(man, 10000 + i);
    CHECK_EQ(int(man.count), kSliceManMax);
    CHECK_EQ(prep_slice_add(man, 50), -1);

    SlicePoints hits;
    uint32_t hit = 0;
    CHECK(!prep_nearest_hit(hits, 100, hit));
    hits.count = 2;
    hits.at[0] = 1000;
    hits.at[1] = 3000;
    CHECK(prep_nearest_hit(hits, 2100, hit));
    CHECK_EQ(hit, 3000u);
}

// --- WRITE ---

TEST(prep_write_name_adds_e_n_and_replaces_an_earlier_one) {
    char out[64];
    CHECK(prep_write_name("/SAMPLES/KICK.WAV", 1, 40, out, sizeof out));
    CHECK(std::strcmp(out, "KICK-E1.WAV") == 0);
    CHECK(prep_write_name("/SAMPLES/KICK-E1.WAV", 2, 40, out, sizeof out));
    CHECK(std::strcmp(out, "KICK-E2.WAV") == 0);
    CHECK(prep_write_name("loop.wav", 12, 40, out, sizeof out));
    CHECK(std::strcmp(out, "loop-E12.WAV") == 0);
    // A stem that only looks like one keeps its letters.
    CHECK(prep_write_name("/X/HE7.WAV", 1, 40, out, sizeof out));
    CHECK(std::strcmp(out, "HE7-E1.WAV") == 0);
    // Cut to fit, the stem first.
    CHECK(prep_write_name("/X/LONGNAME.WAV", 3, 10, out, sizeof out));
    CHECK(std::strcmp(out, "LON-E3.WAV") == 0);
    CHECK(!prep_write_name("/X/A.WAV", 1, 6, out, sizeof out));
}

TEST(prep_render_applies_gain_rounds_and_clamps) {
    int16_t pcm[6] = {100, -100, 20000, -20000, 0, 1};
    const PrepPcm stereo{pcm, 3, 2};
    uint8_t out[12];
    CHECK_EQ(prep_render(stereo, 1, 2, 1.0f, out), 8u);
    CHECK_EQ(int(int16_t(uint16_t(out[0] | out[1] << 8))), 20000);
    CHECK_EQ(int(int16_t(uint16_t(out[2] | out[3] << 8))), -20000);
    CHECK_EQ(prep_render(stereo, 0, 3, 2.0f, out), 12u);
    CHECK_EQ(int(int16_t(uint16_t(out[0] | out[1] << 8))), 200);
    CHECK_EQ(int(int16_t(uint16_t(out[2] | out[3] << 8))), -200);
    CHECK_EQ(int(int16_t(uint16_t(out[4] | out[5] << 8))), 32767);
    CHECK_EQ(int(int16_t(uint16_t(out[6] | out[7] << 8))), -32768);
    CHECK_EQ(int(int16_t(uint16_t(out[10] | out[11] << 8))), 2);
    // Past the end: only what is there.
    CHECK_EQ(prep_render(stereo, 2, 5, 1.0f, out), 4u);
    CHECK_EQ(prep_render(stereo, 3, 1, 1.0f, out), 0u);
}

TEST(prep_slices_after_write_shift_and_drop) {
    KitSliceMan man;
    man.count = 4;
    man.at[0] = 500; man.at[1] = 1500; man.at[2] = 2500; man.at[3] = 3500;
    man.file_frames = 4000;
    prep_slices_after_write(man, 1000, 3000);
    CHECK_EQ(int(man.count), 2);
    CHECK_EQ(man.at[0], 500u);
    CHECK_EQ(man.at[1], 1500u);
    CHECK_EQ(man.at[2], 0u);
    CHECK_EQ(man.file_frames, 2000u);
}
