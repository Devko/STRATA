// LOUD (core/loud.hpp): the curve's shape, that the factory master is a point on it, and that a
// position reads back from the bytes it wrote. The knob on MIXER's CLIP page is in
// tests/test_ui.cpp (ui_loud_turns_the_four_master_bytes_together).
#include "check.hpp"

#include "buses.hpp"
#include "factory.hpp"
#include "loud.hpp"
#include "project.hpp"

using namespace strata;

TEST(loud_fields_are_the_masters_push_clip_mono_and_glue) {
    CHECK_EQ(kLoudPushField, int(MasterField::push));
    CHECK_EQ(kLoudClipField, int(MasterField::clip));
    CHECK_EQ(kLoudMonoField, int(MasterField::mono_low));
    CHECK_EQ(kLoudGlueField, int(MasterField::drum_glue));
}

TEST(loud_zero_is_a_new_projects_master_and_forty_the_factorys) {
    const ProjectSettings fresh;
    CHECK_EQ(loud_position(fresh.master), 0);

    static Project factory;
    static SceneSet scenes;
    static MacroSet macros;
    factory_project(factory, scenes, macros);
    CHECK_EQ(loud_position(factory.settings.master), kLoudFactory);
}

TEST(loud_climbs_every_byte_and_never_drops_one) {
    LoudBytes last = loud_curve(0);
    CHECK_EQ(int(last.push) + last.clip + last.mono + last.glue, 0);
    for (int p = 1; p <= kLoudMax; p++) {
        const LoudBytes now = loud_curve(p);
        CHECK(now.push >= last.push);
        CHECK(int(now.push) <= p);   // CLP's drive makes up the rest (core/loud.cpp)
        CHECK(now.clip >= last.clip);
        CHECK(now.mono >= last.mono);
        CHECK(now.glue >= last.glue);
        CHECK(now.clip <= 127 && now.mono <= 127 && now.glue <= 127);
        last = now;
    }
    // Clamped at both ends.
    CHECK_EQ(int(loud_curve(-5).push), 0);
    CHECK_EQ(int(loud_curve(400).push), int(loud_curve(kLoudMax).push));
}

TEST(loud_reads_back_what_it_wrote_and_knows_a_hand_turned_byte) {
    uint8_t master[kMasterFields] = {};
    int ties = 0;
    for (int p = 0; p <= kLoudMax; p++) {
        loud_apply(master, p);
        // Two neighbours can round to the same four bytes, which is the same sound: the first.
        const int back = loud_position(master);
        CHECK(back >= 0 && back <= p);
        CHECK(back == p || (loud_curve(back).push == loud_curve(p).push &&
                            loud_curve(back).clip == loud_curve(p).clip &&
                            loud_curve(back).glue == loud_curve(p).glue));
        ties += back != p ? 1 : 0;
        CHECK_EQ(loud_start(master), back);
    }
    CHECK(ties < 16);
    loud_apply(master, 64);
    master[kLoudClipField] = uint8_t(master[kLoudClipField] + 6);    // CLP turned on its page
    CHECK_EQ(loud_position(master), -1);
    // From its PSH: the first position that pushes as hard.
    const int start = loud_start(master);
    CHECK(loud_curve(start).push >= master[kLoudPushField]);
    CHECK(start == 0 || loud_curve(start - 1).push < master[kLoudPushField]);
    CHECK(start <= 64);
    // The other master bytes are LOUD's to leave alone.
    uint8_t other[kMasterFields];
    for (int i = 0; i < kMasterFields; i++) other[i] = uint8_t(10 + i);
    loud_apply(other, 90);
    for (int i = 0; i < kMasterFields; i++) {
        if (i == kLoudPushField || i == kLoudClipField || i == kLoudMonoField || i == kLoudGlueField) continue;
        CHECK_EQ(int(other[i]), 10 + i);
    }
}
