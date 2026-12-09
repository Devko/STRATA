/* The master bus's per-sample loops (masterloops.h). Built by cl6x when it is installed, else
 * GCC -- build_app.py routes *.ti.c to TI's compiler (docs/archive/BUDGET_MILESTONES.md, M2).
 *
 * The arithmetic is buses.cpp's, unchanged: same expressions, same order, same inline enaga
 * math, so the limiter still cannot be driven past full scale and a quiet master is still
 * bit-exact. */
#include "masterloops.h"

#include <enaga/dsp/math.h>

float strata_master_peak(const float *restrict left, const float *restrict right, int n) {
    float peak = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        const float l = left[i] < 0.0f ? -left[i] : left[i];
        const float r = right[i] < 0.0f ? -right[i] : right[i];
        const float m = l > r ? l : r;
        peak = m > peak ? m : peak;
    }
    return peak;
}

float strata_master_power(const float *restrict left, const float *restrict right, int n) {
    float sum = 0.0f;
    int i;
    for (i = 0; i < n; i++) sum += left[i] * left[i] + right[i] * right[i];
    return sum;
}

void strata_master_ramp(float *restrict left, float *restrict right, int n, float gain,
                        float step) {
    int i;
    for (i = 0; i < n; i++) {
        gain += step;
        left[i] *= gain;
        right[i] *= gain;
    }
}

void strata_master_limit(float *restrict left, float *restrict right, int n, float threshold,
                         float headroom, float inv_headroom) {
    int i;
    for (i = 0; i < n; i++) {
        const float l = left[i];
        const float la = l < 0.0f ? -l : l;
        const float lb = la < threshold ? la : threshold;
        const float lm = lb + headroom * enaga_soft_clip((la - lb) * inv_headroom);
        left[i] = l < 0.0f ? -lm : lm;

        const float r = right[i];
        const float ra = r < 0.0f ? -r : r;
        const float rb = ra < threshold ? ra : threshold;
        const float rm = rb + headroom * enaga_soft_clip((ra - rb) * inv_headroom);
        right[i] = r < 0.0f ? -rm : rm;
    }
}

/* A float clamped to the int16 range, plus 1.5 * 2^23, holds its nearest integer (ties to even)
 * in the low bits of its mantissa: rounding and conversion in one add, with no float-to-int
 * conversion and no branch. NaN is made 0 first. */
static inline int16_t strata_pcm16(float x) {
    union { float f; uint32_t u; } bits;
    float y = (x == x ? x : 0.0f) * 32768.0f;
    y = y > 32767.0f ? 32767.0f : y;
    y = y < -32768.0f ? -32768.0f : y;
    bits.f = y + 12582912.0f;
    return (int16_t)(uint16_t)(bits.u & 0xFFFFu);
}

void strata_stem_pack16(int16_t *restrict out, const float *restrict left,
                        const float *restrict right, int stride, int n) {
    int i;
    for (i = 0; i < n; i++) {
        out[i * stride] = strata_pcm16(left[i]);
        out[i * stride + 1] = strata_pcm16(right[i]);
    }
}

void strata_interleave(float *restrict out, const float *restrict left,
                       const float *restrict right, int n, int frames) {
    int i;
    for (i = 0; i < n; i++) {
        out[2 * i] = left[i];
        out[2 * i + 1] = right[i];
    }
    for (i = n; i < frames; i++) {   /* only if something ever hands us more than a block */
        out[2 * i] = 0.0f;
        out[2 * i + 1] = 0.0f;
    }
}

void strata_stem_join(float *restrict bus_l, float *restrict bus_r, const float *restrict stem_l,
                      const float *restrict stem_r, float *restrict frames, int n) {
    int i;
    for (i = 0; i < n; i++) {
        const float l = stem_l[i];
        const float r = stem_r[i];
        bus_l[i] += l;
        bus_r[i] += r;
        frames[2 * i] = l;
        frames[2 * i + 1] = r;
    }
}

/* One trapezoidal SVF step, enaga_svf_step's arithmetic with the state in two locals the
 * compiler can keep in registers. `low` and `band` out; the high-pass is x - k band - low. */
#define STRATA_SVF(x, a1, a2, a3, s1, s2, low, band)          \
    do {                                                       \
        const float v3_ = (x) - (s2);                          \
        const float v1_ = (a1) * (s1) + (a2) * v3_;            \
        const float v2_ = (s2) + (a2) * (s1) + (a3) * v3_;     \
        (s1) = 2.0f * v1_ - (s1);                              \
        (s2) = 2.0f * v2_ - (s2);                              \
        (low) = v2_;                                           \
        (band) = v1_;                                          \
    } while (0)

