/* The VA voice's control step, as plain C for TI's cl6x (vacontrol.ti.c).
 *
 * VaVoice::run (dsp/va.cpp) has no per-sample loop of its own: the oscillators and the noise are
 * Enaga's block functions and the filter, envelope and tail are strata_va_back (valoops.ti.c),
 * all built by cl6x. What was left in the C++ was the step run once a slice, before any of them:
 * the glide, the filter envelope's step, the oscillators' increments and DRF's wander, the cutoff
 * (VaFilterCache, key tracking, the voice card spread, ACC's sweep), the resonance limiter and
 * the two sets of SVF coefficients. It is all straight-line float arithmetic through Enaga's
 * inline math (exp2 for every semitones, tan_pi's two polynomials, the reciprocals' Newton
 * steps), so it was tic6x GCC's to schedule, and a cl6x profile of `stack` gave VaVoice::run's
 * own samples 6.5% of the guest: six VA POLY voices run it four times a block each. cl6x packs
 * straight-line code into the eight units far better than GCC does, which is the whole point of
 * the move; nothing in it changed.
 *
 * Bit-exact against the C++ it replaces: the same expressions, in the same order and with the
 * same associations, through the same inline Enaga math. tests/test_vacontrol.cpp holds it to
 * `==` against a copy of that C++, state and outputs, over glide, slide, accent, velocity, DRF,
 * key tracking, the card spread, ACC, the limiter, the shared cache and every slice length. */
#ifndef STRATA_VACONTROL_H
#define STRATA_VACONTROL_H

#include <stdint.h>

#include <enaga/dsp.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The voice's control-rate constants (dsp/va.cpp says what each is for). */
#define STRATA_VA_STAGE_ONE_K 1.414f      /* LP24's first stage: Butterworth-damped, Q 0.71 */
#define STRATA_VA_RES_LIMIT_SQ 0.4f       /* the resonance limiter's knee, amplitude squared */
#define STRATA_VA_RES_LIMIT_DAMP 0.08f    /* and k's rise per unit above it */
#define STRATA_VA_DRIFT_STEPS 96          /* DRF: a new point every 96 control steps */
#define STRATA_VA_DRIFT_COEF 0.0013f      /* smoothed by this one-pole a step */
#define STRATA_VA_MAX_G 6.3137515f        /* tan(pi x 0.45): g at the cutoff's ceiling */
#define STRATA_VA_ACCENT_CUT_SEMIS 10.0f  /* an accent's base cutoff lift */
#define STRATA_VA_ACCENT_ENV_SCALE 1.5f   /* and its sweep's reach */
#define STRATA_VA_ACCENT_MAX_SEMIS 18.0f  /* capped this far above the plain sweep */
#define STRATA_VA_SWEEP_SILENT 1e-4f      /* ACC: a charge under this is none */
#define STRATA_VA_KEY_TRACK_PIVOT 60.0f   /* key tracking starts above middle C */
/* Velocity 100 of 127, where velocity moves the cutoff by nothing (D15): the float that
 * 100.0f * (1.0f / 127.0f) rounds to, written out so no compiler's folding can differ. */
#define STRATA_VA_VELOCITY_REF 0x1.93264cp-1f

/* VaFilterCache's storage (dsp/va.hpp): the (g, k) pairs this block's voices have worked out,
 * keyed on what they depend on. */
#define STRATA_VA_CACHE_ENTRIES 8
typedef struct {
    float fenv;
    float vel;        /* the note's velocity offset in semitones (D15): a key, like accent */
    float g;
    float k;
    int32_t accent;
} strata_va_filter_entry;

typedef struct {
    strata_va_filter_entry entries[STRATA_VA_CACHE_ENTRIES];
    int32_t count;
} strata_va_filter_cache;

static inline int strata_va_cache_find(const strata_va_filter_cache *c, float fenv, int accent,
                                       float vel) {
    int i;
    for (i = 0; i < c->count; i++) {
        if (c->entries[i].fenv == fenv && c->entries[i].accent == accent && c->entries[i].vel == vel) {
            return i;
        }
    }
    return -1;
}

static inline void strata_va_cache_add(strata_va_filter_cache *c, float fenv, int accent, float vel,
                                       float g, float k) {
    if (c->count >= STRATA_VA_CACHE_ENTRIES) return;
    c->entries[c->count].fenv = fenv;
    c->entries[c->count].vel = vel;
    c->entries[c->count].accent = accent;
    c->entries[c->count].g = g;
    c->entries[c->count].k = k;
    c->count++;
}

/* What the control step reads of VaSettings, which is built on this (dsp/va.hpp): the C++ reads
 * the same fields by the same names, so nothing is copied a slice. */
typedef struct {
    enaga_envelope_shape fenv_shape, fenv_shape_accent;
    float rate;
    float inv_rate;
    float ratio1;
    float ratio2;
    float cutoff_hz;       /* CUT */
    float k_res;           /* RES as the resonant stage's k = 1 / Q */
    float env_semis;       /* ENV, semitones of cutoff at envelope 1 */
    float vel_cut_semis;   /* velocity to cutoff, semitones per unit away from 100 (D15) */
    float key_track;       /* POLY: how far the cutoff follows the note above the pivot */
    float sweep_semis;     /* ACC */
    float sweep_up;
    float sweep_down;
    float glide_coef;
    float slide_coef;
    float pitch_mod;       /* the LFO on TUN, semitones */
    float drift;           /* DRF */
    float cut_spread;      /* VA POLY's voice cards */
} strata_va_ctl_settings;

/* The voice's control-rate state (VaVoice holds one; dsp/va.hpp says what each is). */
typedef struct {
    float pitch, target;
    float velocity;
    int32_t accent, slide;
    float sweep_charge, sweep_factor;
    uint32_t drift_rng;
    float drift1, drift2, aim1, aim2;
    int32_t drift_left;
    float cut_unit;
    float osc_pitch, osc_inv_rate, osc_ratio1, osc_ratio2;
    float track, track_pitch, track_amount;
    float dt0, inv0, dt1, inv1, dt2, inv2;
} strata_va_ctl;

/* One control step's results: the slice's oscillator increments (DRF applied), the filter
 * envelope's level, the cutoff's g and the two stages' coefficients. */
typedef struct {
    float fenv;
    float dt1, inv1, dt2, inv2, dt_sub, inv_sub;
    float g;
    enaga_svf_coefficients c1, c2;
} strata_va_step;

/* DRF's generator: a xorshift to -1 .. 1. VaVoice::gate_on draws from it too. */
static inline float strata_va_drift_draw(strata_va_ctl *v) {
    v->drift_rng ^= v->drift_rng << 13;
    v->drift_rng ^= v->drift_rng >> 17;
    v->drift_rng ^= v->drift_rng << 5;
    return (float)(int32_t)v->drift_rng * (1.0f / 2147483648.0f);
}

/* One control step of voice `v`. `fenv` is its filter envelope, `res` the resonant stage's state
 * as the last slice left it (read only, for the limiter), `shared` the block's cache or NULL.
 * `lp24` asks for LP24's first-stage coefficients in out->c1; otherwise c1 is c2. */
void strata_va_control(strata_va_ctl *v, const strata_va_ctl_settings *s, enaga_envelope *fenv,
                       const enaga_svf *res, strata_va_filter_cache *shared, int lp24,
                       strata_va_step *out);

#ifdef __cplusplus
}
#endif

#endif
