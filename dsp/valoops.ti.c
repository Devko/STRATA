/* The VA voice's output tail (valoops.h). Built by cl6x when it is installed, else GCC --
 * build_app.py routes *.ti.c to TI's compiler (docs/archive/BUDGET_MILESTONES.md, M2).
 *
 * The arithmetic is va.cpp's, unchanged: same expressions, same order, same associations, same
 * inline enaga math, so the voice is bit-exact against the three Enaga passes this replaces. */
#include "valoops.h"

#include <enaga/dsp/math.h>

#include "tihints.h"

void strata_va_tail(float *restrict out, const float *restrict work, const float *restrict env,
                    int n, float drive, float gain, float step) {
    int i;
    for (i = 0; i < n; i++) {
        /* enaga_soft_clip_buffer's body, then enaga_multiply's, then mix_ramp's -- in that
         * order and with those associations. `(clipped * env[i])` is bracketed because
         * enaga_multiply formed that product before mix_ramp multiplied by the gain, and float
         * multiplication is not associative. */
        const float clipped = enaga_soft_clip(drive * work[i]);
        out[i] += gain * (clipped * env[i]);
        gain += step;
    }
}

void strata_va_fill(float *restrict work, int n, float value) {
    int i;
    for (i = 0; i < n; i++) work[i] = value;
}

/* ---- the driven filter (valoops.h, strata_va_drive_filter) ---- */

#define VA_DRIVE(x) (enaga_soft_clip(pre * (x)) * inv_pre)

void strata_va_drive_filter(float *restrict work, int n, int mode, enaga_svf *s1,
                            const enaga_svf_coefficients *c1, enaga_svf *s2,
                            const enaga_svf_coefficients *c2, float pre, float inv_pre) {
    const enaga_svf_coefficients k2 = *c2;
    enaga_svf t2 = *s2;
    float o[3];
    int i;
    if (mode == STRATA_VA_LP24) {
        const enaga_svf_coefficients k1 = *c1;
        enaga_svf t1 = *s1;
        STRATA_BLOCK_LOOP
        for (i = 0; i < n; i++) {
            float p[3];
            enaga_svf_step(&t1, &k1, VA_DRIVE(work[i]), &p[0], &p[1], &p[2]);
            enaga_svf_step(&t2, &k2, p[0], &o[0], &o[1], &o[2]);
            work[i] = o[0];
        }
        *s1 = t1;
    } else {
        const int out = mode == STRATA_VA_LP12 ? 0 : (mode == STRATA_VA_BP12 ? 1 : 2);
        STRATA_BLOCK_LOOP
        for (i = 0; i < n; i++) {
            enaga_svf_step(&t2, &k2, VA_DRIVE(work[i]), &o[0], &o[1], &o[2]);
            work[i] = o[out];
        }
    }
    *s2 = t2;
}

/* ---- the fused back half (valoops.h) ---- */

/* The filter, one sample: x in, y out. LP24 is Enaga's cascade body, the others its single
 * stage, each giving one output. */
#define VA_FILTER_LP24(x, y)                                                   \
    do {                                                                       \
        float o_[3], p_[3];                                                    \
        enaga_svf_step(&t1, &k1, (x), &o_[0], &o_[1], &o_[2]);                 \
        enaga_svf_step(&t2, &k2, o_[0], &p_[0], &p_[1], &p_[2]);               \
        (y) = p_[0];                                                           \
    } while (0)
#define VA_FILTER_ONE(OUT, x, y)                                               \
    do {                                                                       \
        float p_[3];                                                           \
        enaga_svf_step(&t2, &k2, (x), &p_[0], &p_[1], &p_[2]);                 \
        (y) = p_[OUT];                                                         \
    } while (0)
#define VA_FILTER_LP12(x, y) VA_FILTER_ONE(0, x, y)
#define VA_FILTER_BP12(x, y) VA_FILTER_ONE(1, x, y)
#define VA_FILTER_HP12(x, y) VA_FILTER_ONE(2, x, y)

/* The envelope, one sample, as enaga_envelope_step has it (Enaga 0.6.0's envelope_steps, the
 * branch-free form): with sustain 0 it ends, level 0 and idle, where the decay settles. */
#define VA_ENV_ADS                                                             \
    do {                                                                       \
        const float la = l + a * (ENAGA_ENV_ATTACK_TARGET - l);                \
        const float ld = l + d * (sustain - l);                                \
        const int peak = attack & (la >= 1.0f);                                \
        const int settled = (!attack) & decay & (ld - sustain < 1e-4f);        \
        const int ends = (!attack) & zero & (ld < 1e-4f);                      \
        l = attack ? (peak ? 1.0f : la) : ends ? 0.0f : ld;                    \
        decay = (decay | peak) & (!settled);                                   \
        attack &= (!peak);                                                     \
        ended |= ends;                                                         \
    } while (0)
