// L2CFG for L2 HOLD (app/l2hold.hpp): the device build's only access to a megamodule register.
// The host suite does not compile this file (host/Makefile lists app/'s sources by name);
// tests/fakehost.cpp defines the same two functions over a recorded fake.
//
// L2CFG, 0x01840000 (SPRUFK5A 4.4.2): L2MODE in bits 0-2, L2CC in bits 3-4 (0 normal, 1 freeze),
// ID and IP (bits 8 and 9) invalidate L1D and L1P when written 1, so every write here leaves
// them 0; the rest reads the megamodule's number and is read-only. Enaga runs apps in supervisor
// mode, which may write it. The read after the write stalls until the new mode holds, as Enaga's
// cache_setup and SYS/BIOS's Cache_setMode do it.
#include "l2hold.hpp"

namespace strata {

namespace {
volatile uint32_t *const kL2cfg = reinterpret_cast<volatile uint32_t *>(0x01840000u);
}

uint32_t l2cfg_read() { return *kL2cfg; }

void l2cfg_write(uint32_t value) {
    *kL2cfg = value & (L2Holder::kModeMask | L2Holder::kFreeze);
    (void)*kL2cfg;
}

}  // namespace strata
