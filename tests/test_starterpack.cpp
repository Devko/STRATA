// core/lzunpack.hpp, the decoder, and core/starterpack.hpp, the starter projects built into the
// app: every packed file unpacks to the bytes in content/starter/projects, and every project
// there is packed. A change to content/starter without `python3 tools/starter_pack.py` fails here.
#include "apprig.hpp"
#include "check.hpp"
#include "fakehost.hpp"

#include "lzunpack.hpp"
#include "project.hpp"
#include "starterpack.hpp"

#include <cstdio>
#include <cstring>
#include <dirent.h>

using namespace strata;
using strata::test::FakeHost;

namespace {

uint8_t g_out[1 << 18];
uint8_t g_disk[1 << 18];

int32_t unpack(const uint8_t *in, uint32_t bytes, uint32_t max = sizeof g_out) {
    return lz_unpack(in, bytes, g_out, max);
}

// content/starter/projects, found from this file's path (tests/test_starter.cpp does the same).
bool starter_dir(char *out, int max) {
    const char *self = __FILE__;
    const char *slash = std::strrchr(self, '/');
    if (!slash) return false;
    const int len = int(slash - self);
    return std::snprintf(out, size_t(max), "%.*s/../content/starter/projects", len, self) < max;
}

int32_t read_disk(const char *root, const char *project, const char *leaf) {
    char path[1024];
    std::snprintf(path, sizeof path, "%s/%s/%s", root, project, leaf);
    FILE *in = std::fopen(path, "rb");
    if (!in) return -1;
    const size_t n = std::fread(g_disk, 1, sizeof g_disk, in);
    const bool more = std::fgetc(in) != EOF;
    std::fclose(in);
    return more ? -2 : int32_t(n);
}

}  // namespace

TEST(lz_literals_only) {
    const uint8_t s[] = {3, 'a', 'b', 'c', 0};
    CHECK_EQ(unpack(s, sizeof s), 3);
    CHECK(std::memcmp(g_out, "abc", 3) == 0);
    const uint8_t empty[] = {0, 0};
    CHECK_EQ(unpack(empty, sizeof empty), 0);
}

TEST(lz_overlapping_match_makes_a_run) {
    // One 'x', then a match of 1000 + 3 bytes one back: 1004 'x'. 1000 = 0xE8 0x07 as a varint.
    const uint8_t s[] = {1, 'x', 0xE8, 0x07, 1, 0, 0};
    CHECK_EQ(unpack(s, sizeof s), 1004);
    bool all = true;
    for (int i = 0; i < 1004; i++) all = all && g_out[i] == 'x';
    CHECK(all);
}

TEST(lz_match_then_literals) {
    // "abcd", then "abcd" again (match of 1 + 3, 4 back), then "!", then the end.
    const uint8_t s[] = {4, 'a', 'b', 'c', 'd', 1, 4, 1, '!', 0};
    CHECK_EQ(unpack(s, sizeof s), 9);
    CHECK(std::memcmp(g_out, "abcdabcd!", 9) == 0);
}

TEST(lz_refuses_damage) {
    // Ends before its end token.
    const uint8_t cut[] = {3, 'a', 'b', 'c'};
    CHECK_EQ(unpack(cut, sizeof cut), -1);
    // Literals running off the end.
    const uint8_t over[] = {9, 'a', 0};
    CHECK_EQ(unpack(over, sizeof over), -1);
    // A match before the output's start, and one of distance 0.
    const uint8_t before[] = {1, 'a', 1, 2, 0, 0};
    CHECK_EQ(unpack(before, sizeof before), -1);
    const uint8_t zero[] = {1, 'a', 1, 0, 0, 0};
    CHECK_EQ(unpack(zero, sizeof zero), -1);
    // Bytes after the end.
    const uint8_t trailing[] = {1, 'a', 0, 7};
    CHECK_EQ(unpack(trailing, sizeof trailing), -1);
    // A varint of six bytes, and one past 32 bits.
    const uint8_t long_varint[] = {0x80, 0x80, 0x80, 0x80, 0x80, 0x00, 0};
    CHECK_EQ(unpack(long_varint, sizeof long_varint), -1);
    const uint8_t wide[] = {0x80, 0x80, 0x80, 0x80, 0x10, 0};
    CHECK_EQ(unpack(wide, sizeof wide), -1);
    // An empty input, and null pointers.
    CHECK_EQ(unpack(cut, 0), -1);
    CHECK_EQ(lz_unpack(nullptr, 4, g_out, 4), -1);
    CHECK_EQ(lz_unpack(cut, sizeof cut, nullptr, 4), -1);
}

