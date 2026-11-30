// core/autorec: AUTO REC's threshold steps, and the input meters' peak hold, CLIP latch and
// noise floor.
#include "check.hpp"

#include <cstdint>

#include "autorec.hpp"

using namespace strata;

TEST(autorec_threshold_steps_are_off_then_minus_60_to_minus_6_in_threes) {
    CHECK_EQ(auto_rec_db(0), 0);
    CHECK(auto_rec_gain(0) == 0.0f);
    CHECK_EQ(int(auto_rec_milli(0)), 0);
    CHECK_EQ(auto_rec_db(1), -60);
    CHECK_EQ(auto_rec_db(kAutoRecDefault), -36);
    CHECK_EQ(auto_rec_db(kAutoRecSteps - 1), -6);
    CHECK_EQ(auto_rec_db(kAutoRecSteps), 0);             // past the end: none
    CHECK_EQ(auto_rec_db(-1), 0);
    // The table against 10^(dB/20): -60 is a thousandth, -6 is half, each step 3 dB up.
    CHECK(auto_rec_gain(1) > 0.00099f && auto_rec_gain(1) < 0.00101f);
    CHECK(auto_rec_gain(kAutoRecSteps - 1) > 0.5011f && auto_rec_gain(kAutoRecSteps - 1) < 0.5013f);
    for (int i = 2; i < kAutoRecSteps; i++) {
        const float ratio = auto_rec_gain(i) / auto_rec_gain(i - 1);
        CHECK(ratio > 1.4124f && ratio < 1.4127f);
    }
    CHECK_EQ(int(auto_rec_milli(1)), 1);
    CHECK_EQ(int(auto_rec_milli(kAutoRecDefault)), 16);
    CHECK_EQ(int(auto_rec_milli(kAutoRecSteps - 1)), 501);
}

TEST(autorec_meter_holds_the_peak_for_a_second) {
    MeterHold m;
    m.update(500, 1000);
    m.update(100, 1500);
    CHECK_EQ(int(m.hold), 500);
    m.update(100, 1999);
    CHECK_EQ(int(m.hold), 500);
    m.update(100, 2000);                                  // a second on: the hold lets go
    CHECK_EQ(int(m.hold), 100);
    m.update(700, 2100);                                  // a higher one takes it at once
    CHECK_EQ(int(m.hold), 700);
}

TEST(autorec_meter_latches_clip_for_two_seconds) {
    MeterHold m;
    m.update(989, 0);
    CHECK(!m.clip(0));
    m.update(kMeterClipMilli, 100);
    m.update(10, 200);
    CHECK(m.clip(200));
    CHECK(m.clip(2099));
    CHECK(!m.clip(2100));
    m.reset();
    CHECK(!m.clip(2100));
}

TEST(autorec_meter_noise_floor_drops_at_once_and_rises_slowly) {
    MeterHold m;
    m.update(40, 0);
    CHECK_EQ(int(m.noise), 40);
    m.update(10, 50);
    CHECK_EQ(int(m.noise), 10);
    // One hit does not lift it far.
    m.update(900, 100);
    CHECK(m.noise < 70u);
    m.update(10, 150);
    CHECK_EQ(int(m.noise), 10);
    // A steady louder hum does, within a few seconds of frames at 20 a second.
    for (int i = 0; i < 100; i++) m.update(30, uint32_t(200 + 50 * i));
    CHECK_EQ(int(m.noise), 30);
}
