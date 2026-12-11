/* Two VA voices' back halves in one loop (vapairloops.h). Built by cl6x when it is installed,
 * else GCC -- build_app.py routes *.ti.c to TI's compiler.
 *
 * Each lane is strata_va_back's loop body (valoops.ti.c), with its variables suffixed by the
 * lane: the same Enaga filter step, the same branch-free envelope, the same tail expression, so
 * each lane's floats are the single call's. The macros below are valoops.ti.c's with a lane
 * argument; tests/test_vapair.cpp holds the two files together. */
#include "vapairloops.h"

#include <enaga/dsp/math.h>

#include "tihints.h"
#include "valoops.h"

#define VP_DRIVE(x) (enaga_soft_clip(pre * (x)) * inv_pre)

/* The filter, one sample of lane L: x in, y out (valoops.ti.c, VA_FILTER_*). */
#define VP_FILTER_LP24(L, x, y)                                                \
    do {                                                                       \
        float o_[3], p_[3];                                                    \
        enaga_svf_step(&t1##L, &k1##L, (x), &o_[0], &o_[1], &o_[2]);           \
        enaga_svf_step(&t2##L, &k2##L, o_[0], &p_[0], &p_[1], &p_[2]);         \
        (y) = p_[0];                                                           \
    } while (0)
#define VP_FILTER_ONE(OUT, L, x, y)                                            \
    do {                                                                       \
        float p_[3];                                                           \
        enaga_svf_step(&t2##L, &k2##L, (x), &p_[0], &p_[1], &p_[2]);           \
        (y) = p_[OUT];                                                         \
    } while (0)
#define VP_FILTER_LP12(L, x, y) VP_FILTER_ONE(0, L, x, y)
#define VP_FILTER_BP12(L, x, y) VP_FILTER_ONE(1, L, x, y)
#define VP_FILTER_HP12(L, x, y) VP_FILTER_ONE(2, L, x, y)

/* The envelope, one sample of lane L (valoops.ti.c, VA_ENV_ADS and VA_ENV_RELEASE). */
#define VP_ENV_ADS(L)                                                          \
    do {                                                                       \
        const float la_ = l##L + a##L * (ENAGA_ENV_ATTACK_TARGET - l##L);      \
        const float ld_ = l##L + d##L * (sustain##L - l##L);                   \
        const int peak_ = attack##L & (la_ >= 1.0f);                           \
        const int settled_ = (!attack##L) & decay##L & (ld_ - sustain##L < 1e-4f); \
        const int ends_ = (!attack##L) & zero##L & (ld_ < 1e-4f);              \
        l##L = attack##L ? (peak_ ? 1.0f : la_) : ends_ ? 0.0f : ld_;              \
        decay##L = (decay##L | peak_) & (!settled_);                           \
        attack##L &= (!peak_);                                                 \
        ended##L |= ends_;                                                     \
    } while (0)
#define VP_ENV_REL(L)                                                          \
    do {                                                                       \
        const float lr_ = l##L + r##L * (-0.001f - l##L);                      \
        l##L = lr_ <= 0.0f ? 0.0f : lr_;                                       \
    } while (0)

/* Each envelope case's setup before the loop and stage write-back after it, as strata_va_back's
 * switch has them. */
#define VP_SETUP_ADS(L, LANE)                                                  \
    const float a##L = (LANE)->shape->attack, d##L = (LANE)->shape->decay;     \
    const float sustain##L = (LANE)->shape->sustain;                           \
    const int zero##L = sustain##L <= 0.0f;                                    \
    int attack##L = (LANE)->amp->stage == ENAGA_ENV_ATTACK;                    \
    int decay##L = (LANE)->amp->stage == ENAGA_ENV_DECAY;                      \
    int ended##L = 0;
#define VP_FINISH_ADS(L, LANE)                                                 \
    (LANE)->amp->stage = ended##L    ? ENAGA_ENV_IDLE                          \
                         : attack##L ? ENAGA_ENV_ATTACK                        \
                         : decay##L  ? ENAGA_ENV_DECAY                         \
                                     : ENAGA_ENV_SUSTAIN;
#define VP_SETUP_REL(L, LANE) const float r##L = (LANE)->shape->release;
#define VP_FINISH_REL(L, LANE)                                                 \
    if (l##L <= 0.0f) (LANE)->amp->stage = ENAGA_ENV_IDLE;

/* One specialised loop: a filter mode, and lane A's and lane B's envelope cases. Each output
 * sample takes lane A's add and then lane B's, the order of the two single calls. */
#define VP_FUNCTION(NAME, FILTER, ENVA, ENVB)                                                  \
    static void NAME(float *restrict out, int n, float pre, float inv_pre, float drive,        \
                     const strata_va_lane *A, const strata_va_lane *B) {                       \
        const float *restrict wa = A->work;                                                    \
        const float *restrict wb = B->work;                                                    \
        const enaga_svf_coefficients k1a = *A->c1, k2a = *A->c2;                               \
        const enaga_svf_coefficients k1b = *B->c1, k2b = *B->c2;                               \
        enaga_svf t1a = *A->s1, t2a = *A->s2, t1b = *B->s1, t2b = *B->s2;                      \
        float la = A->amp->level, lb = B->amp->level;                                          \
        float ga = A->gain, gb = B->gain;                                                      \
        const float stepa = A->step, stepb = B->step;                                          \
        int i;                                                                                 \
        (void)k1a;    /* the 12 dB modes run only the second stage */                          \
        (void)k1b;                                                                             \
        VP_SETUP_##ENVA(a, A)                                                                  \
        VP_SETUP_##ENVB(b, B)                                                                  \
        STRATA_BLOCK_LOOP                                                                      \
        for (i = 0; i < n; i++) {                                                              \
            float ya, yb, o;                                                                   \
            const float xa = pre > 0.0f ? VP_DRIVE(wa[i]) : wa[i];                             \
            const float xb = pre > 0.0f ? VP_DRIVE(wb[i]) : wb[i];                             \
            FILTER(a, xa, ya);                                                                 \
            FILTER(b, xb, yb);                                                                 \
            VP_ENV_##ENVA(a);                                                                  \
            VP_ENV_##ENVB(b);                                                                  \
            o = out[i];                                                                        \
            o += ga * (enaga_soft_clip(drive * ya) * la);                                      \
            o += gb * (enaga_soft_clip(drive * yb) * lb);                                      \
            out[i] = o;                                                                        \
            ga += stepa;                                                                       \
            gb += stepb;                                                                       \
        }                                                                                      \
        VP_FINISH_##ENVA(a, A)                                                                 \
        VP_FINISH_##ENVB(b, B)                                                                 \
        A->amp->level = la;                                                                    \
        B->amp->level = lb;                                                                    \
        *A->s1 = t1a;                                                                          \
        *A->s2 = t2a;                                                                          \
        *B->s1 = t1b;                                                                          \
        *B->s2 = t2b;                                                                          \
    }

#define VP_MODE(MODE, FILTER)                                                  \
    VP_FUNCTION(vp_##MODE##_ads_ads, FILTER, ADS, ADS)                         \
    VP_FUNCTION(vp_##MODE##_ads_rel, FILTER, ADS, REL)                         \
    VP_FUNCTION(vp_##MODE##_rel_ads, FILTER, REL, ADS)                         \
    VP_FUNCTION(vp_##MODE##_rel_rel, FILTER, REL, REL)

VP_MODE(lp24, VP_FILTER_LP24)
VP_MODE(lp12, VP_FILTER_LP12)
VP_MODE(bp12, VP_FILTER_BP12)
VP_MODE(hp12, VP_FILTER_HP12)

typedef void (*vp_loop)(float *restrict, int, float, float, float, const strata_va_lane *,
                        const strata_va_lane *);

/* [mode][lane A's case][lane B's case], 0 attack-decay-sustain, 1 release. */
static const vp_loop vp_loops[4][2][2] = {
    {{vp_lp24_ads_ads, vp_lp24_ads_rel}, {vp_lp24_rel_ads, vp_lp24_rel_rel}},
    {{vp_lp12_ads_ads, vp_lp12_ads_rel}, {vp_lp12_rel_ads, vp_lp12_rel_rel}},
    {{vp_bp12_ads_ads, vp_bp12_ads_rel}, {vp_bp12_rel_ads, vp_bp12_rel_rel}},
    {{vp_hp12_ads_ads, vp_hp12_ads_rel}, {vp_hp12_rel_ads, vp_hp12_rel_rel}},
};

/* 0 for attack, decay or sustain, 1 for release, -1 for any other stage (no paired loop). */
static int vp_case(int stage) {
    return stage == ENAGA_ENV_RELEASE ? 1
           : (stage == ENAGA_ENV_ATTACK || stage == ENAGA_ENV_DECAY || stage == ENAGA_ENV_SUSTAIN)
               ? 0
               : -1;
}

static void vp_single(float *out, int n, int mode, float pre, float inv_pre, float drive,
                      const strata_va_lane *v) {
    strata_va_back(out, v->work, n, mode, v->s1, v->c1, v->s2, v->c2, pre, inv_pre, v->amp,
                   v->shape, drive, v->gain, v->step);
}

void strata_va_back_pair(float *out, int n, int mode, float pre, float inv_pre, float drive,
                         const strata_va_lane *a, const strata_va_lane *b) {
    if (n <= 0) return;
    const int ca = vp_case(a->amp->stage), cb = vp_case(b->amp->stage);
    if (ca < 0 || cb < 0) {
        vp_single(out, n, mode, pre, inv_pre, drive, a);
        vp_single(out, n, mode, pre, inv_pre, drive, b);
        return;
    }
    const int m = mode == STRATA_VA_LP24   ? 0
                  : mode == STRATA_VA_LP12 ? 1
                  : mode == STRATA_VA_BP12 ? 2
                                           : 3;
    vp_loops[m][ca][cb](out, n, pre, inv_pre, drive, a, b);
}
