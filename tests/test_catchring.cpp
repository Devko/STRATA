// CATCH's ring (core/catchring.hpp): the window it takes, the LEN a key-up gives, and the
// oldest hit giving way. The gesture is in tests/test_ui.cpp (ui_catch_writes_what_was_played_with_rec_off).
#include "check.hpp"

#include "catchring.hpp"

using namespace strata;

namespace {

CatchHit hit_at(uint32_t tick, uint8_t note, uint32_t origin = 0, bool held = false) {
    CatchHit h;
    h.hit.tick = tick;
    h.down.tick = tick;
    h.origin = origin;
    h.note = note;
    h.velocity = 100;
    h.held = held;
    return h;
}

CatchRing g_ring;
CatchHit g_out[kCatchHits];

}  // namespace

TEST(catch_window_starts_a_pass_before_the_one_playing) {
    CHECK_EQ(catch_window_start(0, 384), 0u);
    CHECK_EQ(catch_window_start(383, 384), 0u);
    CHECK_EQ(catch_window_start(384, 384), 0u);          // pass 2: from the first
    CHECK_EQ(catch_window_start(800, 384), 384u);        // pass 3: from pass 2
    CHECK_EQ(catch_window_start(1152, 384), 768u);
    CHECK_EQ(catch_window_start(500, 0), 0u);
}

TEST(catch_window_keeps_its_origin_and_ticks_oldest_first) {
    g_ring.clear();
    g_ring.add(2, hit_at(10, 60));
    g_ring.add(2, hit_at(400, 62));
    g_ring.add(2, hit_at(500, 64, 7));                   // another pattern's
    g_ring.add(2, hit_at(900, 65));
    g_ring.add(3, hit_at(450, 70));
    const int n = g_ring.window(2, 0, 384, 1000, g_out, kCatchHits);
    CHECK_EQ(n, 2);
    CHECK_EQ(int(g_out[0].note), 62);
    CHECK_EQ(int(g_out[1].note), 65);
    CHECK_EQ(g_ring.window(2, 0, 0, 100, g_out, kCatchHits), 1);
    CHECK_EQ(g_ring.window(2, 0, 0, 1000, g_out, 1), 1);           // `max` holds
    CHECK_EQ(g_ring.window(9, 0, 0, 1000, g_out, kCatchHits), 0);  // no such track
}

TEST(catch_a_key_up_gives_its_latest_press_a_length_once) {
    g_ring.clear();
    g_ring.add(0, hit_at(0, 60, 0, true));
    g_ring.add(0, hit_at(96, 60, 0, true));
    Stamp down;
    CHECK(g_ring.find_held(0, 60, down));
    CHECK_EQ(down.tick, 96u);                            // the newest press of the note
    g_ring.set_length(0, 60, 12);
    CHECK(!g_ring.find_held(0, 60, down));               // measured: no second key-up
    CHECK(!g_ring.find_held(0, 61, down));
    const int n = g_ring.window(0, 0, 0, 1000, g_out, kCatchHits);
    CHECK_EQ(n, 2);
    CHECK(!g_out[0].has_length);
    CHECK(g_out[1].has_length);
    CHECK_EQ(int(g_out[1].length), 12);
    // A drum hit has no key-up to wait for.
    g_ring.add(1, hit_at(0, 36));
    CHECK(!g_ring.find_held(1, 36, down));
}

TEST(catch_a_full_ring_lets_the_oldest_go) {
    g_ring.clear();
    for (int i = 0; i < kCatchHits + 10; i++) g_ring.add(4, hit_at(uint32_t(i), uint8_t(i & 127)));
    CHECK_EQ(g_ring.count(4), kCatchHits);
    const int n = g_ring.window(4, 0, 0, 100000, g_out, kCatchHits);
    CHECK_EQ(n, kCatchHits);
    CHECK_EQ(g_out[0].hit.tick, 10u);
    CHECK_EQ(g_out[n - 1].hit.tick, uint32_t(kCatchHits + 9));
    g_ring.clear_track(4);
    CHECK_EQ(g_ring.count(4), 0);
}
