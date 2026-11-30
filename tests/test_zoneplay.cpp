// ZONES on the sampler (dsp/sample.hpp, set_zones): the note picks a zone, each zone has its
// START..END window, LVL, GAIN, TUN, MODE and CHK, and one zone is the plain file. The buffer is
// synthesised as three files one after another, each a different constant (or ramp), so which
// zone played is readable from the level alone.
#include "check.hpp"

#include <enaga/abi.h>
#include <enaga/dsp.hpp>

#include "sample.hpp"
#include "zones.hpp"

using namespace strata;

namespace {

constexpr int kBlk = int(ENAGA_BLOCK_FRAMES);
constexpr int kZoneFrames = 4800;
constexpr int kFrames = 3 * kZoneFrames;
constexpr int kCapture = 96000;
constexpr int16_t kA = 4000, kB = 16000, kC = -8000;

int16_t g_pcm[kFrames];
int16_t g_sine[kFrames];
float g_out[kCapture];
float g_ref[kCapture];
Sampler g_sampler;

TrackParams plain() {
    TrackParams p{};
    for (int i = 0; i < kParams; i++) p.set(i, 0);
    p.set(0, 64);     // PIT: unity
    p.set(2, 127);    // LEN: to the end
    p.set(9, 127);    // DEC: hold
    p.set(11, 127);   // LVL: unity
    return p;
}

Trig hit(uint8_t note, uint32_t gate = 0) {
    Trig t;
    t.note = note;
    t.velocity = 127;
    t.gate_frames = gate;
    return t;
}

void fill_zones() {
    for (int i = 0; i < kZoneFrames; i++) {
        g_pcm[i] = kA;
        g_pcm[kZoneFrames + i] = kB;
        g_pcm[2 * kZoneFrames + i] = kC;
    }
}

ZoneLayout three_zones() {
    ZoneLayout layout;
    layout.count = 3;
    for (int z = 0; z < 3; z++) {
        layout.base[z] = uint32_t(z * kZoneFrames);
        layout.frames[z] = uint32_t(kZoneFrames);
    }
    return layout;
}

void clear(float *x, int n) {
    for (int i = 0; i < n; i++) x[i] = 0.0f;
}

void render(Sampler &s, const TrackParams &p, float *out, int frames) {
    for (int at = 0; at < frames; at += kBlk) {
        s.prepare(p);
        s.render_add(out + at, kBlk);
    }
}

// The level a constant zone plays at, as the sampler scales int16.
float level_of(int16_t v) { return float(v) * (1.0f / 32768.0f); }

bool near(float a, float b, float tolerance) {
    const float d = a - b;
    return d < tolerance && d > -tolerance;
}

int count_sounding(const float *x, int n) {
    int count = 0;
    for (int i = 0; i < n; i++) count += (x[i] > 1e-5f || x[i] < -1e-5f) ? 1 : 0;
    return count;
}

// One hit of `note` on a fresh three-zone sampler, `layout` as given: what was played.
float play_note(const ZoneLayout &layout, uint8_t note, const TrackParams &p = plain()) {
    fill_zones();
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    g_sampler.set_zones(layout);
    g_sampler.prepare(p);
    g_sampler.trigger(hit(note));
    clear(g_out, 1024);
    render(g_sampler, p, g_out, 1024);
    return g_out[500];
}

}  // namespace

TEST(zoneplay_the_note_picks_the_zone_and_wraps) {
    const ZoneLayout layout = three_zones();
    CHECK(near(play_note(layout, 60), level_of(kA), 1e-4f));
    CHECK_EQ(g_sampler.zone_count(), 3);
    CHECK(near(play_note(layout, 61), level_of(kB), 1e-4f));
    CHECK_EQ(g_sampler.zone_view(), 1);
    CHECK(near(play_note(layout, 62), level_of(kC), 1e-4f));
    CHECK(near(play_note(layout, 63), level_of(kA), 1e-4f));    // past the last: zone 1 again
    CHECK(near(play_note(layout, 59), level_of(kC), 1e-4f));    // below C4: from the last down
    CHECK_EQ(zone_for_note(60 + 16, 16), 0);
    CHECK_EQ(zone_for_note(0, 16), 4);                          // -60 wraps to 4
    CHECK_EQ(zone_for_note(127, 1), 0);
}

TEST(zoneplay_a_zone_plays_only_its_start_to_end_window) {
    ZoneLayout layout = three_zones();
    layout.sound[1].start = 1000;
    layout.sound[1].end = 1100;
    play_note(layout, 61);
    const int sounding = count_sounding(g_out, 1024);
    CHECK(sounding >= 98 && sounding <= 102);
    // END at or under START is nothing at all.
    layout.sound[1].end = 1000;
    play_note(layout, 61);
    CHECK_EQ(count_sounding(g_out, 1024), 0);
    // START past the file too, and END past it is the file's end.
    layout.sound[1].start = 4700;
    layout.sound[1].end = 999999;
    play_note(layout, 61);
    const int tail = count_sounding(g_out, 1024);
    CHECK(tail >= 98 && tail <= 102);
}

