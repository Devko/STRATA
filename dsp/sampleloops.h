/* SAMPLE's interior read loop, as plain C for TI's cl6x (sampleloops.ti.c).
 *
 * The one per-sample loop in the sampler that ran on every voice of every SAMPLE track was C++
 * in dsp/sample.cpp, so the cl6x build compiled it with GCC: the same position M1 was in before
 * the drum loops moved (docs/archive/BUDGET_MILESTONES.md, M2, where cl6x bought 1.11x until they did and 1.80x
 * after). This is that move for the sampler -- the same expressions in the same order, so the
 * read is bit-identical (tests/test_sample.cpp pins it against the loop it replaced, and the
 * golden renders pin every SAMPLE sound).
 *
 * The interior is the part of a run where all four Hermite taps are inside the buffer, so the
 * loop needs no clamp: sample.cpp works out how many samples fit (k) and keeps the guarded path
 * for the handful at the edges. */
#ifndef STRATA_SAMPLELOOPS_H
#define STRATA_SAMPLELOOPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Writes k >= 1 samples to dst: a 4-point Catmull-Rom read around p at fraction frac / 2^24,
 * then the position advances by istep + fstep / 2^24 frames, k - 1 times (the last sample is read
 * without advancing, so p is never walked past the final valid tap). `stride` is +-channels, a
 * frame in the playing direction; `istride` is istep * stride. *frac and *pos come back advanced
 * by k - 1 steps, exactly as sample.cpp's loop left them. A stereo tap is L + R as an integer:
 * the halving rides on the caller's gain. */
void strata_sample_read_mono(float *dst, int k, const int16_t *p, int stride, int istride,
                             uint32_t *frac, uint32_t fstep, int32_t *pos, int32_t istep);
void strata_sample_read_stereo(float *dst, int k, const int16_t *p, int stride, int istride,
                               uint32_t *frac, uint32_t fstep, int32_t *pos, int32_t istep);

/* A stereo file read as its pair (WID up, sample.cpp "A stereo file in stereo"): the same read
 * and stepping as strata_sample_read_stereo, each channel's taps on their own, into left and
 * right. Their sum is that loop's output (Catmull-Rom is linear in its taps). */
void strata_sample_read_pair(float *left, float *right, int k, const int16_t *p, int stride,
                             int istride, uint32_t *frac, uint32_t fstep, int32_t *pos,
                             int32_t istep);

/* The pair into the track: out_l += env * (a * l + b * r), out_r += env * (b * l + a * r), the
 * side scaled by WID in a and b (sample.cpp). */
void strata_sample_mix_pair(float *out_l, float *out_r, const float *l, const float *r,
                            const float *env, int n, float a, float b);

/* The declick at a cut window's edges (sample.cpp, "Edges"), over a run in which the read
 * position walks on without a loop wrap, so every ramp is a straight line in j:
 *   strata_sample_edge_gain: dst[j] *= min(1, in0 + j * in_step) * clamp(end0 - j * end_step, 0, 1),
 *     the fade-in at a cut start times the fade-out towards a cut end;
 *   strata_sample_xfade: dst[j] += w * (pre[j] - dst[j]), w = clamp(w0 + j * w_step, 0, 1), a
 *     loop's last frames crossfaded into the ones before its start (read into pre).
 * Branch-free: the clamps are selects. */
void strata_sample_edge_gain(float *dst, int n, float in0, float in_step, float end0,
                             float end_step);
void strata_sample_xfade(float *dst, const float *pre, int n, float w0, float w_step);

#ifdef __cplusplus
}
#endif

#endif