TEST(lz_refuses_what_does_not_fit) {
    const uint8_t s[] = {1, 'x', 0xE8, 0x07, 1, 0, 0};    // 1004 bytes
    CHECK_EQ(unpack(s, sizeof s, 1003), -1);
    CHECK_EQ(unpack(s, sizeof s, 1004), 1004);
    const uint8_t lits[] = {3, 'a', 'b', 'c', 0};
    CHECK_EQ(unpack(lits, sizeof lits, 2), -1);
    // A huge match length must not wrap the bound check.
    const uint8_t huge[] = {1, 'x', 0xFF, 0xFF, 0xFF, 0xFF, 0x0F, 1, 0, 0};
    CHECK_EQ(unpack(huge, sizeof huge), -1);
}

TEST(lz_every_truncation_of_a_real_file_is_refused) {
    // Cutting a real stream anywhere never decodes, and never reads or writes out of bounds
    // (ASan holds the second half).
    const StarterFile &f = starter_file(0);
    const uint8_t *s = starter_packed() + f.offset;
    bool refused = true;
    for (uint32_t n = 0; n < f.packed_bytes; n++) refused = refused && unpack(s, n) == -1;
    CHECK(refused);
    CHECK_EQ(unpack(s, f.packed_bytes), int32_t(f.raw_bytes));
}

TEST(starter_pack_matches_content_starter) {
    char root[512];
    CHECK(starter_dir(root, sizeof root));
    CHECK(starter_project_count() >= 10);

    // Every packed file is the file on disk, byte for byte, and fits the buffer the app unpacks
    // into (Storage's file_, kBankMaxBytes).
    int files = 0;
    for (int p = 0; p < starter_project_count(); p++) {
        const StarterProject &project = starter_project(p);
        CHECK(project.file_count > 0);
        bool project_last = false;
        for (int i = 0; i < project.file_count; i++) {
            const StarterFile &f = starter_file(project.first_file + i);
            CHECK(f.raw_bytes <= kBankMaxBytes);
            const int32_t got = starter_unpack(f, g_out, kBankMaxBytes);
            const int32_t disk = read_disk(root, project.name, f.leaf);
            const bool same = got >= 0 && got == disk &&
                              std::memcmp(g_out, g_disk, size_t(got)) == 0;
            CHECK(same);
            if (!same) {
                std::printf("    %s/%s differs from content/starter: run "
                            "python3 tools/starter_pack.py\n", project.name, f.leaf);
            }
            project_last = std::strcmp(f.leaf, "PROJECT.BIN") == 0;
            files++;
        }
        // PROJECT.BIN last: a card pulled midway leaves a folder that is not a project.
        CHECK(project_last);
    }
    CHECK_EQ(files, starter_file_count());

    // And every folder in content/starter/projects is packed, with every file it holds.
    DIR *dir = opendir(root);
    CHECK(dir != nullptr);
    if (!dir) return;
    int folders = 0;
    while (dirent *e = readdir(dir)) {
        if (e->d_name[0] == '.') continue;
        folders++;
        int found = -1;
        for (int p = 0; p < starter_project_count(); p++) {
            if (std::strcmp(starter_project(p).name, e->d_name) == 0) found = p;
        }
        CHECK(found >= 0);
        if (found < 0) {
            std::printf("    %s is not packed: run python3 tools/starter_pack.py\n", e->d_name);
            continue;
        }
        char sub[1024];
        std::snprintf(sub, sizeof sub, "%s/%s", root, e->d_name);
        DIR *inner = opendir(sub);
        CHECK(inner != nullptr);
        if (!inner) continue;
        while (dirent *g = readdir(inner)) {
            if (g->d_name[0] == '.') continue;
            const StarterProject &project = starter_project(found);
            bool packed = false;
            for (int i = 0; i < project.file_count; i++) {
                packed = packed || std::strcmp(starter_file(project.first_file + i).leaf,
                                               g->d_name) == 0;
            }
            CHECK(packed);
            if (!packed) std::printf("    %s/%s is not packed\n", e->d_name, g->d_name);
        }
        closedir(inner);
    }
    closedir(dir);
    CHECK_EQ(folders, starter_project_count());
}

