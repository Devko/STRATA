/* The send effects' delay lines hold 16-bit samples (2026-12-09): the classic reverb, the HALL and
 * the LONG delay.
 *
 * On the unit these lines cost more as memory traffic than as arithmetic: each block streams
 * every line's write head and read taps through the C674x's caches, the rings are far larger than
 * what stays in L2 between one visit and the next, and every 128-byte line that misses is a DDR2
 * round trip (docs/BUDGET.md, "The sends' lines in 16 bits"). Half the bytes a frame is half the
 * lines a block. The emulator, which charges nothing for memory, sees only the codecs' few
 * integer operations. The state and the arithmetic stay float; only what sits in a ring is cut.
 *
 * Two formats, both a float cut short and rounded to nearest, so a tail stays as clean relative
 * to itself as it fades as when it was loud, nothing clips at any level a mix reaches, and zero
 * is zero:
 *
 *   strata_ring_put / get   the float's top 16 bits: sign, the whole exponent, 7 bits of mantissa
 *                           (8 significant bits). An add and a shift to write, a shift to read.
 *                           For the reverbs, whose tails are noise already: the error is noise
 *                           50 dB under the tail (a held pad into HALL, DEC 8 s).
 *   strata_echo_put / get   a half float, with its exponent moved down to cover 2^-20 to 2^11:
 *                           sign, 5 bits of exponent, 10 of mantissa (11 significant bits). A
 *                           multiply and six integer steps to write, a multiply and two to read.
 *                           For the LONG delay, whose echoes are the music itself and whose
 *                           freeze writes the loop again every lap: 66 dB under the echoes, 54 dB
 *                           under a loop held for ten seconds. Under 2^-20 (-120 dB) it reads 0
 *                           on the unit, which flushes the denormal the multiply makes there. */
#ifndef STRATA_RINGCODEC_H
#define STRATA_RINGCODEC_H

#include <stdint.h>

typedef uint16_t strata_ring16;

static inline strata_ring16 strata_ring_put(float x) {
    union { float f; uint32_t u; } bits;
    bits.f = x;
    return (strata_ring16)((bits.u + 0x8000u) >> 16);
}

static inline float strata_ring_get(strata_ring16 h) {
    union { float f; uint32_t u; } bits;
    bits.u = (uint32_t)h << 16;
    return bits.f;
}

/* x times 2^-106 has an exponent field of 1 to 31 for 2^-20 <= |x| < 2^11, so its bits 27 to 13
 * are the half float's exponent and mantissa, and bit 31 its sign. */
#define STRATA_ECHO_DOWN 1.2325951644078309e-32f   /* 2^-106 */
#define STRATA_ECHO_UP 8.1129638414606682e+31f     /* 2^106 */

static inline strata_ring16 strata_echo_put(float x) {
    union { float f; uint32_t u; } bits;
    bits.f = x * STRATA_ECHO_DOWN;
    const uint32_t u = bits.u + 0x1000u;
    return (strata_ring16)(((u >> 13) & 0x7FFFu) | ((u >> 16) & 0x8000u));
}

static inline float strata_echo_get(strata_ring16 h) {
    union { float f; uint32_t u; } bits;
    const uint32_t u = (uint32_t)h;
    bits.u = ((u & 0x7FFFu) << 13) | ((u & 0x8000u) << 16);
    return bits.f * STRATA_ECHO_UP;
}

#endif
