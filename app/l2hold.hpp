// L2 HOLD: the C674x's L2 cache frozen while the main loop works, so that the screen's draw,
// Enaga's convert and the main loop's passes stop pushing the audio path's code and data out of
// L2 (docs/BUDGET.md, "L2 HOLD").
//
// L2 is 256 KiB, four ways, shared by code and data. Through the unit model about a quarter of
// the audio block's memory stall was on lines the main loop had evicted since the audio path last
// used them, and the block after each draw and convert carried 8 to 13 points more than the
// others. In freeze mode (L2CFG's L2CC field = 1, SPRUFK5A 4.3.5; SYS/BIOS's Cache_setMode
// writes bit 3 and reads L2CFG back) L2 serves hits as before, a write hit still dirties its
// line, and a miss allocates nothing: a read miss reads DDR, a write miss goes to DDR, and no
// line is evicted. The block coherence operations Enaga runs (L2WIBAR / L2IBAR) still act on the
// lines L2 holds. L1P and L1D are left alone.
//
// The modes, SETUP's C (an A/B for the unit; not saved, every start begins at APP):
//   OFF   never frozen.
//   DRAW  frozen from draw()'s start until the next update(): the app's draw, Enaga's convert of
//         the canvas into the panel's frame, and the rest of that pass.
//   APP   DRAW's stretch, and every update() from its start to its end: STRATA's own main-context
//         code. Enaga's polls and the sleep between passes run with L2 allocating. (Freezing the
//         sweeps alone, every 4 ms, and leaving the light passes allocating cost the audio path
//         1.1-1.4 points of mean more through the unit model for 2.7 points less main loop:
//         docs/BUDGET.md, "L2 HOLD".)
//   MAIN  frozen whenever the main context runs: from the end of every audio() to the start of
//         the next, once the first update() asks for it.
// audio() thaws L2 first thing and freezes it again last thing if the main context holds it, so
// the audio path always runs with L2 allocating. Enaga's own interrupt code around audio() (the
// interrupt's entry, the input's and the output's conversion) runs in whatever state the main
// context had: with L2 frozen its lines are never kept, and each block fetches them from DDR
// again. That is MAIN's cost, and why APP leaves the sleep between passes, where nearly every
// audio interrupt lands, allocating.
//
// stop() thaws, and init() thaws whatever an earlier run left. When update() stops coming (the
// Enaga menu is open, which pauses update() and draw() but not audio(), or the main context
// hangs on its way to APP NOT RESPONDING), audio() stops freezing L2 again after kStaleBlocks
// blocks and thaws it at every block after: Enaga's menu, the stock firmware it can start and an
// app switch all find L2 allocating. A crash in a frozen stretch is the one way out that leaves
// L2 frozen: Enaga drops the app at once and writes no cache register, so whatever runs next
// misses L2's allocation until STRATA starts again or the unit is switched off. Nothing is
// wrong, only slower: a frozen L2 still serves every hit and keeps memory coherent.
//
// Two flags, both written by the main context alone, make the audio side's decision safe
// wherever an interrupt falls: frozen_ is set before the freezing write and cleared after the
// thawing one, so audio_enter() thaws whenever L2 may be frozen; held_ is set before the
// freezing write and cleared before the thawing one, so audio_leave() never freezes behind a
// thaw that has begun.
#pragma once

#include <atomic>
#include <cstdint>

namespace strata {

enum class L2Hold : uint8_t { off, draw, app, main };
constexpr int kL2HoldModes = 4;
constexpr L2Hold kL2HoldDefault = L2Hold::app;     // docs/BUDGET.md, "L2 HOLD"

constexpr const char *l2hold_name(L2Hold mode) {
    return mode == L2Hold::off    ? "OFF"
           : mode == L2Hold::draw ? "DRAW"
           : mode == L2Hold::app  ? "APP"
                                  : "MAIN";
}

// L2CFG (0x01840000), the megamodule's L2 configuration register. The device build defines these
// in app/l2reg.cpp; the host suite in tests/fakehost.cpp, which records the writes.
uint32_t l2cfg_read();
void l2cfg_write(uint32_t value);           // writes it, then reads it back (SPRUFK5A: the read
                                            // stalls until the change is made)

class L2Holder {
public:
    static constexpr uint32_t kModeMask = 7u;     // L2MODE: 0 no L2 cache, 4 all 256 KiB cache
    static constexpr uint32_t kFreeze = 1u << 3;  // L2CC = 1: freeze