/* One channel's sample through both crossovers. `s` is its 14 state floats, by name so they
 * live in registers across the loop. */
#define STRATA_KILL_EQ_CHANNEL(x, s, out)                                                      \
    do {                                                                                       \
        float lo_, bd_, low_a_, high_a_, low_, rest_, mid_a_, high_b_, mid_, high_, ap_;       \
        /* the lower crossover: one Butterworth stage, then a second on each side (LR4) */    \
        STRATA_SVF(x, la1, la2, la3, s[0], s[1], lo_, bd_);                                    \
        low_a_ = lo_;                                                                          \
        high_a_ = (x) - lk * bd_ - lo_;                                                        \
        STRATA_SVF(low_a_, la1, la2, la3, s[2], s[3], lo_, bd_);                               \
        low_ = lo_;                                                                            \
        STRATA_SVF(high_a_, la1, la2, la3, s[4], s[5], lo_, bd_);                              \
        rest_ = high_a_ - lk * bd_ - lo_;                                                      \
        /* the upper crossover, on what is above the lower one */                             \
        STRATA_SVF(rest_, ha1, ha2, ha3, s[6], s[7], lo_, bd_);                                \
        mid_a_ = lo_;                                                                          \
        high_b_ = rest_ - hk * bd_ - lo_;                                                      \
        STRATA_SVF(mid_a_, ha1, ha2, ha3, s[8], s[9], lo_, bd_);                               \
        mid_ = lo_;                                                                            \
        STRATA_SVF(high_b_, ha1, ha2, ha3, s[10], s[11], lo_, bd_);                            \
        high_ = high_b_ - hk * bd_ - lo_;                                                      \
        /* LOW through the upper crossover's all-pass, x - 2 k band, to stay in phase */      \
        STRATA_SVF(low_, ha1, ha2, ha3, s[12], s[13], lo_, bd_);                               \
        ap_ = low_ - 2.0f * hk * bd_;                                                          \
        (out) = (x) + wet * (gl * ap_ + gm * mid_ + gh * high_ - (x));                         \
    } while (0)

void strata_kill_eq(float *restrict left, float *restrict right, int n, float *restrict state_l,
                    float *restrict state_r, const float *restrict low_split,
                    const float *restrict high_split, const float *restrict gains,
                    const float *restrict gain_steps, float wet, float wet_step) {
    const float la1 = low_split[0], la2 = low_split[1], la3 = low_split[2], lk = low_split[3];
    const float ha1 = high_split[0], ha2 = high_split[1], ha3 = high_split[2], hk = high_split[3];
    const float sl = gain_steps[0], sm = gain_steps[1], sh = gain_steps[2];
    float gl = gains[0], gm = gains[1], gh = gains[2];
    float l[STRATA_KILL_EQ_STATES], r[STRATA_KILL_EQ_STATES];
    int i;
    for (i = 0; i < STRATA_KILL_EQ_STATES; i++) {
        l[i] = state_l[i];
        r[i] = state_r[i];
    }
    for (i = 0; i < n; i++) {
        const float xl = left[i];
        const float xr = right[i];
        float yl, yr;
        gl += sl;
        gm += sm;
        gh += sh;
        wet += wet_step;
        STRATA_KILL_EQ_CHANNEL(xl, l, yl);
        STRATA_KILL_EQ_CHANNEL(xr, r, yr);
        left[i] = yl;
        right[i] = yr;
    }
    for (i = 0; i < STRATA_KILL_EQ_STATES; i++) {
        state_l[i] = l[i];
        state_r[i] = r[i];
    }
}

void strata_duck_mix(float *restrict dst, const float *restrict src, const float *restrict duck,
                     float depth, int n) {
    int i;
    for (i = 0; i < n; i++) dst[i] += src[i] * (1.0f - depth * duck[i]);
}

/* CLP's antiderivative (masterloops.h): the curve is enaga_soft_clip's, f(u) = u - (4/27) u^3 up
 * to |u| = 1.5, where it reaches 1 with zero slope. F(u) = u^2 / 2 - u^4 / 27 there (F(1.5) =
 * 0.9375) and |u| - 0.5625 beyond, so the two join smoothly. `a` is |u|. */
