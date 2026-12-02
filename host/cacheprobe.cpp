// The cache probe: plays a factory pattern through the host Engine with Enaga's heap layout, for
// tools/cache_probe.py to run under Valgrind's cachegrind with the SmplTrek's cache geometry.
//
// The emulator has no caches, so a buffer layout that fights them costs nothing there and a lot
// on the unit: HALL's eight lines, 64 KiB apart, cost about 40 points (docs/BUDGET.md, "HALL's
// lines and the cache"). tools/cache_model.py replays the HALL alone; this plays the whole engine,
// so every buffer the audio path touches is in the trace, at the offsets the unit gives it.
//
//   make -C host cacheprobe
//   build/host/strata-cacheprobe SLOT AMBIENT BARS STRESS
//
// SLOT 1-5 is the factory pattern. AMBIENT 1 switches send A to LONG and send B to HALL (with
// shimmer), as host/render.cpp's A01_AMBIENT does. STRESS 1 puts FM4, WAVE POLY and VA POLY on
// tracks 5-7 and WID, CHO and SLP on every track. Prints a line and writes nothing.
#include "engine.hpp"
#include "factory.hpp"
#include "fakehost.hpp"

#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

#include <enaga/abi.h>

using namespace strata;
using strata::test::FakeHost;

// Enaga's heap (third_party/enaga/runtime/runtime.cpp): first fit over one region, an 8-byte
// header before every block, sizes in 8-byte granules. init() allocates and never frees, so a bump
// allocator lays the buffers out exactly as first fit does. The region starts on a 1 MiB
// boundary; the unit's start is not known, but conflicts depend on the distances between buffers,
// which this keeps.
namespace {
constexpr size_t kHeapBytes = size_t(120) << 20;
constexpr size_t kHeapAlign = size_t(1) << 20;
char *g_heap = nullptr;
size_t g_used = 0;

void *enaga_heap_alloc(size_t bytes) {
    if (g_heap == nullptr) {
        void *m = mmap(nullptr, kHeapBytes + kHeapAlign, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) return nullptr;
        g_heap = reinterpret_cast<char *>((reinterpret_cast<uintptr_t>(m) + kHeapAlign - 1) &
                                          ~uintptr_t(kHeapAlign - 1));
    }
    size_t need = (bytes + 8 + 7) & ~size_t(7);
    if (need < 16) need = 16;
    if (g_used + need > kHeapBytes) return nullptr;
    void *p = g_heap + g_used + 8;
    g_used += need;
    return p;
}
}  // namespace

void *operator new(size_t n) {
    void *p = enaga_heap_alloc(n);
    if (p == nullptr) std::abort();
    return p;
}
void *operator new[](size_t n) {
    void *p = enaga_heap_alloc(n);
    if (p == nullptr) std::abort();
    return p;
}
void *operator new(size_t n, const std::nothrow_t &) noexcept { return enaga_heap_alloc(n); }
void *operator new[](size_t n, const std::nothrow_t &) noexcept { return enaga_heap_alloc(n); }
void operator delete(void *) noexcept {}
void operator delete[](void *) noexcept {}
void operator delete(void *, size_t) noexcept {}
void operator delete[](void *, size_t) noexcept {}

namespace {

constexpr int kBlock = int(ENAGA_BLOCK_FRAMES);
constexpr float kRate = float(ENAGA_SAMPLE_RATE);
constexpr float kBpm = 130.0f;
Engine *g_engine = nullptr;
float g_block[2 * kBlock];

void post(Cmd cmd, int track, uint8_t a, uint8_t b) {
    Command c;
    c.cmd = cmd;
    c.track = uint8_t(track);
    c.a = a;
    c.b = b;
    g_engine->commands().post(c);
}

void pump(int blocks) {
    for (int i = 0; i < blocks; i++) g_engine->process(nullptr, g_block, uint32_t(kBlock));
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s SLOT(1-%d) AMBIENT(0/1) BARS STRESS(0/1)\n", argv[0],
                     kFactoryPatterns);
        return 2;
    }
    const int slot = std::atoi(argv[1]) - 1;
    const bool ambient = std::atoi(argv[2]) != 0;
    const int bars = std::atoi(argv[3]);
    const bool stress = std::atoi(argv[4]) != 0;
    if (slot < 0 || slot >= kFactoryPatterns || bars < 0 || bars > 64) {
        std::fprintf(stderr, "%s: bad arguments\n", argv[0]);
        return 2;
    }

    FakeHost::the().reset();
    g_engine = new Engine;
    if (!g_engine->init(kRate)) {
        std::fprintf(stderr, "engine init failed\n");
        return 1;
    }
    Project &p = g_engine->project_for_load();
    p.bank = 0;
    p.slot = uint8_t(slot);
    if (ambient) {
        uint8_t *sends = p.settings.sends;
        sends[int(SendField::delay_mode)] = 127;
        sends[int(SendField::delay_feedback)] = 100;
        sends[int(SendField::delay_wow)] = 70;
        sends[int(SendField::delay_diffusion)] = 96;
        sends[int(SendField::reverb_mode)] = 127;
        sends[int(SendField::reverb_decay_s)] = 100;
        sends[int(SendField::reverb_shimmer)] = 70;
    }
    post(Cmd::project_loaded, 0, 0, 0);
    pump(5);
    if (stress) {
        post(Cmd::set_machine, 4, uint8_t(MachineId::fm), 0);
        post(Cmd::set_machine, 5, uint8_t(MachineId::wave_poly), 0);
        post(Cmd::set_machine, 6, uint8_t(MachineId::va_poly), 0);
        // Deltas, as tests/apprig's post_delta sends them.
        for (int t = 0; t < kTracks; t++) {
            post(Cmd::set_width, t, 0, uint8_t(int8_t(100)));
            post(Cmd::set_chorus, t, 0, uint8_t(int8_t(60)));
            post(Cmd::set_slap, t, 0, uint8_t(int8_t(40)));
        }
    }
    pump(50);

    FakeHost &host = FakeHost::the();
    host.set_tempo(kBpm);
    host.set_running(true);
    const double frames_per_tick = double(kRate) * 60.0 / (double(kBpm) * 96.0);
    const uint32_t ticks = uint32_t(bars) * 384u;
    const int frames = int(double(ticks) * frames_per_tick);
    uint32_t next_tick = 0;
    double energy = 0.0;
    int done = 0;
    for (; done + kBlock <= frames; done += kBlock) {
        while (next_tick < ticks) {
            const double at = double(next_tick) * frames_per_tick;
            if (at >= double(done + kBlock)) break;
            host.deliver_tick(next_tick, uint32_t(at - double(done)));
            next_tick++;
        }
        for (float &x : g_block) x = 0.0f;
        g_engine->process(nullptr, g_block, uint32_t(kBlock));
        for (float x : g_block) energy += double(x) * double(x);
    }
    host.set_running(false);
    // The frames played and the heap in use, which tools/cache_probe.py reads; the energy shows the
    // pattern made sound.
    std::printf("frames %d heap %zu energy %.3f\n", done, g_used, energy);
    return 0;
}
