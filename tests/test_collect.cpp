// core/collect.hpp: which files a collect copies, what the copies are called, and how the kit
// points at them afterwards. app/storage.cpp's half (the copying) is in tests/test_storage.cpp.
#include "check.hpp"

#include "collect.hpp"
#include "zones.hpp"

#include <cstring>

using namespace strata;

namespace {

Kit g_kit;
CollectPlan g_plan;

constexpr const char *kOwn = "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES";

void empty_kit() {
    g_kit = Kit{};
    for (int t = 0; t < kTracks; t++) std::memset(g_kit.tracks[t].sample, 0, kSamplePathBytes);
}

void plain(int track, const char *path) {
    KitTrack &t = g_kit.tracks[track];
    std::memset(t.sample, 0, sizeof t.sample);
    std::strcpy(t.sample, path);
}

bool is(const char *a, const char *b) { return std::strcmp(a, b) == 0; }

bool named(const char *source, int suffix, int max, const char *want) {
    char out[kSamplePathBytes];
    if (!collect_name(source, suffix, max, out, int(sizeof out))) return want == nullptr;
    return want != nullptr && is(out, want);
}

}  // namespace

TEST(collect_names_keep_the_file_name_and_number_a_clash) {
    CHECK(named("/SAMPLES/A/KICK.WAV", 1, 51, "KICK.WAV"));
    CHECK(named("/SAMPLES/A/KICK.WAV", 2, 51, "KICK-2.WAV"));
    CHECK(named("/SAMPLES/B/KICK.WAV", 12, 51, "KICK-12.WAV"));
    CHECK(named("/RECORD/STRATA_3.WAV", 1, 51, "STRATA_3.WAV"));
    // No extension, and a "dot" too far from the end to be one.
    CHECK(named("/SAMPLES/LOOP", 2, 51, "LOOP-2"));
    CHECK(named("/SAMPLES/MY.LONG TAKE", 1, 51, "MY.LONG TAKE"));
    CHECK(named("/SAMPLES/.WAV", 1, 51, ".WAV"));     // all stem: a leading dot is no extension
}

TEST(collect_names_too_long_are_cut_in_the_stem_never_the_extension) {
    CHECK(named("/SAMPLES/ABCDEFGHIJ.WAV", 1, 10, "ABCDEF.WAV"));
    CHECK(named("/SAMPLES/ABCDEFGHIJ.WAV", 2, 10, "ABCD-2.WAV"));
    CHECK(named("/SAMPLES/ABCDEFGHIJ.WAV", 1, 5, "A.WAV"));
    CHECK(named("/SAMPLES/ABCDEFGHIJ.WAV", 1, 4, nullptr));   // not even one character of stem
    CHECK(named("/SAMPLES/ABCDEFGHIJ.WAV", 2, 6, nullptr));
}

TEST(collect_in_folder_compares_as_fat_does_and_wants_a_name_after_the_folder) {
    CHECK(collect_in_folder("/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV", kOwn));
    CHECK(collect_in_folder("/enaga/data/strata/projects/set/samples/KICK.WAV", kOwn));
    CHECK(!collect_in_folder("/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES2/KICK.WAV", kOwn));
    CHECK(!collect_in_folder("/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES", kOwn));
    CHECK(!collect_in_folder("/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/", kOwn));
    CHECK(!collect_in_folder("/SAMPLES/KICK.WAV", kOwn));
}

TEST(collect_join_refuses_a_path_that_does_not_fit) {
    char out[kSamplePathBytes];
    CHECK(collect_join("/A", "B.WAV", out));
    CHECK(is(out, "/A/B.WAV"));
    char leaf[kSamplePathBytes];
    std::memset(leaf, 'X', sizeof leaf);
    leaf[kSamplePathBytes - 3] = '\0';     // "/A/" + this is exactly one byte too long
    CHECK(!collect_join("/A", leaf, out));
    leaf[kSamplePathBytes - 4] = '\0';
    CHECK(collect_join("/A", leaf, out));
    CHECK(!collect_join("/A", "", out));
}

