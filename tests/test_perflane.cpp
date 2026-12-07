// Tests for the PERF lane's pure half (core/perflane): which moves are valid, the order they keep,
// the chain edits that carry them, a song bar placed on its entry, the ramp, and PROJECT.BIN's
// section 11, including what an older build sees of a file that has it.
#include "check.hpp"

#include "arrrec.hpp"
#include "perffx.hpp"
#include "perflane.hpp"
#include "project.hpp"
#include "queue.hpp"

#include <cstring>

using namespace strata;

namespace {

// Projects are about 1 MiB and a stack frame is capped at 16 KiB (CLAUDE.md).
Project g_project;
Project g_read;
uint8_t g_file[kBankMaxBytes];
uint8_t g_plain[kBankMaxBytes];
PerfLane g_lane;

PerfMove move(uint8_t entry, uint16_t at, MoveKind kind, uint8_t a = 0, uint8_t b = 0,
              uint16_t len = 0) {
    PerfMove m;
    m.entry = entry;
    m.at = at;
    m.kind = uint8_t(kind);
    m.a = a;
    m.b = b;
    m.len = len;
    return m;
}

// Three entries: A01 x1, A02 x2, A03 x4, every pattern 16 steps.
void three_entries(Project &project) {
    project_init(project);
    for (int s = 0; s < 3; s++) project.patterns[0][s].master_length = 16;
    project.chain[0] = ChainEntry{0, 0, 1, 0};
    project.chain[1] = ChainEntry{0, 1, 2, 0};
    project.chain[2] = ChainEntry{0, 2, 4, 0};
    project.settings.chain_length = 3;
}

bool same_move(const PerfMove &a, const PerfMove &b) {
    return a.entry == b.entry && a.at == b.at && a.kind == b.kind && a.a == b.a && a.b == b.b &&
           a.len == b.len;
}

uint16_t u16_at(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t u32_at(const uint8_t *p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// A section's bytes in a container, by id: false when the table has no such id.
bool section_of(const uint8_t *file, uint16_t id, const uint8_t **at, uint32_t *size) {
    const int count = u16_at(file + 6);
    for (int i = 0; i < count; i++) {
        const uint8_t *entry = file + kHeaderBytes + uint32_t(i) * kSectionEntryBytes;
        if (u16_at(entry) != id) continue;
        *at = file + kHeaderBytes + u32_at(entry + 4);
        *size = u32_at(entry + 8);
        return true;
    }
    return false;
}

}  // namespace

TEST(perflane_moves_are_checked_kind_by_kind) {
    CHECK(perf_move_valid(move(0, 0, MoveKind::fx, uint8_t(PerfFx::echo_riser), 127, 64)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::fx, 0, 0, 16)));            // FX off
    CHECK(!perf_move_valid(move(0, 0, MoveKind::fx, uint8_t(PerfFx::morph), 64)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::fx, uint8_t(PerfFx::looper), 64)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::fx, 1, 128)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::energy, 1)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::energy, 129)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::energy, 0)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::energy, 130)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::morph, 127)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::morph, 128)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::macro, 3, 127)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::macro, 4, 0)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::fill, 0, 0, 1)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::fill, 0, 0, 0)));         // a hold has a length
    CHECK(perf_move_valid(move(0, 0, MoveKind::repeat, 6, 1, 4)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::repeat, 7, 0, 4)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::repeat, 2, 2, 4)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::live_rnd, 5, 0xFF)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::live_rnd, 6, 0xFF)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::mutes, 0, 7)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::mutes, 0, 8)));
    CHECK(perf_move_valid(move(0, 0, MoveKind::mutes, 1, 0xFF)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::mutes, 2, 0)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::none)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::count)));
    CHECK(!perf_move_valid(move(64, 0, MoveKind::morph, 1)));             // no entry 65
    CHECK(!perf_move_valid(move(0, kPerfLaneStepsMax + 1, MoveKind::morph, 1)));
    CHECK(!perf_move_valid(move(0, 0, MoveKind::morph, 1, 0, kPerfLaneStepsMax + 1)));
}