#define VA_ENV_RELEASE                                                         \
    do {                                                                       \
        const float lr = l + r * (-0.001f - l);                                \
        l = lr <= 0.0f ? 0.0f : lr;                                            \
    } while (0)
#define VA_ENV_HOLD do { } while (0)

#define VA_BACK_LOOP(FILTER, ENV)                                              \
    STRATA_BLOCK_LOOP                                                          \
    for (i = 0; i < n; i++) {                                                  \
        float y;                                                               \
        const float x_ = pre > 0.0f ? VA_DRIVE(work[i]) : work[i];             \
        FILTER(x_, y);                                                         \
        ENV;                                                                   \
        out[i] += g * (enaga_soft_clip(drive * y) * l);                        \
        g += step;                                                             \
    }

/* The saturating filter (valoops.h, strata_va_back_sat): the same steps, with the resonant
 * stage's first integrator state moved `sat` of the way to enaga_soft_clip of itself after each
 * one. `sat` is the clip's share of each sample, g / kSatRefG up to 1 (dsp/va.cpp): a clip on the
 * state every sample adds damping in proportion to the samples a cycle, so at full share a low
 * cutoff's resonance gave way at a tenth of the level a high one's did. Scaled by g, as the
 * filter's own damping is, the level where it gives way is the same at every cutoff.
 * s1 + sat (clip(s1) - s1) is written out as keep s1 + sat c - knee c^3, c the clamped s1
 * (enaga_soft_clip's own steps): the state's path through the loop is then no longer than the
 * full clip's was, where the plain form adds a subtract, a multiply and an add to it. */
/* TEMPORARY (engine review, PR #355): STRATA_VA_SAT_FORM picks a form for tools/ti_loops.py and
 * a factory profile on the PC, which put va_back_lp24_sat at twice main's samples; the form that
 * wins stays and the switch goes. 0 the form above, 1 main's full clip (no cutoff scaling), 2 the
 * same blend associated as s1 - sat (s1 - c), 3 s1 - knee c^3 alone (exact while |s1| <= 1.5). */
#ifndef STRATA_VA_SAT_FORM
#define STRATA_VA_SAT_FORM 0
#endif
#if STRATA_VA_SAT_FORM == 1
#define VA_SAT(s) ((s).s1 = enaga_soft_clip((s).s1))
#elif STRATA_VA_SAT_FORM == 2
#define VA_SAT(s)                                                              \
    do {                                                                       \
        const float c_ = enaga_clamp((s).s1, -1.5f, 1.5f);                     \
        (s).s1 = ((s).s1 - sat * ((s).s1 - c_)) - knee * (c_ * c_ * c_);      \
    } while (0)
#elif STRATA_VA_SAT_FORM == 3
#define VA_SAT(s)                                                              \
    do {                                                                       \
        const float c_ = enaga_clamp((s).s1, -1.5f, 1.5f);                     \
        (s).s1 -= knee * (c_ * c_ * c_);                                       \
    } while (0)
#else
#define VA_SAT(s)                                                              \
    do {                                                                       \
        const float c_ = enaga_clamp((s).s1, -1.5f, 1.5f);                     \
        (s).s1 = (keep * (s).s1 + sat * c_) - knee * (c_ * c_ * c_);           \
    } while (0)
#endif
#define VA_FILTER_LP24_SAT(x, y)                                               \
    do {                                                                       \
        VA_FILTER_LP24(x, y);                                                  \
        VA_SAT(t2);                                                            \
    } while (0)
#define VA_FILTER_LP12_SAT(x, y)                                               \
    do {                                                                       \
        VA_FILTER_LP12(x, y);                                                  \
        VA_SAT(t2);                                                            \
    } while (0)
#define VA_FILTER_BP12_SAT(x, y)                                               \
    do {                                                                       \
        VA_FILTER_BP12(x, y);                                                  \
        VA_SAT(t2);                                                            \
    } while (0)
#define VA_FILTER_HP12_SAT(x, y)                                               \
    do {                                                                       \
        VA_FILTER_HP12(x, y);                                                  \
        VA_SAT(t2);                                                            \
    } while (0)

/* One function per filter mode, each with the envelope's three cases: twelve specialised,
 * branch-free loops, as Enaga keeps its own loops specialised on the output. */