TEST(starter_unpack_refuses_a_short_buffer) {
    const StarterFile &f = starter_file(0);
    CHECK_EQ(starter_unpack(f, g_out, f.raw_bytes - 1), -1);
    CHECK_EQ(starter_unpack(f, g_out, f.raw_bytes), int32_t(f.raw_bytes));
}

// --- ADD STARTERS: app/storage.cpp writes them to the card ---------------------------------

namespace {

uint8_t g_card[1 << 18];

void starter_path(char *out, int max, const char *project, const char *leaf) {
    std::snprintf(out, size_t(max), "/ENAGA/DATA/STRATA/PROJECTS/%s%s%s", project,
                  leaf != nullptr ? "/" : "", leaf != nullptr ? leaf : "");
}

// Every file of starter project `p` on the card, as packed.
bool on_card_as_packed(int p) {
    const StarterProject &project = starter_project(p);
    for (int i = 0; i < project.file_count; i++) {
        const StarterFile &f = starter_file(project.first_file + i);
        char path[256];
        starter_path(path, sizeof path, project.name, f.leaf);
        const int32_t got = FakeHost::the().read_file(path, g_card, sizeof g_card);
        if (got != int32_t(f.raw_bytes) || starter_unpack(f, g_out, sizeof g_out) != got ||
            std::memcmp(g_card, g_out, size_t(got)) != 0) {
            return false;
        }
    }
    return true;
}

// The message ADD STARTERS hands out once done, or "" when it has none.
const char *starters_said() {
    const char *m = test::storage().take_starters_message();
    return m != nullptr ? m : "";
}

}  // namespace

TEST(storage_add_starters_writes_every_starter_project) {
    test::fresh();
    const bool dirty = test::storage().dirty();
    char name[32];
    std::snprintf(name, sizeof name, "%s", test::storage().project_name());
    CHECK(test::storage().request_starters());
    CHECK(test::storage().project_op_pending());
    // A second ask while one runs is refused, not queued twice.
    CHECK(!test::storage().request_starters());
    CHECK(test::pump_until_idle(4000));
    CHECK(!test::storage().project_op_pending());
    CHECK(test::storage().last_error() == nullptr);
    for (int p = 0; p < starter_project_count(); p++) CHECK(on_card_as_packed(p));
    CHECK_EQ(std::strcmp(starters_said(), "ADDED 10 STARTERS"), 0);
    CHECK_EQ(std::strcmp(starters_said(), ""), 0);   // said once
    // The project in RAM is not touched.
    CHECK_EQ(std::strcmp(test::storage().project_name(), name), 0);
    CHECK_EQ(test::storage().dirty(), dirty);
    // And one of them opens.
    CHECK(test::storage().request_open("TECHNO"));
    CHECK(test::pump_until_idle());
    CHECK(test::storage().last_error() == nullptr);
    CHECK_EQ(std::strcmp(test::storage().project_name(), "TECHNO"), 0);
}