    // init(), first: L2MODE as Enaga set it (every later write keeps it), and L2 thawed. With
    // no L2 cache there is nothing to hold, and nothing is written again.
    void begin(L2Hold mode) {
        held_.store(false, std::memory_order_relaxed);
        cfg_ = l2cfg_read() & kModeMask;
        usable_ = cfg_ != 0;
        if (usable_) l2cfg_write(cfg_);
        frozen_.store(false, std::memory_order_relaxed);
        mode_ = mode;
    }

    L2Hold mode() const { return mode_; }
    bool usable() const { return usable_; }
    bool frozen() const { return frozen_.load(std::memory_order_relaxed); }

    // SETUP's C. Thaws first; the new mode takes hold at the next update() or draw().
    void set_mode(L2Hold mode) {
        release();
        mode_ = mode;
    }

    // update()'s start. DRAW: the draw's stretch ends here. APP: held to the end of update().
    // MAIN: the main context holds from here on (audio_leave() freezes after every block).
    void on_update() {
        const uint32_t now = blocks_.load(std::memory_order_relaxed);
        // After a pause audio() has left L2 thawed: the hold is let go, and taken again below.
        if (now - seen_.load(std::memory_order_relaxed) >= kStaleBlocks) release();
        seen_.store(now, std::memory_order_relaxed);
        if (mode_ == L2Hold::main || mode_ == L2Hold::app) hold();
        else if (held_.load(std::memory_order_relaxed)) release();
    }

    // update()'s end. APP: thawed for Enaga's polls and the sleep after them.
    void after_update() {
        if (mode_ == L2Hold::app) release();
    }

    // draw()'s start: DRAW and APP hold until the next update().
    void on_draw() {
        if (mode_ == L2Hold::draw || mode_ == L2Hold::app) hold();
    }

    // stop(), and anywhere STRATA hands the unit back: thawed, the mode kept.
    void release() {
        if (!frozen_.load(std::memory_order_relaxed)) return;
        held_.store(false, std::memory_order_relaxed);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        l2cfg_write(cfg_);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        frozen_.store(false, std::memory_order_relaxed);
    }

    // audio(), first and last (the audio context).
    void audio_enter() {
        blocks_.store(blocks_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        if (frozen_.load(std::memory_order_relaxed)) l2cfg_write(cfg_);
    }
    void audio_leave() {
        const uint32_t since = blocks_.load(std::memory_order_relaxed) -
                               seen_.load(std::memory_order_relaxed);
        if (held_.load(std::memory_order_relaxed) && since < kStaleBlocks) {
            l2cfg_write(cfg_ | kFreeze);
        }
    }

    // About 85 ms of blocks with no update(): the main context is paused or hung.
    static constexpr uint32_t kStaleBlocks = 64;

private:
    void hold() {
        if (!usable_ || held_.load(std::memory_order_relaxed)) return;
        frozen_.store(true, std::memory_order_relaxed);
        held_.store(true, std::memory_order_relaxed);
        std::atomic_signal_fence(std::memory_order_seq_cst);
        l2cfg_write(cfg_ | kFreeze);
    }

    std::atomic<uint32_t> blocks_{0};   // audio()'s count (the audio context writes it)
    std::atomic<uint32_t> seen_{0};     // blocks_ at the last update() (the main context writes it)
    std::atomic<bool> held_{false};     // the main context wants L2 frozen while it runs
    std::atomic<bool> frozen_{false};   // L2 may be frozen now (outside audio())
    uint32_t cfg_ = 0;                  // L2MODE as Enaga set it
    bool usable_ = false;
    L2Hold mode_ = kL2HoldDefault;
};

}  // namespace strata
