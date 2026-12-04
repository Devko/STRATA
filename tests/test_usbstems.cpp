// USB's Out 1-8 (Engine::send_usb): while a computer records the Multitrack device
// (enaga::usb::outputs() is 8), each track's stem -- after its insert chain, fader, pan and
// mute, before the drum bus and the master -- goes to its own Out, the sends' returns and the
// master staying on Main. While nobody records, nothing is sent and the mixer keeps no stems.
#include "check.hpp"

#include <cmath>

#include <enaga/abi.h>

#include "apprig.hpp"
#include "commands.hpp"
#include "engine.hpp"
#include "fakehost.hpp"
#include "storage.hpp"

using namespace strata;
using namespace strata::test;

namespace {

// Out `out`'s loudest sample in the fake's block, both sides.
float usb_peak(int out) {
    float peak = 0.0f;
    for (int i = 0; i < FakeHost::kUsbFrames; i++)
        for (int side = 0; side < 2; side++)
            peak = std::fmax(peak, std::fabs(FakeHost::the().usb_sample(out, i, side)));
    return peak;
}

// A kick on track 1 from step 1, the transport running: `blocks` blocks, and for each the
// loudest of Out 1, the other Outs' sends and Main's peak.
struct Pass {
    float out1 = 0.0f;
    int other_sends = 0;
    int out1_sends = 0;
    float main = 0.0f;
};

Pass play(int blocks) {
    FakeHost &host = FakeHost::the();
    Pass pass;
    for (int b = 0; b < blocks; b++) {
        host.clear_usb();
        if (b == 0) host.deliver_tick(0, 0);
        pass.main = std::fmax(pass.main, pump());
        pass.out1 = std::fmax(pass.out1, usb_peak(1));
        pass.out1_sends += host.usb_sends(1);
        for (int o = 2; o <= 8; o++) pass.other_sends += host.usb_sends(o);
    }
    return pass;
}

bool stems_closed(int limit = 50) {
    for (int i = 0; i < limit && storage().stems_running(); i++) pump();
    return !storage().stems_running();
}

void start_kick() {
    fresh();
    settle(4);
    put_trig(0, 0);
    FakeHost::the().set_running(true);
}

void stop_all() {
    FakeHost &host = FakeHost::the();
    host.set_running(false);
    host.set_usb_outputs(0);
    pump(2);
    host.clear_usb();
}

}  // namespace

TEST(usb_stems_nobody_recording_sends_nothing_and_keeps_no_stems) {
    start_kick();
    const Pass pass = play(40);
    CHECK(pass.main > 0.05f);                      // the kick sounded on Main
    CHECK_EQ(pass.out1_sends + pass.other_sends, 0);
    CHECK(!engine().mixer().stems_on());
    CHECK_EQ(int(engine().status().usb_stems.load()), 0);
    stop_all();
}

TEST(usb_stems_each_sounding_track_goes_to_its_own_out) {
    // The Multitrack device recorded: track 1 on Out 1 in stereo, one send a block, and no other
    // Out sent to, as no other track sounds. That Main is unchanged by the stems is the mixer's
    // (tests/test_chain.cpp, mixer_stems_leave_the_mix_as_it_is).
    start_kick();
    FakeHost &host = FakeHost::the();
    host.set_usb_outputs(ENAGA_USB_OUTPUTS);
    float out1_right = 0.0f;
    Pass pass;
    for (int b = 0; b < 40; b++) {
        host.clear_usb();
        if (b == 0) host.deliver_tick(0, 0);
        pass.main = std::fmax(pass.main, pump());
        pass.out1 = std::fmax(pass.out1, usb_peak(1));
        for (int i = 0; i < FakeHost::kUsbFrames; i++)
            out1_right = std::fmax(out1_right, std::fabs(host.usb_sample(1, i, 1)));
        pass.out1_sends += host.usb_sends(1);
        for (int o = 2; o <= 8; o++) pass.other_sends += host.usb_sends(o);
    }
    CHECK(engine().mixer().stems_on());
    CHECK_EQ(int(engine().status().usb_stems.load()), 1);
    CHECK(pass.main > 0.05f);
    CHECK(pass.out1 > 0.05f);
    CHECK(out1_right > 0.05f);
    CHECK_EQ(pass.out1_sends, 40);                 // one send a block while the track sounds
    CHECK_EQ(pass.other_sends, 0);
    stop_all();
}

TEST(usb_stems_a_muted_track_sends_nothing) {
    start_kick();
    FakeHost::the().set_usb_outputs(ENAGA_USB_OUTPUTS);
    post(Cmd::set_mute, 0, 0, 1, 0);
    const Pass pass = play(40);
    CHECK_EQ(pass.out1_sends, 0);
    CHECK_EQ(pass.other_sends, 0);
    stop_all();
}

TEST(usb_stems_stopping_turns_the_stems_off_unless_the_card_stems_run) {
    start_kick();
    FakeHost &host = FakeHost::the();
    host.set_usb_outputs(ENAGA_USB_OUTPUTS);
    play(4);
    CHECK(engine().mixer().stems_on());
    host.set_usb_outputs(0);
    const Pass after = play(4);
    CHECK(!engine().mixer().stems_on());
    CHECK_EQ(int(engine().status().usb_stems.load()), 0);
    CHECK_EQ(after.out1_sends, 0);

    // The card's STEMS keep the planes through USB stopping, and USB through the card's stop.
    host.set_usb_outputs(ENAGA_USB_OUTPUTS);
    CHECK(storage().request_stems_start());
    play(4);
    CHECK(engine().stems_attached());
    host.set_usb_outputs(0);
    play(2);
    CHECK(engine().mixer().stems_on());
    host.set_usb_outputs(ENAGA_USB_OUTPUTS);
    storage().request_stems_stop();
    CHECK(stems_closed());
    CHECK(!engine().stems_attached());
    CHECK(engine().mixer().stems_on());
    const Pass usb_only = play(4);
    CHECK(usb_only.out1_sends > 0);
    stop_all();
    CHECK(!engine().mixer().stems_on());
    host.set_running(false);
}
