/* Send A's classic delay and send C's chorus, per sample, as plain C for TI's cl6x
 * (sendloops.ti.c). dsp/buses.cpp runs them; each runs only while its send has a tail.
 *
 * The classic delay is Enaga's stereo delay (third_party/enaga/runtime/dsp/effects.c,
 * stereo_delay_chunk) on Enaga's own state, with two changes: a one-pole high-pass (ROUTE's LCT)
 * after the tone low-pass in the feedback, so repeats lose their lows as they lose their highs
 * instead of piling up under the kick, and the echo heard is the filtered one, so TON and LCT
 * shape the first echo as well as the rest.
 *
 * The chorus is a BBD ensemble after the Juno-60's: one mono line read twice, its delay swept by
 * a triangle between 1.66 ms and up to 9 ms, the two sides in antiphase, and a one-pole at 8 kHz
 * on the wet as a bucket brigade's filters have. A triangle moves the pitch by a constant amount
 * and the antiphase sides move it opposite ways, which is the wide, still shimmer of the old
 * ensembles; a sine on sides a quarter turn apart wobbles. */
#ifndef STRATA_SENDLOOPS_H
#define STRATA_SENDLOOPS_H

#include <enaga/dsp.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Feeds in_l / in_r through the delay and adds mix x the echoes to out_l / out_r, as
 * enaga_stereo_delay_process. hp holds the feedback high-pass's state (as the low-pass it
 * subtracts), one per side; cut is its one-pole coefficient (0 passes everything). */
void strata_classic_delay(enaga_stereo_delay *s, float hp[2], float cut, const float *in_l,
                          const float *in_r, float *out_l, float *out_r, int n, float mix);

#define STRATA_BBD_RING 1024        /* frames: 21 ms at 48 kHz, a power of two */

typedef struct {
    float *ring;             /* STRATA_BBD_RING frames of the mono feed */
    int write;
    float phase;             /* 0 to 2: the triangle's rise then its fall */
    float lp_l, lp_r;        /* the wet's low-pass */
} strata_bbd;

typedef struct {
    float step;              /* the phase's step per frame: twice the rate over the frame rate */
    float min_frames;        /* the shortest delay, 1.66 ms: at least 64 frames */
    float span_frames;       /* how far the sweep reaches beyond it */
    float lp;                /* the wet's one-pole coefficient */
} strata_bbd_block;

/* Feeds the mono `in` through the ensemble and adds level x its two sides to out_l / out_r. */
void strata_bbd_process(strata_bbd *c, const strata_bbd_block *b, const float *in, float *out_l,
                        float *out_r, int n, float level);

#ifdef __cplusplus
}
#endif

#endif