TEST(perflane_moves_keep_entry_then_step_order_and_a_step_keeps_the_order_they_came_in) {
    perf_lane_clear(g_lane);
    CHECK(perf_lane_add(g_lane, move(1, 8, MoveKind::morph, 1)));
    CHECK(perf_lane_add(g_lane, move(0, 4, MoveKind::morph, 2)));
    CHECK(perf_lane_add(g_lane, move(1, 0, MoveKind::morph, 3)));
    CHECK(perf_lane_add(g_lane, move(1, 8, MoveKind::morph, 4)));
    CHECK(!perf_lane_add(g_lane, move(1, 8, MoveKind::none, 4)));
    CHECK_EQ(int(g_lane.count), 4);
    CHECK_EQ(int(g_lane.moves[0].a), 2);
    CHECK_EQ(int(g_lane.moves[1].a), 3);
    CHECK_EQ(int(g_lane.moves[2].a), 1);
    CHECK_EQ(int(g_lane.moves[3].a), 4);
    CHECK_EQ(perf_lane_first(g_lane, 0), 0);
    CHECK_EQ(perf_lane_first(g_lane, 1), 1);
    CHECK_EQ(perf_lane_first(g_lane, 2), 4);
    // Full at 256.
    perf_lane_clear(g_lane);
    for (int i = 0; i < kPerfLaneMoves; i++) CHECK(perf_lane_add(g_lane, move(0, uint16_t(i), MoveKind::fill, 0, 0, 1)));
    CHECK(!perf_lane_add(g_lane, move(0, 0, MoveKind::fill, 0, 0, 1)));
    CHECK_EQ(int(g_lane.count), kPerfLaneMoves);
}

TEST(perflane_moves_stay_with_their_sections_through_chain_edits) {
    three_entries(g_project);
    PerfLane &lane = g_project.perf_lane;
    CHECK(perf_lane_add(lane, move(0, 2, MoveKind::morph, 10)));
    CHECK(perf_lane_add(lane, move(1, 3, MoveKind::morph, 11)));
    CHECK(perf_lane_add(lane, move(2, 4, MoveKind::morph, 12)));

    // Insert before entry 2: its moves and entry 3's move one on.
    CHECK(chain_insert(g_project, 1, 0, 5, 1, 0));
    CHECK_EQ(int(lane.count), 3);
    CHECK_EQ(int(lane.moves[0].entry), 0);
    CHECK_EQ(int(lane.moves[1].entry), 2);
    CHECK_EQ(int(lane.moves[1].a), 11);
    CHECK_EQ(int(lane.moves[2].entry), 3);

    // Remove what was entry 2 (now 3): its move goes, the later ones come back.
    CHECK(chain_remove(g_project, 2));
    CHECK_EQ(int(lane.count), 2);
    CHECK_EQ(int(lane.moves[0].a), 10);
    CHECK_EQ(int(lane.moves[1].a), 12);
    CHECK_EQ(int(lane.moves[1].entry), 2);

    // Overwriting an entry's pattern keeps its moves.
    CHECK(chain_set(g_project, 2, 0, 7, 3, 0));
    CHECK_EQ(int(lane.count), 2);

    // A move past the chain's end goes with any edit (the chain is cut back to its prefix).
    CHECK(perf_lane_add(lane, move(9, 0, MoveKind::morph, 13)));
    CHECK(chain_set(g_project, 0, 0, 0, 1, 0));
    CHECK_EQ(int(lane.count), 2);

    // An insert at 64 entries' edge pushes the last entry's moves off with it.
    perf_lane_clear(g_lane);
    CHECK(perf_lane_add(g_lane, move(63, 0, MoveKind::morph, 1)));
    CHECK(perf_lane_add(g_lane, move(62, 0, MoveKind::morph, 2)));
    perf_lane_entry_inserted(g_lane, 10);
    CHECK_EQ(int(g_lane.count), 1);
    CHECK_EQ(int(g_lane.moves[0].entry), 63);
    CHECK_EQ(int(g_lane.moves[0].a), 2);
}

TEST(perflane_a_song_bar_lands_on_the_entry_that_plays_it) {
    three_entries(g_project);
    // Bars: entry 1 is bar 0, entry 2 bars 1-2, entry 3 bars 3-6.
    CHECK(perf_lane_add_at_bar(g_project, 0, 15, move(0, 0, MoveKind::fill, 0, 0, 1)));
    CHECK(perf_lane_add_at_bar(g_project, 2, 4, move(0, 0, MoveKind::morph, 64)));
    CHECK(perf_lane_add_at_bar(g_project, 6, 0, move(0, 0, MoveKind::energy, 65)));
    CHECK(!perf_lane_add_at_bar(g_project, 7, 0, move(0, 0, MoveKind::energy, 65)));
    CHECK(!perf_lane_add_at_bar(g_project, 1, 16, move(0, 0, MoveKind::energy, 65)));
    const PerfLane &lane = g_project.perf_lane;
    CHECK_EQ(int(lane.count), 3);
    CHECK_EQ(int(lane.moves[0].entry), 0);
    CHECK_EQ(int(lane.moves[0].at), 15);
    CHECK_EQ(int(lane.moves[1].entry), 1);
    CHECK_EQ(int(lane.moves[1].at), 20);   // the second pass, step 5
    CHECK_EQ(int(lane.moves[2].entry), 2);
    CHECK_EQ(int(lane.moves[2].at), 48);
}

