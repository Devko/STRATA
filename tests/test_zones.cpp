// core/zones.hpp: the zone list's edits, and the rule that zone 1 is the track's sample.
#include "check.hpp"

#include "zones.hpp"

#include <cstring>

using namespace strata;

namespace {

KitTrack g_track;
KitTrack g_other;

void fresh(KitTrack &track, const char *sample) {
    track = KitTrack{};
    std::memset(track.sample, 0, sizeof track.sample);
    for (int i = 0; sample[i] != '\0'; i++) track.sample[i] = sample[i];
}

bool is(const char *a, const char *b) { return std::strcmp(a, b) == 0; }

}  // namespace

TEST(zones_the_first_add_on_an_empty_track_is_zone_1_and_the_sample) {
    fresh(g_track, "");
    CHECK_EQ(zone_add(g_track, "/SAMPLES/KICK.WAV"), 0);
    CHECK_EQ(int(g_track.zone_count), 1);
    CHECK(is(g_track.zones[0].path, "/SAMPLES/KICK.WAV"));
    CHECK(is(g_track.sample, "/SAMPLES/KICK.WAV"));
    // A new zone is the whole file, ONE, flat.
    const KitZone &zone = g_track.zones[0];
    CHECK_EQ(int(zone.start), 0);
    CHECK_EQ(int(zone.end), 0);
    CHECK_EQ(int(zone.level), 0);
    CHECK_EQ(int(zone.tune), 0);
    CHECK_EQ(int(zone.mode), int(kZoneModeOne));
    CHECK_EQ(int(zone.choke), 0);
    CHECK_EQ(int(zone.gain), 0);
    CHECK_EQ(int(zone.flags), 0);
}

TEST(zones_the_first_add_on_a_one_file_track_keeps_that_file_as_zone_1) {
    fresh(g_track, "/SAMPLES/LOOP.WAV");
    CHECK_EQ(zone_add(g_track, "/SAMPLES/CLAP.WAV"), 1);
    CHECK_EQ(int(g_track.zone_count), 2);
    CHECK(is(g_track.zones[0].path, "/SAMPLES/LOOP.WAV"));
    CHECK(is(g_track.zones[1].path, "/SAMPLES/CLAP.WAV"));
    CHECK(is(g_track.sample, "/SAMPLES/LOOP.WAV"));
}

TEST(zones_add_stops_at_sixteen_and_refuses_bad_paths) {
    fresh(g_track, "");
    for (int z = 0; z < kZonesMax; z++) CHECK_EQ(zone_add(g_track, "/SAMPLES/H.WAV"), z);
    CHECK_EQ(zone_add(g_track, "/SAMPLES/ONE MORE.WAV"), -1);
    CHECK_EQ(int(g_track.zone_count), kZonesMax);

    fresh(g_track, "");
    CHECK_EQ(zone_add(g_track, ""), -1);
    CHECK_EQ(zone_add(g_track, nullptr), -1);
    char longest[kSamplePathBytes + 1];
    for (int i = 0; i < kSamplePathBytes; i++) longest[i] = 'A';
    longest[kSamplePathBytes] = '\0';
    CHECK_EQ(zone_add(g_track, longest), -1);       // 112 characters and no room for the NUL
    longest[kSamplePathBytes - 1] = '\0';
    CHECK_EQ(zone_add(g_track, longest), 0);        // 111 fit
    CHECK_EQ(int(g_track.zone_count), 1);
}

TEST(zones_remove_closes_up_and_the_sample_follows_zone_1) {
    fresh(g_track, "");
    zone_add(g_track, "/A.WAV");
    zone_add(g_track, "/B.WAV");
    zone_add(g_track, "/C.WAV");
    g_track.zones[2].level = 5;

    CHECK(zone_remove(g_track, 1));                 // B goes, C moves down a note
    CHECK_EQ(int(g_track.zone_count), 2);
    CHECK(is(g_track.zones[1].path, "/C.WAV"));
    CHECK_EQ(int(g_track.zones[1].level), 5);       // with its settings
    CHECK(is(g_track.zones[2].path, ""));           // and the old slot is blank

    CHECK(zone_remove(g_track, 0));                 // A goes: C is zone 1 and the sample
    CHECK(is(g_track.sample, "/C.WAV"));

    CHECK(!zone_remove(g_track, 1));                // no zone 2 any more
    CHECK(!zone_remove(g_track, -1));
    CHECK(zone_remove(g_track, 0));                 // the last one: no file at all
    CHECK_EQ(int(g_track.zone_count), 0);
    CHECK(is(g_track.sample, ""));
}

TEST(zones_move_swaps_neighbours_and_stops_at_the_ends) {
    fresh(g_track, "");
    zone_add(g_track, "/A.WAV");
    zone_add(g_track, "/B.WAV");
    zone_add(g_track, "/C.WAV");
    CHECK(zone_move(g_track, 1, -1));               // B to zone 1
    CHECK(is(g_track.zones[0].path, "/B.WAV"));
    CHECK(is(g_track.zones[1].path, "/A.WAV"));
    CHECK(is(g_track.sample, "/B.WAV"));
    CHECK(zone_move(g_track, 1, 1));                // A to zone 3
    CHECK(is(g_track.zones[2].path, "/A.WAV"));
    CHECK(!zone_move(g_track, 0, -1));
    CHECK(!zone_move(g_track, 2, 1));
    CHECK(!zone_move(g_track, 3, -1));              // no zone 4
    CHECK(!zone_move(g_track, 1, 2));               // one step at a time
}