TEST(zoneplay_slc_does_nothing_on_a_zone_track) {
    TrackParams p = plain();
    p.set(3, 127);                 // SLC 16
    play_note(three_zones(), 61, p);
    // The whole of zone 2, not a sixteenth of the buffer.
    clear(g_out, kCapture);
    g_sampler.trigger(hit(61));
    render(g_sampler, p, g_out, 9600);
    const int sounding = count_sounding(g_out, 9600);
    CHECK(sounding >= kZoneFrames - 4 && sounding <= kZoneFrames + 4);
    CHECK_EQ(g_sampler.slice_count(), 1);
}

TEST(zoneplay_sta_and_len_shape_the_zone_window) {
    TrackParams p = plain();
    p.set(2, 64);                  // LEN about half
    play_note(three_zones(), 62, p);
    clear(g_out, kCapture);
    g_sampler.trigger(hit(62));
    render(g_sampler, p, g_out, 9600);
    const int sounding = count_sounding(g_out, 9600);
    CHECK(sounding > 2300 && sounding < 2500);
}

TEST(zoneplay_lvl_and_gain_set_the_level) {
    ZoneLayout layout = three_zones();
    layout.sound[0].level = -6;
    const float down = play_note(layout, 60);
    CHECK(near(down / level_of(kA), 0.5012f, 0.002f));
    layout.sound[0].gain = 12;     // +6 dB on top: back to unity
    CHECK(near(play_note(layout, 60), level_of(kA), 1e-4f));
    // A damaged byte is clamped, never a wild gain.
    layout.sound[0].level = 100;
    layout.sound[0].gain = 0;
    CHECK(near(play_note(layout, 60) / level_of(kA), 1.995f, 0.01f));    // +6 dB, the top
}

TEST(zoneplay_tun_is_the_zone_pitch) {
    ZoneLayout layout = three_zones();
    layout.sound[2].tune = 12;     // an octave up: the zone lasts half as long
    play_note(layout, 62);
    clear(g_out, kCapture);
    g_sampler.trigger(hit(62));
    render(g_sampler, plain(), g_out, 9600);
    const int sounding = count_sounding(g_out, 9600);
    CHECK(sounding > 2380 && sounding < 2420);
}

TEST(zoneplay_one_zone_is_the_plain_file_bit_for_bit) {
    // A sine, so pitch and interpolation are all in play, played transposed and sliced.
    for (int i = 0; i < kFrames; i++) {
        const float s = 20000.0f * enaga::dsp::sin_turns(float(i) * (220.0f / 48000.0f));
        g_sine[i] = int16_t(s);
    }
    TrackParams p = plain();
    p.set(1, 10);                  // STA
    p.set(3, 30);                  // SLC
    for (int pass = 0; pass < 2; pass++) {
        float *out = pass == 0 ? g_ref : g_out;
        g_sampler.init(float(ENAGA_SAMPLE_RATE));
        g_sampler.set_sample(g_sine, kFrames, 1, float(ENAGA_SAMPLE_RATE));
        if (pass == 1) {
            ZoneLayout one;
            one.count = 1;
            one.frames[0] = kFrames;
            g_sampler.set_zones(one);
            CHECK_EQ(g_sampler.zone_count(), 1);
        }
        g_sampler.prepare(p);
        g_sampler.trigger(hit(61));
        clear(out, kCapture);
        render(g_sampler, p, out, 4096);
        g_sampler.trigger(hit(66));
        render(g_sampler, p, out + 4096, 4096);
    }
    bool same = true;
    for (int i = 0; i < 8192; i++) same = same && g_ref[i] == g_out[i];
    CHECK(same);
    CHECK(count_sounding(g_out, 8192) > 1000);
}

TEST(zoneplay_one_zone_keeps_its_window_and_tune) {
    for (int i = 0; i < kFrames; i++) g_pcm[i] = kB;
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    ZoneLayout one;
    one.count = 1;
    one.frames[0] = kFrames;
    one.sound[0].start = 100;
    one.sound[0].end = 1100;
    g_sampler.set_zones(one);
    g_sampler.prepare(plain());
    g_sampler.trigger(hit(60));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 4096);
    const int sounding = count_sounding(g_out, 4096);
    CHECK(sounding >= 998 && sounding <= 1002);
}

TEST(zoneplay_a_choke_group_cuts_the_other_zone) {
    ZoneLayout layout = three_zones();
    layout.sound[0].choke = 1;
    layout.sound[1].choke = 1;
    play_note(layout, 60);
    CHECK_EQ(g_sampler.playing_voices(), 1);
    g_sampler.trigger(hit(61));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 512);
    CHECK_EQ(g_sampler.playing_voices(), 1);         // zone 1 faded out
    CHECK(near(g_out[400], level_of(kB), 1e-4f));
    // Zone 3 is in no group: it plays beside zone 2.
    g_sampler.trigger(hit(62));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 512);
    CHECK_EQ(g_sampler.playing_voices(), 2);
    CHECK(near(g_out[400], level_of(kB) + level_of(kC), 2e-4f));
}