TEST(perflane_a_ramp_rides_from_where_it_is_and_ends_exactly_on_its_value) {
    MoveRamp ramp;
    move_ramp_start(ramp, 0, 127, 384, 1000);
    CHECK(ramp.on);
    CHECK_EQ(move_ramp_at(ramp, 1000), 0);
    CHECK_NEAR(float(move_ramp_at(ramp, 1192)), 63.5f, 1.0f);
    CHECK(ramp.on);
    CHECK_EQ(move_ramp_at(ramp, 1384), 127);
    CHECK(!ramp.on);
    // Down, and a length of 0 is a jump on the next reading.
    move_ramp_start(ramp, 40, -64, 96, 0);
    CHECK_NEAR(float(move_ramp_at(ramp, 48)), -12.0f, 1.0f);
    CHECK_EQ(move_ramp_at(ramp, 96), -64);
    move_ramp_start(ramp, 3, 9, 0, 50);
    CHECK_EQ(move_ramp_at(ramp, 51), 9);
    // A transport that jumped back starts it again from there.
    move_ramp_start(ramp, 0, 100, 100, 500);
    CHECK_EQ(move_ramp_at(ramp, 10), 0);
    CHECK_EQ(move_ramp_at(ramp, 60), 50);
}

TEST(perflane_a_project_without_moves_is_the_file_it_always_was) {
    three_entries(g_project);
    uint32_t written = 0;
    CHECK_EQ(int(project_write(g_project, g_file, sizeof g_file, &written)), int(SerializeResult::ok));
    CHECK_EQ(written, project_bytes());
    CHECK_EQ(project_bytes(g_project), project_bytes());
    CHECK_EQ(int(u16_at(g_file + 6)), 10);   // ten sections, no lane
}

TEST(perflane_section_11_round_trips_and_an_older_build_reads_the_same_ten_sections) {
    three_entries(g_project);
    uint32_t plain = 0;
    CHECK_EQ(int(project_write(g_project, g_plain, sizeof g_plain, &plain)), int(SerializeResult::ok));
    PerfLane &lane = g_project.perf_lane;
    CHECK(perf_lane_add(lane, move(0, 15, MoveKind::fill, 0, 0, 1)));
    CHECK(perf_lane_add(lane, move(1, 0, MoveKind::fx, uint8_t(PerfFx::echo_riser), 127, 32)));
    CHECK(perf_lane_add(lane, move(1, 31, MoveKind::fx, 0, 0, 1)));
    CHECK(perf_lane_add(lane, move(2, 0, MoveKind::energy, 97, 0, 64)));
    CHECK(perf_lane_add(lane, move(2, 8, MoveKind::repeat, 3, 1, 4)));
    CHECK(perf_lane_add(lane, move(2, 16, MoveKind::live_rnd, 4, 0x3C)));
    CHECK(perf_lane_add(lane, move(2, 20, MoveKind::mutes, 1, 0x81)));
    CHECK(perf_lane_add(lane, move(2, 40, MoveKind::macro, 2, 90, 16)));
    CHECK(perf_lane_add(lane, move(2, 60, MoveKind::morph, 127, 0, 4)));
    uint32_t written = 0;
    CHECK_EQ(int(project_write(g_project, g_file, sizeof g_file, &written)), int(SerializeResult::ok));
    CHECK_EQ(written, project_bytes(g_project));
    CHECK_EQ(written, plain + kSectionEntryBytes + kPerfLaneHeadBytes + 9u * kPerfLaneRecordBytes);
    // Too small a buffer is refused untouched.
    CHECK_EQ(int(project_write(g_project, g_file, written - 1, nullptr)),
             int(SerializeResult::buffer_too_small));

    CHECK_EQ(int(project_read(g_read, g_file, written)), int(SerializeResult::ok));
    CHECK_EQ(int(g_read.perf_lane.count), 9);
    for (int i = 0; i < 9; i++) CHECK(same_move(g_read.perf_lane.moves[i], lane.moves[i]));

    // What an older build asks for, sections 1-10, is byte for byte the file without the lane.
    CHECK_EQ(int(u16_at(g_file + 6)), 11);
    for (uint16_t id = 1; id <= 10; id++) {
        const uint8_t *a = nullptr;
        const uint8_t *b = nullptr;
        uint32_t size_a = 0;
        uint32_t size_b = 0;
        CHECK(section_of(g_plain, id, &a, &size_a));
        CHECK(section_of(g_file, id, &b, &size_b));
        CHECK_EQ(size_a, size_b);
        CHECK(std::memcmp(a, b, size_a) == 0);
    }

    // And the lane-less file reads as no moves into a project that had some.
    CHECK_EQ(int(project_read(g_read, g_plain, plain)), int(SerializeResult::ok));
    CHECK_EQ(int(g_read.perf_lane.count), 0);
}