#define STRATA_CLIP_AD(u, a, y)                                    \
    do {                                                           \
        const float u2_ = (u) * (u);                               \
        const float in_ = 0.5f * u2_ - 0.037037037f * u2_ * u2_;   \
        (y) = (a) < 1.5f ? in_ : (a) - 0.5625f;                    \
    } while (0)

void strata_master_clip(float *restrict left, float *restrict right, int n, float drive,
                        float *restrict prev) {
    float pl = drive * prev[0], pr = drive * prev[1];
    float xl = prev[0], xr = prev[1];
    float fpl, fpr;
    int i;
    {
        const float al = pl < 0.0f ? -pl : pl;
        const float ar = pr < 0.0f ? -pr : pr;
        STRATA_CLIP_AD(pl, al, fpl);
        STRATA_CLIP_AD(pr, ar, fpr);
    }
    for (i = 0; i < n; i++) {
        const float ul = drive * left[i];
        const float ur = drive * right[i];
        const float al = ul < 0.0f ? -ul : ul;
        const float ar = ur < 0.0f ? -ur : ur;
        const float dl = ul - pl, dr = ur - pr;
        const float adl = dl < 0.0f ? -dl : dl, adr = dr < 0.0f ? -dr : dr;
        const float sdl = adl > 1.0e-4f ? dl : 1.0f, sdr = adr > 1.0e-4f ? dr : 1.0f;
        const float ml = enaga_soft_clip(0.5f * (ul + pl));
        const float mr = enaga_soft_clip(0.5f * (ur + pr));
        float fl, fr;
        STRATA_CLIP_AD(ul, al, fl);
        STRATA_CLIP_AD(ur, ar, fr);
        xl = left[i];
        xr = right[i];
        left[i] = adl > 1.0e-4f ? (fl - fpl) * enaga_reciprocal(sdl) : ml;
        right[i] = adr > 1.0e-4f ? (fr - fpr) * enaga_reciprocal(sdr) : mr;
        pl = ul;
        pr = ur;
        fpl = fl;
        fpr = fr;
    }
    prev[0] = xl;   /* the input, so the next block's drive is applied to it afresh */
    prev[1] = xr;
}

void strata_master_mono_low(float *restrict left, float *restrict right, int n,
                            const float *restrict c, float *restrict state) {
    const float a1 = c[0], a2 = c[1], a3 = c[2], k = c[3];
    float s1 = state[0], s2 = state[1], s3 = state[2], s4 = state[3];
    int i;
    for (i = 0; i < n; i++) {
        const float mid = 0.5f * (left[i] + right[i]);
        const float side = 0.5f * (left[i] - right[i]);
        float lo, bd, hp1, hp2;
        STRATA_SVF(side, a1, a2, a3, s1, s2, lo, bd);
        hp1 = side - k * bd - lo;
        STRATA_SVF(hp1, a1, a2, a3, s3, s4, lo, bd);
        hp2 = hp1 - k * bd - lo;
        left[i] = mid + hp2;
        right[i] = mid - hp2;
    }
    state[0] = s1;
    state[1] = s2;
    state[2] = s3;
    state[3] = s4;
}

void strata_return_drive(const float *restrict left, const float *restrict right,
                         float *restrict mono, int n, float drive, float makeup) {
    const float g = 0.5f * drive;
    int i;
    for (i = 0; i < n; i++) mono[i] = makeup * enaga_soft_clip(g * (left[i] + right[i]));
}

float strata_low_band(const float *restrict left, const float *restrict right, float *restrict low,
                      int n, const float *restrict c, float *restrict state) {
    const float a1 = c[0], a2 = c[1], a3 = c[2];
    float s1 = state[0], s2 = state[1];
    float energy = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        const float mid = 0.5f * (left[i] + right[i]);
        float lo, bd;
        STRATA_SVF(mid, a1, a2, a3, s1, s2, lo, bd);
        (void)bd;
        low[i] = lo;
        energy += lo * lo;
    }
    state[0] = s1;
    state[1] = s2;
    return energy;
}

void strata_low_lift(float *restrict left, float *restrict right, const float *restrict low, int n,
                     float gain, float step) {
    int i;
    for (i = 0; i < n; i++) {
        gain += step;
        left[i] += (gain - 1.0f) * low[i];
        right[i] += (gain - 1.0f) * low[i];
    }
}
