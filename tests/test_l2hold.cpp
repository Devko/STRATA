// Tests for L2 HOLD (app/l2hold.hpp): which register writes each mode makes, and when.
//
// The register is the fake host's (tests/fakehost.hpp, "L2CFG"): it keeps L2MODE and L2CC as the
// chip does and counts the writes. What is pinned: the audio path never runs with L2 frozen
// (audio_enter thaws whenever the main context may have frozen it), the main context's stretch
// is frozen again after every block it holds, OFF writes nothing, a missing L2 cache makes the
// whole thing inert, and init() thaws what an earlier run left frozen.
#include "check.hpp"

#include <cstring>

#include "fakehost.hpp"
#include "l2hold.hpp"

using namespace strata;
using strata::test::FakeHost;

namespace {

FakeHost &host() { return FakeHost::the(); }

// One audio block, as Strata::audio() wraps the engine: true if L2 allocated all through it.
bool block(L2Holder &l2) {
    l2.audio_enter();
    const bool allocating = !host().l2_frozen();
    l2.audio_leave();
    return allocating;
}

}  // namespace

TEST(l2hold_begin_keeps_the_mode_and_thaws) {
    host().reset();
    host().set_l2cfg(0x0101000Cu);                   // L2MODE 4, frozen: a run that crashed
    L2Holder l2;
    l2.begin(L2Hold::draw);
    CHECK(l2.usable());
    CHECK(!host().l2_frozen());
    CHECK_EQ(host().l2cfg(), 0x01010004u);           // the megamodule's bits untouched
    CHECK_EQ(host().l2cfg_writes(), 1);
    CHECK(l2.mode() == L2Hold::draw);
    CHECK(!l2.frozen());
}

TEST(l2hold_off_writes_nothing) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::off);
    const int writes = host().l2cfg_writes();
    for (int pass = 0; pass < 4; pass++) {
        CHECK(block(l2));
        l2.on_update();
        l2.after_update();
        l2.on_draw();
        CHECK(!host().l2_frozen());
    }
    l2.release();
    CHECK_EQ(host().l2cfg_writes(), writes);
}

TEST(l2hold_draw_freezes_from_the_draw_to_the_next_update) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::draw);
    l2.on_update();                                  // a light pass: nothing frozen
    l2.after_update();
    CHECK(!host().l2_frozen());
    CHECK(block(l2));
    CHECK(!host().l2_frozen());
    l2.on_draw();                                    // the draw and Enaga's convert after it
    CHECK(host().l2_frozen());
    CHECK(l2.frozen());
    CHECK(block(l2));                                // a block inside the draw allocates ...
    CHECK(host().l2_frozen());                       // ... and the draw goes on frozen
    CHECK(block(l2));
    CHECK(host().l2_frozen());
    l2.on_update();                                  // the next pass ends the stretch
    CHECK(!host().l2_frozen());
    CHECK(!l2.frozen());
    const int writes = host().l2cfg_writes();
    CHECK(block(l2));                                // and a block outside it writes nothing
    l2.on_update();
    CHECK_EQ(host().l2cfg_writes(), writes);
}

TEST(l2hold_app_freezes_update_and_the_draw) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::app);
    l2.on_update();                                  // STRATA's own pass
    CHECK(host().l2_frozen());
    CHECK(block(l2));                                // a block inside update()
    CHECK(host().l2_frozen());
    l2.after_update();                               // Enaga's polls and the sleep allocate
    CHECK(!host().l2_frozen());
    const int writes = host().l2cfg_writes();
    CHECK(block(l2));                                // a block in the sleep writes nothing
    CHECK_EQ(host().l2cfg_writes(), writes);
    l2.on_update();
    l2.after_update();
    l2.on_draw();                                    // the draw, convert and the sleep after it
    CHECK(host().l2_frozen());
    CHECK(block(l2));
    CHECK(host().l2_frozen());
    l2.on_update();                                  // held on into the next update() ...
    CHECK(host().l2_frozen());
    l2.after_update();                               // ... and thawed at its end
    CHECK(!host().l2_frozen());
}