TEST(perflane_the_reader_drops_damage_move_by_move_and_skips_a_newer_layout) {
    uint8_t section[kPerfLaneHeadBytes + 4 * 10];
    // A newer writer's 10-byte records: the first 8 are read, the rest skipped.
    section[0] = kPerfLaneLayout;
    section[1] = 10;
    section[2] = 4;
    section[3] = 0;
    const PerfMove moves[4] = {
        move(3, 7, MoveKind::morph, 5),
        move(1, 2, MoveKind::energy, 0),   // damage: ENERGY's byte 0 is not a value
        move(1, 1, MoveKind::fill, 0, 0, 2),
        move(0, 9, MoveKind(42), 1),        // a kind this build does not know
    };
    for (int i = 0; i < 4; i++) {
        uint8_t *p = section + kPerfLaneHeadBytes + i * 10;
        p[0] = moves[i].entry;
        p[1] = uint8_t(moves[i].at);
        p[2] = uint8_t(moves[i].at >> 8);
        p[3] = moves[i].kind;
        p[4] = moves[i].a;
        p[5] = moves[i].b;
        p[6] = uint8_t(moves[i].len);
        p[7] = uint8_t(moves[i].len >> 8);
        p[8] = 0xEE;
        p[9] = 0xEE;
    }
    CHECK(perf_lane_read(g_lane, section, sizeof section));
    CHECK_EQ(int(g_lane.count), 2);
    CHECK(same_move(g_lane.moves[0], moves[2]));   // sorted
    CHECK(same_move(g_lane.moves[1], moves[0]));

    // Short for what it declares: damage.
    CHECK(!perf_lane_read(g_lane, section, sizeof section - 1));
    CHECK_EQ(int(g_lane.count), 0);
    CHECK(!perf_lane_read(g_lane, section, 3));
    // Records shorter than this build's: damage.
    section[1] = 7;
    CHECK(!perf_lane_read(g_lane, section, sizeof section));
    // A layout this build does not know: no moves, not damage.
    section[1] = 10;
    section[0] = 1;
    CHECK(perf_lane_read(g_lane, section, sizeof section));
    CHECK_EQ(int(g_lane.count), 0);
}

TEST(perflane_a_file_drops_moves_past_its_chain) {
    three_entries(g_project);
    CHECK(perf_lane_add(g_project.perf_lane, move(1, 0, MoveKind::morph, 1)));
    CHECK(perf_lane_add(g_project.perf_lane, move(7, 0, MoveKind::morph, 2)));   // no entry 8
    uint32_t written = 0;
    CHECK_EQ(int(project_write(g_project, g_file, sizeof g_file, &written)), int(SerializeResult::ok));
    CHECK_EQ(int(project_read(g_read, g_file, written)), int(SerializeResult::ok));
    CHECK_EQ(int(g_read.perf_lane.count), 1);
    CHECK_EQ(int(g_read.perf_lane.moves[0].a), 1);
}

TEST(perflane_arr_rec_empties_the_lane_and_arr_undo_swaps_it_back) {
    static ArrRec rec;
    static ArrBackup backup;
    rec = ArrRec{};
    backup = ArrBackup{};
    three_entries(g_project);
    CHECK(perf_lane_add(g_project.perf_lane, move(1, 0, MoveKind::morph, 1)));
    CHECK(arr_start(g_project, rec, backup));
    CHECK_EQ(int(g_project.perf_lane.count), 0);
    const ArrState s = arr_state(0, 0, 0, 0, 0, 0, 0, 13000, false);
    arr_pass_begin(rec, s, 0, 384);
    arr_pass_end(g_project, rec, 384);
    CHECK_EQ(arr_finish(g_project, rec, backup, 384), 1);
    CHECK_EQ(int(g_project.perf_lane.count), 0);
    CHECK(arr_undo(g_project, rec, backup));
    CHECK_EQ(int(g_project.perf_lane.count), 1);
    CHECK_EQ(int(g_project.perf_lane.moves[0].a), 1);
    CHECK(arr_undo(g_project, rec, backup));
    CHECK_EQ(int(g_project.perf_lane.count), 0);

    // A take that wrote nothing puts the old chain back, and its moves with it.
    three_entries(g_project);
    rec = ArrRec{};
    backup = ArrBackup{};
    CHECK(perf_lane_add(g_project.perf_lane, move(2, 0, MoveKind::morph, 3)));
    CHECK(arr_start(g_project, rec, backup));
    CHECK_EQ(arr_finish(g_project, rec, backup, 0), 0);
    CHECK_EQ(int(g_project.perf_lane.count), 1);
    CHECK_EQ(int(g_project.perf_lane.moves[0].a), 3);
}
