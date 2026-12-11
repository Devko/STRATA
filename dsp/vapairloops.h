/* Two VA voices' back halves in one loop, as plain C for TI's cl6x (vapairloops.ti.c).
 *
 * strata_va_back (valoops.h) runs one voice's filter, amplitude envelope and output tail in one
 * loop. Its three recurrences overlap there, but the filter's is the longest -- about 20 cycles a
 * sample on cl6x, each step waiting on the last sample's state -- and the loop leaves most of the
 * C674x's eight units idle while it waits. Two voices are two independent recurrences: in one
 * loop the second fills the idle units, so two voices cost about what one does (filterloops.h
 * says the same of a stereo pair's filters).
 *
 * The pair is the same as strata_va_back on lane A and then on lane B, bit for bit, with the same
 * `out`: each lane's arithmetic is strata_va_back's, in the same order, and each output sample
 * gets lane A's add and then lane B's, as it would from the two calls. tests/test_vapair.cpp holds
 * it to `==` against them in every mode and envelope stage.
 *
 * What the two voices share is what VA POLY's voices share, the machine's settings: the filter
 * mode, DRV's pre-drive and the output drive. Each lane has its own slice, filter states and
 * coefficients, envelope, shape (an accented voice has its own) and output gain ramp.
 *
 * The specialised loops cover each lane in the attack, decay or sustain stages or in the release,
 * which is every sounding voice of VA POLY but one held (ENAGA_ENV_HOLD, which VA's shapes do
 * not use) or idle. Any other pair runs as the two single calls, with the same result. VA MONO's
 * saturating filter has no pair: it is one voice. */
#ifndef STRATA_VAPAIRLOOPS_H
#define STRATA_VAPAIRLOOPS_H

#include <enaga/dsp.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One voice's part of a pair: strata_va_back's per-voice arguments. */
typedef struct {
    const float *work;                    /* the oscillators' sum, n samples; only read */
    enaga_svf *s1;                        /* LP24's first stage; not touched otherwise */
    const enaga_svf_coefficients *c1;
    enaga_svf *s2;                        /* the resonant stage */
    const enaga_svf_coefficients *c2;
    enaga_envelope *amp;
    const enaga_envelope_shape *shape;
    float gain, step;                     /* the output gain ramp, as strata_va_back's */
} strata_va_lane;

/* strata_va_back(out, a->work, n, mode, a->s1, a->c1, a->s2, a->c2, pre, inv_pre, a->amp,
 * a->shape, drive, a->gain, a->step), then the same for lane B, in one loop. The two lanes'
 * states, envelopes and slices must be distinct; both add into `out`. */
void strata_va_back_pair(float *out, int n, int mode, float pre, float inv_pre, float drive,
                         const strata_va_lane *a, const strata_va_lane *b);

#ifdef __cplusplus
}
#endif

#endif