TEST(l2hold_main_freezes_after_every_block) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::main);
    CHECK(!host().l2_frozen());                      // nothing before the first update()
    l2.on_update();
    CHECK(host().l2_frozen());
    for (int i = 0; i < 3; i++) {
        CHECK(block(l2));
        CHECK(host().l2_frozen());
        l2.on_update();
        l2.after_update();
        l2.on_draw();
        CHECK(host().l2_frozen());
    }
    // Two writes a block, none a pass once held.
    const int writes = host().l2cfg_writes();
    CHECK(block(l2));
    l2.on_update();
    CHECK_EQ(host().l2cfg_writes(), writes + 2);
}

// The Enaga menu pauses update() and draw() but not audio(): after kStaleBlocks blocks with no
// update() audio() leaves L2 thawed, and the next update() holds it again.
TEST(l2hold_thaws_when_update_stops_coming) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::main);
    l2.on_update();
    for (uint32_t i = 1; i < L2Holder::kStaleBlocks; i++) {
        CHECK(block(l2));
        if (!host().l2_frozen()) break;
    }
    CHECK(host().l2_frozen());                       // held for kStaleBlocks - 1 blocks
    CHECK(block(l2));
    CHECK(!host().l2_frozen());                      // then left thawed
    for (int i = 0; i < 100; i++) CHECK(block(l2));
    CHECK(!host().l2_frozen());
    l2.on_update();                                  // the menu closes
    CHECK(host().l2_frozen());
    CHECK(block(l2));
    CHECK(host().l2_frozen());

    // DRAW: a menu opened after a draw, before the next update(), thaws the same way.
    l2.set_mode(L2Hold::draw);
    l2.on_update();
    l2.on_draw();
    for (uint32_t i = 0; i < L2Holder::kStaleBlocks; i++) CHECK(block(l2));
    CHECK(!host().l2_frozen());
}

TEST(l2hold_release_and_a_new_mode_thaw_at_once) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::main);
    l2.on_update();
    CHECK(host().l2_frozen());
    l2.release();                                    // stop()
    CHECK(!host().l2_frozen());
    CHECK(l2.mode() == L2Hold::main);
    CHECK(block(l2));
    CHECK(!host().l2_frozen());                      // released: the block does not freeze it again
    l2.on_update();
    CHECK(host().l2_frozen());                       // the mode holds again on the next pass
    l2.set_mode(L2Hold::draw);                       // SETUP's C
    CHECK(!host().l2_frozen());
    l2.on_update();
    CHECK(!host().l2_frozen());
    l2.set_mode(L2Hold::off);
    l2.on_draw();
    CHECK(!host().l2_frozen());
}

// An interrupt between the main context's flag and its register write: the block still runs
// allocating, and what the main context meant is what holds afterwards.
TEST(l2hold_a_block_between_the_flags_and_the_write) {
    host().reset();
    L2Holder l2;
    l2.begin(L2Hold::draw);
    l2.on_draw();
    // A thaw that has begun (held cleared, the register not yet written): audio_leave must not
    // freeze again behind it. Modelled by releasing between the two halves of a block.
    l2.audio_enter();
    CHECK(!host().l2_frozen());
    l2.release();
    l2.audio_leave();
    CHECK(!host().l2_frozen());
}

TEST(l2hold_without_an_l2_cache_is_inert) {
    host().reset();
    host().set_l2cfg(0x01010000u);                   // L2MODE 0: all of L2 is RAM
    L2Holder l2;
    l2.begin(L2Hold::main);
    CHECK(!l2.usable());
    CHECK_EQ(host().l2cfg_writes(), 0);
    l2.on_update();
    l2.on_draw();
    CHECK(block(l2));
    l2.release();
    CHECK_EQ(host().l2cfg_writes(), 0);
}

// The manual and SETUP's screenshot say APP at every start.
TEST(l2hold_starts_at_app) {
    CHECK(kL2HoldDefault == L2Hold::app);
    host().reset();
    L2Holder l2;
    l2.begin(kL2HoldDefault);
    CHECK(l2.mode() == L2Hold::app);
}

TEST(l2hold_names_its_modes) {
    CHECK(std::strcmp(l2hold_name(L2Hold::off), "OFF") == 0);
    CHECK(std::strcmp(l2hold_name(L2Hold::draw), "DRAW") == 0);
    CHECK(std::strcmp(l2hold_name(L2Hold::app), "APP") == 0);
    CHECK(std::strcmp(l2hold_name(L2Hold::main), "MAIN") == 0);
}
