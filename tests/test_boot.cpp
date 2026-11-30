// What a just-initialised Engine is, before any project reaches it.
//
// Every other app/ test goes through tests/apprig.hpp's `fresh()`, which posts a blank project and
// so rewires every track from that project's kit. That hides `Engine::init`'s own wiring
// completely: mutation testing deleted the default machine IDs, `rewire_machines()`, the
// per-machine `init` calls, the hat choke and the placeholder sample one at a time, and the
// whole suite passed every time. On the unit that state is not a corner: with no card, or a
// first run, it is what the instrument IS until the user loads something.
//
// So this file owns an Engine nobody has touched. File scope, as everywhere: it is far over the
// 16 KiB frame rule.
//
// The default PATTERN's notes, accents and locks (core/factory.cpp, `groove`) are
// content, not behaviour -- a different beat is not a bug -- so they are deliberately not pinned
// note by note. What is pinned is that it exists and plays.
#include "check.hpp"
#include "fakehost.hpp"

#include "engine.hpp"
#include "project.hpp"

#include <cmath>

#include <enaga/abi.h>

using namespace strata;
using strata::test::FakeHost;

namespace {

Engine g_boot;
bool g_ready = false;
constexpr int kBlock = int(ENAGA_BLOCK_FRAMES);
float g_out[2 * kBlock];

Engine &boot() {
    if (!g_ready) {
        FakeHost::the().reset();
        g_ready = g_boot.init(float(ENAGA_SAMPLE_RATE));
    }
    return g_boot;
}

// Energy over `blocks` blocks, and whether every sample was finite.
double render(int blocks, bool *finite = nullptr) {
    double energy = 0.0;
    bool ok = true;
    for (int b = 0; b < blocks; b++) {
        for (float &x : g_out) x = 0.0f;
        g_boot.process(nullptr, g_out, uint32_t(kBlock));
        for (float x : g_out) {
            if (!std::isfinite(x)) ok = false;
            energy += double(x) * double(x);
        }
    }
    if (finite) *finite = ok;
    return energy;
}

void hit(int track, uint8_t note = 60, uint8_t velocity = 110) {
    Command command;
    command.cmd = Cmd::trigger_note;
    command.track = uint8_t(track);
    command.a = note;
    command.b = velocity;
    g_boot.commands().post(command);
}

// Silence first: nothing of one test's hits rings into the next.
void quiet() {
    FakeHost::the().set_running(false);
    for (int i = 0; i < 2000; i++) {
        if (render(1) < 1e-12) return;
    }
}

}  // namespace

TEST(boot_the_default_kit_is_the_factory_kit) {
    // core/factory.cpp: KICK, SNARE, HAT (both hats), PERC, VA MONO (acid), VA MONO (bass),
    // VA POLY, SAMPLE -- in the engine's wiring and in the kit a first save would write.
    Engine &e = boot();
    CHECK(g_ready);
    const MachineId want[kTracks] = {MachineId::kick,    MachineId::snare,   MachineId::hat,
                                     MachineId::perc,    MachineId::va_mono, MachineId::va_mono,
                                     MachineId::va_poly, MachineId::sample};
    for (int t = 0; t < kTracks; t++) {
        CHECK_EQ(int(e.machine_id(t)), int(want[t]));
        CHECK_EQ(int(e.project().kit.tracks[t].machine), int(want[t]));
        CHECK(e.machine(t) != nullptr);
    }
    // Two tracks hosting the same machine type must still be two machines.
    CHECK(e.machine(4) != e.machine(5));
}

TEST(boot_every_default_track_sounds_and_stays_finite) {
    // A hit on each track alone, on the engine as init() left it. An uninitialised machine is
    // silent or NaN; the SAMPLE track has no file yet and plays the placeholder.
    boot();
    for (int t = 0; t < kTracks; t++) {
        quiet();
        hit(t);
        bool finite = false;
        const double energy = render(60, &finite);
        if (!(energy > 1e-3)) std::printf("    track %d is silent after a hit (%g)\n", t, energy);
        CHECK(energy > 1e-3);
        CHECK(finite);
    }
}

TEST(boot_the_closed_hat_cuts_the_open_one_on_its_own_track) {
    // Both hats are on track 3 (core/factory.cpp, open_hat): an open hat is a hit with a longer
    // DEC, and the closed hit after it brings the kit's short DEC back. HAT's decay is one shape
    // for both of its voices (dsp/hat.cpp, prepare), so the open hat's tail goes at the closed
    // hat's rate -- the 909 behaviour the kit is voiced for, which two hat tracks got from the
    // engine's wiring. Measured from 53 ms after the closed hit, when the closed hat's own 16 ms
    // decay is over and an open one left alone (68 ms) still rings. DEC is moved by set_param
    // here; in a pattern a lock does it, and a lock lasts until the track's next step that fires.
    Engine &e = boot();
    const uint8_t closed = e.project().kit.tracks[2].params[8];
    constexpr uint8_t kOpenDec = 60;     // SOUNDS' OPEN, which the factory's open steps lock
    CHECK(closed < kOpenDec);
    auto dec = [](uint8_t value) {
        Command command;
        command.cmd = Cmd::set_param;
        command.track = 2;
        command.a = 8;
        command.b = value;
        g_boot.commands().post(command);
    };

    quiet();
    dec(kOpenDec);
    hit(2);
    render(4 + 40);
    const double alone = render(80);

    // The decay alone, with no closed hit's own sound in the measurement: the open tail goes.
    quiet();
    dec(kOpenDec);
    hit(2);
    render(4);
    dec(closed);
    render(40);
    const double tail = render(80);

    // And as a pattern plays it, the closed hit included, as the two-track choke was measured.
    quiet();
    dec(kOpenDec);
    hit(2);
    render(4);
    dec(closed);
    hit(2);
    render(40);
    const double cut = render(80);
    dec(closed);

    if (!(tail < alone * 0.02)) std::printf("    open tail %g, at the closed DEC %g\n", alone, tail);
    CHECK(tail < alone * 0.02);
    CHECK(alone > 1e-4);
    if (!(cut < alone * 0.02)) std::printf("    open tail %g, cut %g\n", alone, cut);
    CHECK(cut < alone * 0.02);
}

TEST(boot_the_default_pattern_plays_when_the_clock_runs) {
    // No card, first run: PLAY must make a beat, not silence.
    Engine &e = boot();
    quiet();
    FakeHost &host = FakeHost::the();
    host.set_running(true);
    double energy = 0.0;
    for (int i = 0; i < 96; i++) {
        host.deliver_tick(uint32_t(i), 0);
        energy += render(1);
    }
    host.set_running(false);
    CHECK(energy > 1e-2);
    int trigs = 0;
    for (int t = 0; t < kTracks; t++) {
        for (int s = 0; s < 16; s++) trigs += (e.pattern().tracks[t].steps[s].flags & kStepTrig) != 0;
    }
    CHECK(trigs > 8);
}
