/* The insert chain's hand-written per-sample loops (chainloops.h). Built by cl6x when it is
 * installed, else GCC -- build_app.py routes *.ti.c to TI's compiler (docs/archive/BUDGET_MILESTONES.md, M2).
 *
 * The arithmetic is chain.cpp's, unchanged: same expressions, same order, same inline enaga
 * math, so a bypassed stage stays bit-identical and lo-fi quantises to the same levels. */
#include "chainloops.h"

#include <enaga/dsp/math.h>

void strata_chain_drive(float *restrict mono, int n, float positive, float negative, float pole,
                        float *dc) {
    float x1 = dc[0], y1 = dc[1];
    int i;
    for (i = 0; i < n; i++) {
        const float x = mono[i];
        /* One select picks the half's gain, so there is no branch; the cubic inside
         * enaga_soft_clip is the whole cost, and the output cannot leave +-1. */
        const float c = enaga_soft_clip(x * (x < 0.0f ? negative : positive));
        /* The DC blocker: y = c - c' + pole y', a zero at DC and a pole just inside it. Taking
         * the offset out lets a fully clipped wave tilt a little past +-1, so the stage's bound
         * is kept by a clamp on the way out; the state keeps the unclamped value. */
        y1 = c - x1 + pole * y1;
        x1 = c;
        mono[i] = enaga_clamp(y1, -1.0f, 1.0f);
    }
    dc[0] = x1;
    dc[1] = y1;
}

void strata_chain_dc_block(float *restrict mono, int n, float pole, float *dc) {
    float x1 = dc[0], y1 = dc[1];
    int i;
    for (i = 0; i < n; i++) {
        const float x = mono[i];
        y1 = x - x1 + pole * y1;
        x1 = x;
        mono[i] = y1;
    }
    dc[0] = x1;
    dc[1] = y1;
}

void strata_chain_drive_bias(float *restrict mono, int n, float gain, float bias, float scale,
                             float offset, float pole, float *dc) {
    float x1 = dc[0], y1 = dc[1];
    int i;
    for (i = 0; i < n; i++) {
        const float c = scale * (enaga_soft_clip(mono[i] * gain + bias) - offset);
        y1 = c - x1 + pole * y1;
        x1 = c;
        mono[i] = enaga_clamp(y1, -1.0f, 1.0f);
    }
    dc[0] = x1;
    dc[1] = y1;
}

void strata_chain_lofi(float *restrict mono, int n, uint32_t increment, float levels, float step,
                       float ceiling, uint32_t *phase, float *hold) {
    uint32_t p = *phase;
    float held = *hold;
    int i;
    for (i = 0; i < n; i++) {
        const uint32_t previous = p;
        p += increment;
        /* The wrap is the clock edge: that is the whole sample-and-hold. The held sample is
         * bounded first, because the bit crush rounds through an int. */
        held = (p < previous) ? enaga_clamp(mono[i], -ceiling, ceiling) : held;
        mono[i] = (float)enaga_floor_int(held * levels + 0.5f) * step;
    }
    *phase = p;
    *hold = held;
}

void strata_chain_duck(float *restrict mono, const float *restrict duck, int n, float depth) {
    int i;
    for (i = 0; i < n; i++) mono[i] *= 1.0f - depth * duck[i];
}

float strata_choke_fade(float *restrict mono, int n, float gain, float step) {
    int i;
    for (i = 0; i < n; i++) {
        gain = gain - step;
        gain = gain > 0.0f ? gain : 0.0f;
        mono[i] *= gain;
    }
    return gain;
}

void strata_ramp_pair_add(const float *restrict left, const float *restrict right,
                          float *restrict out_l, float *restrict out_r, int n, float *gain_l,
                          float *gain_r, float step_l, float step_r) {
    float l = *gain_l, r = *gain_r;
    int i;
    for (i = 0; i < n; i++) {
        l += step_l;
        r += step_r;
        out_l[i] += left[i] * l;
        out_r[i] += right[i] * r;
    }
    *gain_l = l;
    *gain_r = r;
}

void strata_pair_mid(float *restrict left, const float *restrict right, int n) {
    int i;
    for (i = 0; i < n; i++) left[i] = 0.5f * (left[i] + right[i]);
}

void strata_ramp_width_add(const float *restrict mono, const float *restrict side,
                           float *restrict out_l, float *restrict out_r, int n, float *gain_l,
                           float *gain_r, float *width, float step_l, float step_r, float step_w) {
    float l = *gain_l, r = *gain_r, w = *width;
    int i;
    for (i = 0; i < n; i++) {
        l += step_l;
        r += step_r;
        w += step_w;
        const float x = mono[i];
        const float s = w * side[i];
        out_l[i] += (x + s) * l;
        out_r[i] += (x - s) * r;
    }
    *gain_l = l;
    *gain_r = r;
    *width = w;
}

void strata_slap_glide(float *restrict delay, int n, float *current, float target, float rate) {
    float d = *current;
    int i;
    for (i = 0; i < n; i++) {
        d += (target - d) * rate;
        delay[i] = d;
    }
    *current = d;
}

void strata_slap_fresh(float *restrict taps, const float *restrict delays, int delay, int fresh,
                       int n) {
    int i;
    if (delays != 0) {
        /* read_linear's two taps are whole - i and one more back: both must be fresh. */
        for (i = 0; i < n; i++) taps[i] = (int)delays[i] + 1 - i < fresh ? taps[i] : 0.0f;
    } else {
        for (i = 0; i < n; i++) taps[i] = delay - i < fresh ? taps[i] : 0.0f;
    }
}

void strata_slap_mix(float *restrict mono, float *restrict taps, int n, float feedback,
                     float *gain, float step) {
    float g = *gain;
    int i;
    for (i = 0; i < n; i++) {
        g += step;
        const float x = mono[i];
        const float echo = taps[i];
        mono[i] = x + g * echo;
        taps[i] = x + feedback * echo;
    }
    *gain = g;
}

void strata_duck_curve(float *restrict out, int n, int at, float attack_step, float release_step,
                       int hold, int *stage_io, int *held_io, float *amount_io) {
    int stage = *stage_io, held = *held_io;
    float amount = *amount_io;
    int i;
    for (i = 0; i < n; i++) {
        /* The retrigger: the attack again, and the hold from the top. */
        const int trig = i == at;
        const int s = trig ? 1 : stage;
        const int h = trig ? hold : held;
        /* Every stage's next value, then one picked: attack adds to 1, hold counts down, release
         * takes back to 0, idle stays. The same adds and compares as the branches they replace. */
        const float up = amount + attack_step;
        const float down = amount - release_step;
        const int h1 = h - 1;
        const int up_done = up >= 1.0f;
        const int down_done = down <= 0.0f;
        amount = s == 1 ? (up_done ? 1.0f : up) : (s == 3 ? (down_done ? 0.0f : down) : amount);
        held = s == 2 ? h1 : h;
        stage = s == 1   ? (up_done ? 2 : 1)
                : s == 2 ? (h1 <= 0 ? 3 : 2)
                : s == 3 ? (down_done ? 0 : 3)
                         : s;
        out[i] = amount;
    }
    *stage_io = stage;
    *held_io = held;
    *amount_io = amount;
}
