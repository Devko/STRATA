// core/stemring.hpp: STEMS' planes from audio() to the main context.
#include "check.hpp"
#include "stemring.hpp"

using namespace strata;

namespace {

float g_slots[4 * StemRing::kSlotFloats];
float g_planes[StemRing::kPlanes][StemRing::kFrames];

const float *const *planes_of(float base) {
    static const float *pointers[StemRing::kPlanes];
    for (int p = 0; p < StemRing::kPlanes; p++) {
        for (int i = 0; i < StemRing::kFrames; i++) g_planes[p][i] = base + float(p * 100 + i);
        pointers[p] = g_planes[p];
    }
    return pointers;
}

}  // namespace

TEST(stemring_carries_blocks_in_order_with_their_frames) {
    StemRing ring;
    int frames = 0;
    CHECK(ring.front(frames) == nullptr);              // nothing attached
    CHECK(!ring.push(planes_of(0.0f), 64));
    ring.attach(g_slots, 4);
    CHECK(ring.front(frames) == nullptr);
    CHECK(ring.push(planes_of(0.0f), 64));
    CHECK(ring.push(planes_of(10000.0f), 32));
    CHECK_EQ(ring.queued(), 2u);
    const float *slot = ring.front(frames);
    CHECK(slot != nullptr);
    CHECK_EQ(frames, 64);
    CHECK_EQ(slot[0], 0.0f);
    CHECK_EQ(slot[17 * StemRing::kFrames + 63], 1763.0f);   // plane 17, frame 63
    ring.pop();
    slot = ring.front(frames);
    CHECK_EQ(frames, 32);
    CHECK_EQ(slot[5 * StemRing::kFrames + 31], 10531.0f);
    ring.pop();
    CHECK(ring.front(frames) == nullptr);
    CHECK_EQ(ring.lost(), 0u);
    CHECK(!ring.push(planes_of(0.0f), 0));              // no frames, or more than a block
    CHECK(!ring.push(planes_of(0.0f), 65));
}

TEST(stemring_full_drops_a_block_whole_and_counts_its_frames) {
    StemRing ring;
    ring.attach(g_slots, 4);
    for (int b = 0; b < 4; b++) CHECK(ring.push(planes_of(float(b)), 64));
    CHECK(!ring.push(planes_of(9.0f), 48));
    CHECK_EQ(ring.lost(), 48u);
    int frames = 0;
    CHECK_EQ(ring.front(frames)[0], 0.0f);              // the oldest is kept, not overwritten
    ring.pop();
    CHECK(ring.push(planes_of(5.0f), 64));              // and the slot comes back
    for (int b = 1; b <= 4; b++) {
        CHECK_EQ(ring.front(frames)[0], float(b == 4 ? 5 : b));
        ring.pop();
    }
    ring.clear();
    CHECK_EQ(ring.lost(), 0u);
    CHECK_EQ(ring.queued(), 0u);
}