#define VA_BACK_FUNCTION(NAME, FILTER)                                                         \
    static void NAME(float *restrict out, const float *restrict work, int n, enaga_svf *s1,    \
                     const enaga_svf_coefficients *c1, enaga_svf *s2,                          \
                     const enaga_svf_coefficients *c2, float pre, float inv_pre,               \
                     enaga_envelope *amp,                                                      \
                     const enaga_envelope_shape *shape, float drive, float g, float step,      \
                     float sat) {                                                              \
        const enaga_svf_coefficients k1 = *c1, k2 = *c2;                                       \
        enaga_svf t1 = *s1, t2 = *s2;                                                          \
        float l = amp->level;                                                                  \
        int i;                                                                                 \
        const float keep = 1.0f - sat, knee = sat * (4.0f / 27.0f);                           \
        (void)k1;    /* the 12 dB modes run only the second stage */                          \
        (void)keep;  /* the linear loops do not clip */                                       \
        (void)knee;                                                                            \
        switch (amp->stage) {                                                                  \
        case ENAGA_ENV_ATTACK:                                                                 \
        case ENAGA_ENV_DECAY:                                                                  \
        case ENAGA_ENV_SUSTAIN: {                                                              \
            const float a = shape->attack, d = shape->decay, sustain = shape->sustain;        \
            const int zero = sustain <= 0.0f;                                                  \
            int attack = amp->stage == ENAGA_ENV_ATTACK, decay = amp->stage == ENAGA_ENV_DECAY; \
            int ended = 0;                                                                     \
            VA_BACK_LOOP(FILTER, VA_ENV_ADS)                                                   \
            amp->stage = ended    ? ENAGA_ENV_IDLE                                             \
                         : attack ? ENAGA_ENV_ATTACK                                           \
                         : decay  ? ENAGA_ENV_DECAY                                            \
                                  : ENAGA_ENV_SUSTAIN;                                         \
            break;                                                                             \
        }                                                                                      \
        case ENAGA_ENV_RELEASE: {                                                              \
            const float r = shape->release;                                                    \
            VA_BACK_LOOP(FILTER, VA_ENV_RELEASE)                                               \
            if (l <= 0.0f) amp->stage = ENAGA_ENV_IDLE;                                        \
            break;                                                                             \
        }                                                                                      \
        default:                                                                               \
            VA_BACK_LOOP(FILTER, VA_ENV_HOLD)                                                  \
            break;                                                                             \
        }                                                                                      \
        amp->level = l;                                                                        \
        *s1 = t1;                                                                              \
        *s2 = t2;                                                                              \
    }

VA_BACK_FUNCTION(va_back_lp24, VA_FILTER_LP24)
VA_BACK_FUNCTION(va_back_lp12, VA_FILTER_LP12)
VA_BACK_FUNCTION(va_back_bp12, VA_FILTER_BP12)
VA_BACK_FUNCTION(va_back_hp12, VA_FILTER_HP12)
VA_BACK_FUNCTION(va_back_lp24_sat, VA_FILTER_LP24_SAT)
VA_BACK_FUNCTION(va_back_lp12_sat, VA_FILTER_LP12_SAT)
VA_BACK_FUNCTION(va_back_bp12_sat, VA_FILTER_BP12_SAT)
VA_BACK_FUNCTION(va_back_hp12_sat, VA_FILTER_HP12_SAT)

void strata_va_back(float *restrict out, const float *restrict work, int n, int mode, enaga_svf *s1,
                    const enaga_svf_coefficients *c1, enaga_svf *s2,
                    const enaga_svf_coefficients *c2, float pre, float inv_pre, enaga_envelope *amp,
                    const enaga_envelope_shape *shape, float drive, float gain, float step) {
    if (n <= 0) return;
    switch (mode) {
    case STRATA_VA_LP24:
        va_back_lp24(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                     0.0f);
        break;
    case STRATA_VA_LP12:
        va_back_lp12(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                     0.0f);
        break;
    case STRATA_VA_BP12:
        va_back_bp12(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                     0.0f);
        break;
    default:
        va_back_hp12(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                     0.0f);
        break;
    }
}

void strata_va_back_sat(float *restrict out, const float *restrict work, int n, int mode,
                        enaga_svf *s1, const enaga_svf_coefficients *c1, enaga_svf *s2,
                        const enaga_svf_coefficients *c2, float pre, float inv_pre,
                        enaga_envelope *amp, const enaga_envelope_shape *shape, float drive,
                        float gain, float step, float sat) {
    if (n <= 0) return;
    switch (mode) {
    case STRATA_VA_LP24:
        va_back_lp24_sat(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                         sat);
        break;
    case STRATA_VA_LP12:
        va_back_lp12_sat(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                         sat);
        break;
    case STRATA_VA_BP12:
        va_back_bp12_sat(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                         sat);
        break;
    default:
        va_back_hp12_sat(out, work, n, s1, c1, s2, c2, pre, inv_pre, amp, shape, drive, gain, step,
                         sat);
        break;
    }
}
