// STEMS (app/storage.hpp, "stems"): the stem planes from audio() to the main context, a block a
// slot. audio() only copies the mixer's eighteen planes in; the main context turns them into
// 16-bit frames (strata_stem_pack16) and hands them to the two wav::Writers. Packing eighteen
// channels a block in audio() cost about 8 points of load GCC-only, and the Writers' own copy
// 4 more (docs/BUDGET.md); here they are main-loop time, which a take does not need to be
// on time for, only to keep up with on average.
//
// Single producer (audio()), single consumer (the main context), through two atomics: the
// producer writes a slot and then publishes head_, the consumer reads a slot and then publishes
// tail_. A full ring drops the block whole and counts its frames (lost()).
//
// The slots are the caller's, allocated in init(): blocks() slots of kSlotFloats floats.
#pragma once

#include <atomic>
#include <cstdint>

namespace strata {

class StemRing {
public:
    static constexpr int kPlanes = 18;           // eight tracks' L and R, then the returns' L and R
    static constexpr int kFrames = 64;           // a block at most
    static constexpr int kSlotFloats = kPlanes * kFrames + 1;   // the last: the block's frames

    // `blocks` a power of two. Main context, with no producer running.
    void attach(float *slots, uint32_t blocks) {
        slots_ = slots;
        mask_ = blocks - 1u;
        clear();
    }
    // Empties the ring and its count. Main context, with no producer running.
    void clear() {
        head_.store(0, std::memory_order_relaxed);
        tail_.store(0, std::memory_order_relaxed);
        lost_.store(0, std::memory_order_relaxed);
    }
    bool attached() const { return slots_ != nullptr; }

    // audio(): one block of `frames` (1..kFrames) from planes[0..kPlanes-1]. False when full.
    bool push(const float *const *planes, int frames) {
        if (slots_ == nullptr || frames <= 0 || frames > kFrames) return false;
        const uint32_t head = head_.load(std::memory_order_relaxed);
        const uint32_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail > mask_) {
            lost_.store(lost_.load(std::memory_order_relaxed) + uint32_t(frames), std::memory_order_relaxed);
            return false;
        }
        float *slot = slots_ + (head & mask_) * uint32_t(kSlotFloats);
        for (int p = 0; p < kPlanes; p++) {
            const float *from = planes[p];
            float *to = slot + p * kFrames;
            for (int i = 0; i < frames; i++) to[i] = from[i];
        }
        slot[kPlanes * kFrames] = float(frames);
        head_.store(head + 1u, std::memory_order_release);
        return true;
    }

    // Main context: the oldest block's planes (plane p at front + p * kFrames) and its frames,
    // or nullptr when empty. pop() lets the producer have the slot back.
    const float *front(int &frames) const {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        if (slots_ == nullptr || head_.load(std::memory_order_acquire) == tail) return nullptr;
        const float *slot = slots_ + (tail & mask_) * uint32_t(kSlotFloats);
        frames = int(slot[kPlanes * kFrames]);
        return slot;
    }
    void pop() { tail_.store(tail_.load(std::memory_order_relaxed) + 1u, std::memory_order_release); }

    uint32_t lost() const { return lost_.load(std::memory_order_relaxed); }
    uint32_t queued() const {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_relaxed);
    }

private:
    float *slots_ = nullptr;
    uint32_t mask_ = 0;
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    std::atomic<uint32_t> lost_{0};   // written by the producer only
};

}  // namespace strata