TEST(zones_clear_leaves_the_sample_as_a_single_file_puts_it) {
    fresh(g_track, "");
    zone_add(g_track, "/A.WAV");
    zone_add(g_track, "/B.WAV");
    zones_clear(g_track);
    CHECK_EQ(int(g_track.zone_count), 0);
    CHECK(is(g_track.zones[1].path, ""));
    CHECK(is(g_track.sample, "/A.WAV"));            // the caller writes the new file over it
}

TEST(zones_same_files_compares_paths_and_order_not_settings) {
    fresh(g_track, "");
    zone_add(g_track, "/A.WAV");
    zone_add(g_track, "/B.WAV");
    fresh(g_other, "");
    zone_add(g_other, "/A.WAV");
    zone_add(g_other, "/B.WAV");
    g_other.zones[1].tune = 7;
    g_other.zones[0].start = 4800;
    CHECK(zones_same_files(g_track, g_other));      // settings are not files

    zone_move(g_other, 1, -1);
    CHECK(!zones_same_files(g_track, g_other));     // order is: it changes the notes' files
    zone_remove(g_other, 0);
    CHECK(!zones_same_files(g_track, g_other));

    fresh(g_track, "/X.WAV");
    fresh(g_other, "/X.WAV");
    CHECK(zones_same_files(g_track, g_other));
    fresh(g_other, "/Y.WAV");
    CHECK(!zones_same_files(g_track, g_other));
    // One zone holding the same file as a zoneless track: not the same (zone settings apply).
    fresh(g_other, "");
    zone_add(g_other, "/X.WAV");
    CHECK(!zones_same_files(g_track, g_other));
}

TEST(zones_copy_takes_the_list_and_the_sample) {
    fresh(g_other, "");
    zone_add(g_other, "/A.WAV");
    zone_add(g_other, "/B.WAV");
    g_other.zones[1].mode = kZoneModeBar4;

    fresh(g_track, "/OLD.WAV");
    for (int z = 0; z < 5; z++) zone_add(g_track, "/OLD ZONE.WAV");
    zones_copy(g_track, g_other);
    CHECK_EQ(int(g_track.zone_count), 2);
    CHECK(is(g_track.sample, "/A.WAV"));
    CHECK_EQ(int(g_track.zones[1].mode), int(kZoneModeBar4));
    CHECK(is(g_track.zones[2].path, ""));           // the old list's tail does not linger

    fresh(g_other, "/SINGLE.WAV");
    zones_copy(g_track, g_other);
    CHECK_EQ(int(g_track.zone_count), 0);
    CHECK(is(g_track.sample, "/SINGLE.WAV"));
}

TEST(zones_a_zone_window_is_start_to_end_inside_the_file) {
    ZoneSound sound;
    uint32_t first = 99, length = 99;
    zone_window(sound, 1000, first, length);              // the whole file
    CHECK_EQ(first, 0u);
    CHECK_EQ(length, 1000u);
    sound.start = 100;
    sound.end = 400;
    zone_window(sound, 1000, first, length);
    CHECK_EQ(first, 100u);
    CHECK_EQ(length, 300u);
    sound.end = 5000;                                     // past the file: its end
    zone_window(sound, 1000, first, length);
    CHECK_EQ(length, 900u);
    sound.end = 100;                                      // at START: nothing
    zone_window(sound, 1000, first, length);
    CHECK_EQ(length, 0u);
    sound.start = 1000;                                   // START past the file: nothing
    sound.end = 0;
    zone_window(sound, 1000, first, length);
    CHECK_EQ(length, 0u);
}

TEST(zones_the_sound_of_a_record_is_sanitized_and_bar_counts_its_bars) {
    KitZone zone;
    zone_reset(zone);
    zone.start = 7;
    zone.end = 70;
    zone.level = 100;
    zone.tune = -100;
    zone.mode = 77;
    zone.choke = 9;
    zone.gain = 255;
    const ZoneSound sound = zone_sound(zone);
    CHECK_EQ(sound.start, 7u);
    CHECK_EQ(sound.end, 70u);
    CHECK_EQ(int(sound.level), int(kZoneLevelMax));
    CHECK_EQ(int(sound.tune), int(kZoneTuneMin));
    CHECK_EQ(int(sound.mode), int(kZoneModeOne));
    CHECK_EQ(int(sound.choke), 0);
    CHECK_EQ(int(sound.gain), int(kZoneGainMax));
    CHECK_EQ(zone_bars(kZoneModeOne), 0u);
    CHECK_EQ(zone_bars(kZoneModeLoop), 0u);
    CHECK_EQ(zone_bars(kZoneModeBar1), 1u);
    CHECK_EQ(zone_bars(kZoneModeBar2), 2u);
    CHECK_EQ(zone_bars(kZoneModeBar4), 4u);
    CHECK_EQ(zone_bars(kZoneModeBar8), 8u);
}
