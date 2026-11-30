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

TEST(zones_one_zone_that_plays_its_file_as_is_loads_as_the_file) {
    fresh(g_track, "");
    zone_add(g_track, "/X.WAV");
    CHECK(zone_plays_as_file(g_track));
    g_track.zones[0].flags = kZoneFlagLocal;           // the mark is not a sound
    CHECK(zone_plays_as_file(g_track));
    fresh(g_other, "");
    zone_add(g_other, "/X.WAV");
    CHECK(zones_same_files(g_track, g_other));
    // Any field of its own makes it a zone, which loads (and so recalls) differently.
    g_other.zones[0].gain = 1;
    CHECK(!zone_plays_as_file(g_other));
    CHECK(!zones_same_files(g_track, g_other));
    g_other.zones[0].gain = 0;
    g_other.zones[0].end = 96000;
    CHECK(!zone_plays_as_file(g_other));
    g_other.zones[0].end = 0;
    g_other.zones[0].mode = kZoneModeLoop;
    CHECK(!zone_plays_as_file(g_other));
    // A plain track and two zones are not one zone.
    fresh(g_other, "/X.WAV");
    CHECK(!zone_plays_as_file(g_other));
    zone_add(g_track, "/Y.WAV");
    CHECK(!zone_plays_as_file(g_track));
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

// --- editing (ZONES) -------------------------------------------------------------------------

TEST(zones_set_path_swaps_a_zones_file_and_keeps_its_sound) {
    fresh(g_track, "");
    zone_add(g_track, "/SAMPLES/A.WAV");
    zone_add(g_track, "/SAMPLES/B.WAV");
    g_track.zones[1].level = -6;
    g_track.zones[1].flags = kZoneFlagLocal;
    CHECK(zone_set_path(g_track, 1, "/SAMPLES/C.WAV"));
    CHECK(is(g_track.zones[1].path, "/SAMPLES/C.WAV"));
    CHECK_EQ(int(g_track.zones[1].level), -6);
    CHECK_EQ(int(g_track.zones[1].flags), 0);              // not the collected file any more
    CHECK(is(g_track.sample, "/SAMPLES/A.WAV"));
    // Zone 1's is the sample's too.
    CHECK(zone_set_path(g_track, 0, "/SAMPLES/D.WAV"));
    CHECK(is(g_track.sample, "/SAMPLES/D.WAV"));
    CHECK(!zone_set_path(g_track, 2, "/SAMPLES/E.WAV"));
    CHECK(!zone_set_path(g_track, -1, "/SAMPLES/E.WAV"));
    CHECK(!zone_set_path(g_track, 0, ""));
    char longer[kSamplePathBytes + 4];
    std::memset(longer, 'A', sizeof longer);
    longer[sizeof longer - 1] = '\0';
    CHECK(!zone_set_path(g_track, 0, longer));
    CHECK(is(g_track.sample, "/SAMPLES/D.WAV"));
}

TEST(zones_set_field_writes_one_field_sanitized) {
    fresh(g_track, "");
    zone_add(g_track, "/SAMPLES/A.WAV");
    CHECK(zone_set_field(g_track, 0, ZoneField::start, 1000));
    CHECK(zone_set_field(g_track, 0, ZoneField::end, 90000));
    CHECK(zone_set_field(g_track, 0, ZoneField::level, uint32_t(uint8_t(int8_t(-30)))));
    CHECK(zone_set_field(g_track, 0, ZoneField::tune, uint32_t(uint8_t(int8_t(7)))));
    CHECK(zone_set_field(g_track, 0, ZoneField::mode, 9));
    CHECK(zone_set_field(g_track, 0, ZoneField::choke, 3));
    CHECK(zone_set_field(g_track, 0, ZoneField::gain, 200));
    const KitZone &z = g_track.zones[0];
    CHECK_EQ(int(z.start), 1000);
    CHECK_EQ(int(z.end), 90000);
    CHECK_EQ(int(z.level), int(kZoneLevelMin));            // -30 clamped
    CHECK_EQ(int(z.tune), 7);
    CHECK_EQ(int(z.mode), int(kZoneModeOne));               // no mode 9
    CHECK_EQ(int(z.choke), 3);
    CHECK_EQ(int(z.gain), int(kZoneGainMax));
    CHECK(!zone_set_field(g_track, 1, ZoneField::start, 0));
    // And the sound reads back as it was written.
    const ZoneSound sound = zone_sound(z);
    CHECK_EQ(int(zone_field(sound, ZoneField::level)), int(uint8_t(kZoneLevelMin)));
    CHECK_EQ(int(zone_field(sound, ZoneField::tune)), 7);
    CHECK_EQ(int(zone_field(sound, ZoneField::end)), 90000);
    CHECK_EQ(int(zone_field(sound, ZoneField::count)), 0);
}

TEST(zones_mode_and_choke_steps_go_round) {
    uint8_t mode = kZoneModeOne;
    const uint8_t want[] = {kZoneModeLoop, kZoneModeBar1, kZoneModeBar2, kZoneModeBar4,
                            kZoneModeBar8, kZoneModeOne};
    for (uint8_t w : want) {
        mode = zone_mode_next(mode);
        CHECK_EQ(int(mode), int(w));
    }
    uint8_t group = 0;
    for (int i = 1; i <= 4; i++) {
        group = zone_choke_next(group);
        CHECK_EQ(int(group), i);
    }
    CHECK_EQ(int(zone_choke_next(group)), 0);
}

TEST(zones_start_and_end_turn_inside_the_file) {
    CHECK_EQ(int(zone_start_moved(0, -10, 1000)), 0);
    CHECK_EQ(int(zone_start_moved(100, 50, 1000)), 150);
    CHECK_EQ(int(zone_start_moved(990, 50, 1000)), 1000);
    CHECK_EQ(int(zone_start_moved(990, 50, 0)), 1040);      // no length known yet
    // END 0 is the end: down starts from the file's end, up past it is 0 again.
    CHECK_EQ(int(zone_end_moved(0, -100, 1000)), 900);
    CHECK_EQ(int(zone_end_moved(900, 50, 1000)), 950);
    CHECK_EQ(int(zone_end_moved(950, 50, 1000)), 0);
    CHECK_EQ(int(zone_end_moved(0, 100, 1000)), 0);
    CHECK_EQ(int(zone_end_moved(10, -100, 1000)), 1);       // never 0 from below: that is the end
    CHECK_EQ(int(zone_end_moved(5000, -100, 1000)), 900);   // a stale END past a shorter file
    CHECK_EQ(int(zone_end_moved(0, -100, 0)), 0);           // no length: only "to the end"
    CHECK_EQ(int(zone_end_moved(500, 100, 0)), 0);
}

TEST(zones_make_one_gives_a_plain_track_its_file_as_zone_1) {
    fresh(g_track, "/X.WAV");
    CHECK(zone_make_one(g_track));
    CHECK_EQ(int(g_track.zone_count), 1);
    CHECK(std::strcmp(g_track.zones[0].path, "/X.WAV") == 0);
    CHECK(std::strcmp(g_track.sample, "/X.WAV") == 0);
    CHECK(zone_plays_as_file(g_track));
    CHECK(!zone_make_one(g_track));                  // already zones
    fresh(g_track, "");
    CHECK(!zone_make_one(g_track));                  // no file
    CHECK_EQ(int(g_track.zone_count), 0);
}
