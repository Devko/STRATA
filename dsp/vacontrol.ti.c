/* The VA voice's control step (vacontrol.h). Built by cl6x when it is installed, else GCC --
 * build_app.py routes *.ti.c to TI's compiler.
 *
 * The arithmetic is what VaVoice::run did in C++, unchanged: same expressions, same order, same
 * associations, same inline Enaga math (dsp/va.cpp has the reasons for each step). */
#include "vacontrol.h"

#include <enaga/dsp/math.h>

/* SvfCoefficients::from_g (enaga/dsp/filter.hpp), as C. */
static inline enaga_svf_coefficients va_from_g(float g, float k) {
    enaga_svf_coefficients c;
    c.k = k;
    c.a1 = enaga_reciprocal(1.0f + g * (g + k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    return c;
}

void strata_va_control(strata_va_ctl *restrict v, const strata_va_ctl_settings *restrict s,
                       enaga_envelope *restrict fenv_state, const enaga_svf *restrict res,
                       strata_va_filter_cache *shared, int lp24, strata_va_step *restrict out) {
    /* The glide, and the filter envelope's step. */
    const float coef = v->slide && s->slide_coef < s->glide_coef ? s->slide_coef : s->glide_coef;
    float pitch;
    float dt1, inv1, dt2, inv2, dt_sub, inv_sub;
    float fenv, vel, g, k, level, over, k_live;
    int hit;

    v->pitch += coef * (v->target - v->pitch);
    fenv = enaga_envelope_step(fenv_state, v->accent ? &s->fenv_shape_accent : &s->fenv_shape);

    /* The oscillators' increments, recomputed only when the pitch, the rate or a ratio moved. */
    pitch = v->pitch + s->pitch_mod;
    if (pitch != v->osc_pitch || s->inv_rate != v->osc_inv_rate || s->ratio1 != v->osc_ratio1 ||
        s->ratio2 != v->osc_ratio2) {
        const float hz = 440.0f * enaga_semitones(pitch - 69.0f);
        v->osc_pitch = pitch;
        v->osc_inv_rate = s->inv_rate;
        v->osc_ratio1 = s->ratio1;
        v->osc_ratio2 = s->ratio2;
        v->dt0 = enaga_clamp(hz * s->inv_rate, 1e-5f, 0.45f);
        v->inv0 = enaga_reciprocal(v->dt0);
        if (s->ratio1 == 1.0f) {
            v->dt1 = v->dt0;
            v->inv1 = v->inv0;
        } else {
            v->dt1 = enaga_clamp(v->dt0 * s->ratio1, 1e-5f, 0.45f);
            v->inv1 = enaga_reciprocal(v->dt1);
        }
        v->dt2 = enaga_clamp(v->dt0 * s->ratio2, 1e-5f, 0.45f);
        v->inv2 = enaga_reciprocal(v->dt2);
    }
    dt1 = v->dt1;
    inv1 = v->inv1;
    dt2 = v->dt2;
    inv2 = v->inv2;
    dt_sub = 0.5f * v->dt0;
    inv_sub = 2.0f * v->inv0;
    /* DRF: each oscillator off by its own wandering ratio, the sub following OSC 1. */
    if (s->drift > 0.0f) {
        float a, b;
        if (--v->drift_left <= 0) {
            v->aim1 = strata_va_drift_draw(v);
            v->aim2 = strata_va_drift_draw(v);
            v->drift_left = STRATA_VA_DRIFT_STEPS;
        }
        v->drift1 += STRATA_VA_DRIFT_COEF * (v->aim1 - v->drift1);
        v->drift2 += STRATA_VA_DRIFT_COEF * (v->aim2 - v->drift2);
        a = s->drift * v->drift1;
        b = s->drift * v->drift2;
        dt1 *= 1.0f + a;
        inv1 *= 1.0f - a;
        dt2 *= 1.0f + b;
        inv2 *= 1.0f - b;
        dt_sub *= 1.0f + a;
        inv_sub *= 1.0f - a;
    }

    /* The cutoff: the envelope, the accent and velocity, through the block's shared cache. */
    vel = s->vel_cut_semis * (v->velocity - STRATA_VA_VELOCITY_REF);
    hit = shared != 0 ? strata_va_cache_find(shared, fenv, v->accent, vel) : -1;
    if (hit >= 0) {
        g = shared->entries[hit].g;
        k = shared->entries[hit].k;
    } else {
        float semis = s->env_semis * fenv;
        float cutoff;
        if (v->accent) {
            const float opened = semis * STRATA_VA_ACCENT_ENV_SCALE + STRATA_VA_ACCENT_CUT_SEMIS;
            const float most = semis + STRATA_VA_ACCENT_MAX_SEMIS;
            semis = opened < most ? opened : most;
        }
        semis += vel;
        cutoff = enaga_clamp(s->cutoff_hz * enaga_semitones(semis), 20.0f, 0.45f * s->rate);
        g = enaga_tan_pi(cutoff * s->inv_rate);
        k = s->k_res;
        if (shared != 0) strata_va_cache_add(shared, fenv, v->accent, vel, g, k);
    }

    /* Key tracking, worked out when the note or the amount changes. */
    if (v->pitch != v->track_pitch || s->key_track != v->track_amount) {
        const float above = v->pitch - STRATA_VA_KEY_TRACK_PIVOT;
        v->track_pitch = v->pitch;
        v->track_amount = s->key_track;
        v->track = s->key_track > 0.0f && above > 0.0f ? enaga_semitones(s->key_track * above) : 1.0f;
    }
    if (v->track != 1.0f) {
        g *= v->track;
        if (g > STRATA_VA_MAX_G) g = STRATA_VA_MAX_G;
    }
    /* VA POLY's voice cards. */
    if (s->cut_spread > 0.0f) {
        g *= 1.0f + s->cut_spread * v->cut_unit;
        if (g > STRATA_VA_MAX_G) g = STRATA_VA_MAX_G;
    }

    /* ACC, the accent sweep. */
    if (s->sweep_semis > 0.0f) {
        const float aim = v->accent ? fenv : 0.0f;
        const float rate = aim > v->sweep_charge ? s->sweep_up : s->sweep_down;
        v->sweep_charge += rate * (aim - v->sweep_charge);
        if (v->sweep_charge < STRATA_VA_SWEEP_SILENT) v->sweep_charge = 0.0f;
        v->sweep_factor =
            v->sweep_charge > 0.0f ? enaga_semitones(s->sweep_semis * v->sweep_charge) : 1.0f;
    } else {
        v->sweep_charge = 0.0f;
        v->sweep_factor = 1.0f;
    }
    if (v->sweep_factor != 1.0f) {
        g *= v->sweep_factor;
        if (g > STRATA_VA_MAX_G) g = STRATA_VA_MAX_G;
    }

    /* The resonance limiter, from the resonant stage's level as the last slice left it. */
    level = res->s1 * res->s1 + res->s2 * res->s2;
    over = level - STRATA_VA_RES_LIMIT_SQ;
    k_live = over > 0.0f ? k + STRATA_VA_RES_LIMIT_DAMP * over : k;

    out->fenv = fenv;
    out->dt1 = dt1;
    out->inv1 = inv1;
    out->dt2 = dt2;
    out->inv2 = inv2;
    out->dt_sub = dt_sub;
    out->inv_sub = inv_sub;
    out->g = g;
    out->c2 = va_from_g(g, k_live);
    /* LP24's first stage only: the 12 dB modes never read c1, so they skip its reciprocal. */
    out->c1 = lp24 ? va_from_g(g, STRATA_VA_STAGE_ONE_K) : out->c2;
}