TEST(zoneplay_without_a_group_zones_overlap) {
    play_note(three_zones(), 60);
    g_sampler.trigger(hit(61));
    render(g_sampler, plain(), g_out, 512);
    CHECK_EQ(g_sampler.playing_voices(), 2);
}

TEST(zoneplay_bar_stretches_the_window_over_its_bars) {
    // A ramp in zone 1, so where the voice is reading is its level.
    ZoneLayout layout = three_zones();
    layout.sound[0].mode = kZoneModeBar1;
    fill_zones();
    for (int i = 0; i < kZoneFrames; i++) g_pcm[i] = int16_t(i * 5);
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    g_sampler.set_zones(layout);
    g_sampler.set_tick_frames(125.0f);              // 120 BPM: a bar is 48,000 frames
    g_sampler.prepare(plain());
    g_sampler.trigger(hit(60));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, kCapture);
    // Half a bar in, the read is half way through the 4,800 frames.
    CHECK(near(g_out[24000], level_of(int16_t(2400 * 5)), 0.01f));
    // And it loops: a bar and a half in, half way again.
    CHECK(near(g_out[72000], level_of(int16_t(2400 * 5)), 0.01f));
    CHECK_EQ(g_sampler.playing_voices(), 1);

    // Twice the tempo: the next blocks read twice as fast.
    g_sampler.set_tick_frames(62.5f);
    g_sampler.trigger(hit(60));                     // a retrigger restarts, it does not stack
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 24000);
    CHECK_EQ(g_sampler.playing_voices(), 1);
    CHECK(near(g_out[12000], level_of(int16_t(2400 * 5)), 0.01f));
}

TEST(zoneplay_bar_ignores_a_gate_and_sus) {
    ZoneLayout layout = three_zones();
    layout.sound[1].mode = kZoneModeBar2;
    TrackParams p = plain();
    p.set(page_first(Page::asr) + 1, 100);                     // SUS up
    fill_zones();
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    g_sampler.set_zones(layout);
    g_sampler.set_tick_frames(125.0f);
    g_sampler.prepare(p);
    g_sampler.trigger(hit(61, 1000));
    clear(g_out, kCapture);
    render(g_sampler, p, g_out, 48000);
    CHECK_EQ(g_sampler.playing_voices(), 1);
    CHECK(near(g_out[47000], level_of(kB), 1e-3f));
}

TEST(zoneplay_loop_repeats_until_the_step_len_ends_it) {
    ZoneLayout layout = three_zones();
    layout.sound[2].mode = kZoneModeLoop;
    fill_zones();
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    g_sampler.set_zones(layout);
    g_sampler.prepare(plain());
    // No gate: it goes on past its 4,800 frames.
    g_sampler.trigger(hit(62));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 12000);
    CHECK_EQ(g_sampler.playing_voices(), 1);
    CHECK(near(g_out[11000], level_of(kC), 1e-4f));
    g_sampler.kill_all();
    // A gate of 6,000 frames, SUS at 0: it ends there, after the 30 ms release.
    g_sampler.trigger(hit(62, 6000));
    clear(g_out, kCapture);
    render(g_sampler, plain(), g_out, 12000);
    CHECK(near(g_out[5000], level_of(kC), 1e-4f));
    CHECK_EQ(g_sampler.playing_voices(), 0);
    CHECK_EQ(count_sounding(g_out + 9000, 3000), 0);
}

TEST(zoneplay_a_layout_past_the_buffer_is_cut_there_and_set_sample_forgets_it) {
    ZoneLayout layout = three_zones();
    layout.frames[2] = kZoneFrames + 1;              // one frame past the end
    fill_zones();
    g_sampler.init(float(ENAGA_SAMPLE_RATE));
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    g_sampler.set_zones(layout);
    CHECK_EQ(g_sampler.zone_count(), 2);
    layout = three_zones();
    layout.base[1] = uint32_t(kFrames);
    g_sampler.set_zones(layout);
    CHECK_EQ(g_sampler.zone_count(), 1);
    g_sampler.set_zones(three_zones());
    CHECK_EQ(g_sampler.zone_count(), 3);
    g_sampler.set_sample(g_pcm, kFrames, 1, float(ENAGA_SAMPLE_RATE));
    CHECK_EQ(g_sampler.zone_count(), 0);
    // And a sound for a zone that is not loaded changes nothing.
    g_sampler.set_zone_sound(0, ZoneSound{});
    CHECK_EQ(g_sampler.zone_count(), 0);
}

TEST(zoneplay_a_recalled_sound_applies_to_a_loaded_zone) {
    ZoneLayout layout = three_zones();
    play_note(layout, 61);
    ZoneSound quieter;
    quieter.level = -12;
    g_sampler.set_zone_sound(1, quieter);
    g_sampler.kill_all();
    g_sampler.trigger(hit(61));
    clear(g_out, 1024);
    render(g_sampler, plain(), g_out, 1024);
    CHECK(near(g_out[500] / level_of(kB), 0.2512f, 0.002f));
}