TEST(storage_add_starters_leaves_a_project_already_there) {
    test::fresh();
    FakeHost &host = FakeHost::the();
    char path[256];
    // TECHNO saved with the user's changes, and DEEP's interrupted save (only the .TMP).
    starter_path(path, sizeof path, "TECHNO", "PROJECT.BIN");
    CHECK(host.write_file(path, "mine", 4));
    starter_path(path, sizeof path, "TECHNO", "KIT.BIN");
    CHECK(host.write_file(path, "mine", 4));
    starter_path(path, sizeof path, "DEEP", "PROJECT.BIN.TMP");
    CHECK(host.write_file(path, "mine", 4));
    // DUB half written by an earlier ADD STARTERS the card was pulled from: no PROJECT.BIN.
    starter_path(path, sizeof path, "DUB", "KIT.BIN");
    CHECK(host.write_file(path, "half", 4));
    CHECK(test::storage().request_starters());
    CHECK(test::pump_until_idle(4000));
    CHECK_EQ(std::strcmp(starters_said(), "ADDED 8 2 THERE"), 0);
    starter_path(path, sizeof path, "TECHNO", "KIT.BIN");
    CHECK_EQ(host.file_bytes(path), 4);
    starter_path(path, sizeof path, "TECHNO", "BANK_A.BIN");
    CHECK(!host.has_file(path));
    starter_path(path, sizeof path, "DEEP", "PROJECT.BIN");
    CHECK(!host.has_file(path));
    CHECK(on_card_as_packed(2));   // DUB, written over
    // Again: nothing left to add.
    CHECK(test::storage().request_starters());
    CHECK(test::pump_until_idle(4000));
    CHECK_EQ(std::strcmp(starters_said(), "STARTERS ALL THERE"), 0);
}

TEST(storage_add_starters_says_why_it_stopped) {
    test::fresh();
    FakeHost &host = FakeHost::the();
    host.set_full(true);
    CHECK(test::storage().request_starters());
    CHECK(test::pump_until_idle(4000));
    host.set_full(false);
    CHECK_EQ(std::strcmp(starters_said(), "STARTERS FAILED CARD FULL"), 0);
    // The first project's PROJECT.BIN never landed, so it is no project and a retry writes it.
    char path[256];
    starter_path(path, sizeof path, starter_project(0).name, "PROJECT.BIN");
    CHECK(!host.has_file(path));
    CHECK(test::storage().request_starters());
    CHECK(test::pump_until_idle(4000));
    CHECK_EQ(std::strcmp(starters_said(), "ADDED 10 STARTERS"), 0);
    // No card: refused at once.
    host.set_card(false);
    test::storage().on_card(false);
    CHECK(!test::storage().request_starters());
    host.set_card(true);
    test::storage().on_card(true);
    CHECK(test::settle());
}

TEST(storage_add_starters_stops_with_the_app) {
    // Another app chosen half way: the background job returns at its next yield, writing
    // nothing more, and the starters already there are kept.
    test::fresh();
    FakeHost &host = FakeHost::the();
    CHECK(test::storage().request_starters());
    for (int i = 0; i < 4; i++) {
        test::storage().service();
        host.worker_slice();
    }
    CHECK(host.worker_active());
    const int saves = host.saves();
    CHECK(host.worker_wind_up());
    CHECK(!host.worker_active());
    CHECK_EQ(host.saves(), saves);
}

TEST(storage_add_starters_writes_one_file_between_yields) {
    test::fresh();
    FakeHost &host = FakeHost::the();
    const int before = host.saves();
    CHECK(test::storage().request_starters());
    for (int i = 0; i < 6; i++) {
        test::storage().service();
        host.worker_slice();
    }
    // A pass to start the background job, then one file a slice: it gives way after every file,
    // never holding Enaga's main loop for the whole set.
    CHECK_EQ(host.worker_starts(), 1);
    CHECK(host.saves() - before <= 6);
    CHECK(host.saves() - before >= 4);
    CHECK(test::storage().busy_text() != nullptr);
    CHECK_EQ(std::strncmp(test::storage().busy_text(), "STARTERS 1/10", 13), 0);
    CHECK(test::pump_until_idle(4000));
}