TEST(collect_plan_lists_each_file_once_and_skips_what_is_already_there) {
    empty_kit();
    plain(0, "/SAMPLES/KICK.WAV");
    plain(1, "/samples/kick.wav");                            // the same file to FAT
    plain(2, "/RECORD/STRATA_1.WAV");
    plain(3, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/HAT.WAV");   // already in the folder
    CHECK_EQ(zone_add(g_kit.tracks[4], "/SAMPLES/A.WAV"), 0);
    CHECK_EQ(zone_add(g_kit.tracks[4], "/SAMPLES/B.WAV"), 1);
    CHECK_EQ(zone_add(g_kit.tracks[4], "/SAMPLES/KICK.WAV"), 2);  // and again, as a zone
    CHECK_EQ(zone_add(g_kit.tracks[5], "/SmplTrek/Pool/Audio/PAD.WAV"), 0);
    g_kit.tracks[5].zones[0].flags = kZoneFlagLocal;          // local: already collected

    CHECK_EQ(collect_plan(g_kit, kOwn, g_plan), 4);
    CHECK(is(g_plan.source[0], "/SAMPLES/KICK.WAV"));
    CHECK(is(g_plan.source[1], "/RECORD/STRATA_1.WAV"));
    CHECK(is(g_plan.source[2], "/SAMPLES/A.WAV"));
    CHECK(is(g_plan.source[3], "/SAMPLES/B.WAV"));

    empty_kit();
    CHECK_EQ(collect_plan(g_kit, kOwn, g_plan), 0);
}

TEST(collect_mark_points_every_record_of_the_file_at_the_copy) {
    empty_kit();
    plain(0, "/SAMPLES/KICK.WAV");
    plain(1, "/SAMPLES/KICK.WAV");
    plain(2, "/SAMPLES/SNARE.WAV");
    CHECK_EQ(zone_add(g_kit.tracks[3], "/SAMPLES/KICK.WAV"), 0);
    CHECK_EQ(zone_add(g_kit.tracks[3], "/SAMPLES/B.WAV"), 1);
    g_kit.tracks[3].zones[0].level = -6;
    const char *copy = "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV";

    CHECK_EQ(collect_mark(g_kit, "/samples/KICK.WAV", copy), 3);
    // A plain track becomes one zone, the copy, local; its sample is the copy too.
    for (int t = 0; t < 2; t++) {
        const KitTrack &track = g_kit.tracks[t];
        CHECK_EQ(int(track.zone_count), 1);
        CHECK(is(track.zones[0].path, copy));
        CHECK(is(track.sample, copy));
        CHECK_EQ(int(track.zones[0].flags), int(kZoneFlagLocal));
        CHECK_EQ(int(track.zones[0].start), 0);
        CHECK_EQ(int(track.zones[0].end), 0);
        CHECK_EQ(int(track.zones[0].mode), int(kZoneModeOne));
        CHECK(collect_track_local(track));
    }
    // Untouched: another file.
    CHECK_EQ(int(g_kit.tracks[2].zone_count), 0);
    CHECK(is(g_kit.tracks[2].sample, "/SAMPLES/SNARE.WAV"));
    CHECK(!collect_track_local(g_kit.tracks[2]));
    // A zone track: only the zone that plays it, settings kept, zone 1 still the sample.
    const KitTrack &zoned = g_kit.tracks[3];
    CHECK_EQ(int(zoned.zone_count), 2);
    CHECK(is(zoned.zones[0].path, copy));
    CHECK_EQ(int(zoned.zones[0].level), -6);
    CHECK(is(zoned.sample, copy));
    CHECK(is(zoned.zones[1].path, "/SAMPLES/B.WAV"));
    CHECK_EQ(int(zoned.zones[1].flags), 0);
    // Marking again changes nothing: they are local now.
    CHECK_EQ(collect_mark(g_kit, copy, "/X/KICK.WAV"), 0);
    CHECK(collect_any_local(g_kit));
}

TEST(collect_adopt_marks_files_already_in_the_folder) {
    empty_kit();
    plain(0, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/HAT.WAV");
    plain(1, "/SAMPLES/HAT.WAV");
    CHECK(!collect_any_local(g_kit));
    CHECK_EQ(collect_adopt(g_kit, kOwn), 1);
    CHECK(collect_track_local(g_kit.tracks[0]));
    CHECK(!collect_track_local(g_kit.tracks[1]));
    CHECK_EQ(collect_adopt(g_kit, kOwn), 0);
}

TEST(collect_rebase_names_the_folder_now_and_can_unmark) {
    empty_kit();
    plain(0, "/SAMPLES/KICK.WAV");
    collect_mark(g_kit, "/SAMPLES/KICK.WAV", "/ENAGA/DATA/STRATA/PROJECTS/OLD/SAMPLES/KICK.WAV");
    plain(1, "/SAMPLES/SNARE.WAV");

    CHECK_EQ(collect_rebase(g_kit, kOwn, true), 1);
    CHECK(is(g_kit.tracks[0].zones[0].path, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV"));
    CHECK(is(g_kit.tracks[0].sample, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV"));
    CHECK(collect_track_local(g_kit.tracks[0]));
    CHECK(is(g_kit.tracks[1].sample, "/SAMPLES/SNARE.WAV"));

    // Out of the project (a kit slot, a SAVE AS away): full paths, no marks.
    CHECK_EQ(collect_rebase(g_kit, kOwn, false), 1);
    CHECK(!collect_track_local(g_kit.tracks[0]));
    CHECK(!collect_any_local(g_kit));
    CHECK(is(g_kit.tracks[0].zones[0].path, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV"));
}

TEST(collect_resolve_finds_a_local_file_in_the_open_projects_folder) {
    empty_kit();
    char out[kSamplePathBytes];
    CHECK(!collect_resolve(g_kit.tracks[0], kOwn, out));     // no file
    plain(0, "/SAMPLES/KICK.WAV");
    CHECK(collect_resolve(g_kit.tracks[0], kOwn, out));
    CHECK(is(out, "/SAMPLES/KICK.WAV"));
    // Collected under another name, then the project renamed: the open folder wins.
    collect_mark(g_kit, "/SAMPLES/KICK.WAV", "/ENAGA/DATA/STRATA/PROJECTS/OLD/SAMPLES/KICK.WAV");
    CHECK(collect_resolve(g_kit.tracks[0], kOwn, out));
    CHECK(is(out, "/ENAGA/DATA/STRATA/PROJECTS/SET/SAMPLES/KICK.WAV"));
    // With no folder to go by, the stored path.
    CHECK(collect_resolve(g_kit.tracks[0], "", out));
    CHECK(is(out, "/ENAGA/DATA/STRATA/PROJECTS/OLD/SAMPLES/KICK.WAV"));
}

TEST(collect_leaf_of_is_the_part_after_the_last_slash) {
    CHECK(is(collect_leaf_of("/A/B/C.WAV"), "C.WAV"));
    CHECK(is(collect_leaf_of("C.WAV"), "C.WAV"));
    CHECK(is(collect_leaf_of("/A/"), ""));
}
