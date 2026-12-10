/* Send A's classic delay, send B's classic reverb and send C's chorus, per sample (sendloops.h). Built by cl6x when it is
 * installed, else GCC. Nothing here branches or divides. */
#include "sendloops.h"

#include "tihints.h"

/* --- the classic delay --------------------------------------------------------------------- */

/* enaga_stereo_delay_set keeps the delay at 16 frames or more, so a chunk of 16 never reads its
 * own writes: the reads come first and the writes after, as Enaga's loop does. */
#define CLASSIC_CHUNK 16

static void classic_chunk(enaga_stereo_delay *restrict s, float *restrict hp, float cut,
                          const float *restrict in_l, const float *restrict in_r,
                          float *restrict out_l, float *restrict out_r, int m, float mix) {
    float el[CLASSIC_CHUNK], er[CLASSIC_CHUNK], wl[CLASSIC_CHUNK], wr[CLASSIC_CHUNK];
    const float *bl = s->left.buffer, *br = s->right.buffer;
    const uint32_t ml = s->left.mask, mr = s->right.mask, pl = s->left.write, pr = s->right.write;
    const float target = s->target, tone = s->tone, feedback = s->feedback;
    float current = s->current, yl = s->damp_l.y, yr = s->damp_r.y, hl = hp[0], hr = hp[1];
    int i;
    /* Reads: the gliding time, the interpolated taps, the tone low-pass, the low cut. */
    STRATA_BLOCK_LOOP
    for (i = 0; i < m; i++) {
        current += 0.0005f * (target - current);
        const int whole = (int)current;
        const float frac = current - (float)whole;
        const uint32_t at_l = pl + (uint32_t)i - (uint32_t)whole;
        const uint32_t at_r = pr + (uint32_t)i - (uint32_t)whole;
        const float al = bl[at_l & ml], ar = br[at_r & mr];
        const float l = al + (bl[(at_l - 1) & ml] - al) * frac;
        const float r = ar + (br[(at_r - 1) & mr] - ar) * frac;
        yl += tone * (l - yl);
        yr += tone * (r - yr);
        hl += cut * (yl - hl);
        hr += cut * (yr - hr);
        el[i] = yl - hl;
        er[i] = yr - hr;
    }
    s->current = current;
    s->damp_l.y = yl;
    s->damp_r.y = yr;
    hp[0] = hl;
    hp[1] = hr;
    /* Writes: the feed plus the filtered echoes, crossed in ping-pong; and the echoes out. */
    if (s->ping_pong) {
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) {
            wl[i] = 0.5f * (in_l[i] + in_r[i]) + feedback * er[i];
            wr[i] = feedback * el[i];
        }
    } else {
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) {
            wl[i] = in_l[i] + feedback * el[i];
            wr[i] = in_r[i] + feedback * er[i];
        }
    }
    enaga_delay_write_block(&s->left, wl, m);
    enaga_delay_write_block(&s->right, wr, m);
    STRATA_BLOCK_LOOP
    for (i = 0; i < m; i++) {
        out_l[i] += mix * el[i];
        out_r[i] += mix * er[i];
    }
}

void strata_classic_delay(enaga_stereo_delay *s, float hp[2], float cut, const float *in_l,
                          const float *in_r, float *out_l, float *out_r, int n, float mix) {
    while (n > 0) {
        const int m = n < CLASSIC_CHUNK ? n : CLASSIC_CHUNK;
        classic_chunk(s, hp, cut, in_l, in_r, out_l, out_r, m, mix);
        in_l += m;
        in_r += m;
        out_l += m;
        out_r += m;
        n -= m;
    }
}

/* --- the classic reverb ------------------------------------------------------------------- */

/* Enaga's lengths at 48 kHz (effects.c): primes. */
static const uint32_t kReverbLines[STRATA_REVERB_LINES] = {1123, 1361, 1597, 1823,
                                                           2083, 2357, 2689, 3037};
static const uint32_t kReverbDiffusers[STRATA_REVERB_DIFFUSERS] = {149, 211, 293, 397};

uint32_t strata_reverb_frames(float rate) {
    const float scale = rate * (1.0f / 48000.0f);
    uint32_t total = 0;
    int j;
    for (j = 0; j < STRATA_REVERB_LINES; j++)
        total += enaga_delay_size((uint32_t)((float)kReverbLines[j] * scale));
    for (j = 0; j < STRATA_REVERB_DIFFUSERS; j++)
        total += enaga_delay_size((uint32_t)((float)kReverbDiffusers[j] * scale));
    return total;
}

void strata_reverb_init(strata_reverb *r, strata_ring16 *rings, float rate) {
    const float scale = rate * (1.0f / 48000.0f);
    int j;
    r->rate = rate;
    r->write = 0;
    for (j = 0; j < STRATA_REVERB_LINES; j++) {
        const uint32_t size = enaga_delay_size(r->length[j] = (uint32_t)((float)kReverbLines[j] * scale));
        r->line[j] = rings;
        r->line_mask[j] = size - 1;
        r->damp[j] = 0.0f;
        rings += size;
    }
    for (j = 0; j < STRATA_REVERB_DIFFUSERS; j++) {
        const uint32_t size =
            enaga_delay_size(r->diffuse_length[j] = (uint32_t)((float)kReverbDiffusers[j] * scale));
        r->diffuser[j] = rings;
        r->diffuser_mask[j] = size - 1;
        rings += size;
    }
    strata_reverb_set(r, 2.0f, 0.5f);
}

void strata_reverb_set(strata_reverb *r, float decay_s, float damping) {
    int j;
    decay_s = enaga_clamp(decay_s, 0.2f, 30.0f);
    for (j = 0; j < STRATA_REVERB_LINES; j++)   /* 10^(-3 length / (T60 rate)) */
        r->gain[j] = enaga_exp2(-9.96578428f * (float)r->length[j] * enaga_reciprocal(decay_s * r->rate));
    r->damping = enaga_one_pole_coefficient(enaga_lerp(14000.0f, 1500.0f, enaga_clamp(damping, 0.0f, 1.0f)),
                                            r->rate);
}

/* A chunk is never longer than the shortest delay (a diffuser's, 149 frames at 48 kHz), so each
 * chunk reads its rings before it writes them, as Enaga's does. */
#define REVERB_CHUNK 64

static void reverb_chunk16(strata_reverb *restrict r, const float *restrict in,
                           float *restrict out_l, float *restrict out_r, int m, float mix) {
    float x[REVERB_CHUNK], t[REVERB_CHUNK], v[REVERB_CHUNK];
    float s[STRATA_REVERB_LINES][REVERB_CHUNK];
    const uint32_t w = r->write;
    int i, j;
    STRATA_BLOCK_LOOP
    for (i = 0; i < m; i++) x[i] = 0.25f * in[i];
    /* Schroeder all-passes, g = 0.6. */
    for (j = 0; j < STRATA_REVERB_DIFFUSERS; j++) {
        strata_ring16 *restrict ring = r->diffuser[j];
        const uint32_t mask = r->diffuser_mask[j], from = w - r->diffuse_length[j];
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) t[i] = strata_ring_get(ring[(from + (uint32_t)i) & mask]);
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) {
            const float u = x[i] + 0.6f * t[i];
            v[i] = u;
            x[i] = t[i] - 0.6f * u;
        }
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) ring[(w + (uint32_t)i) & mask] = strata_ring_put(v[i]);
    }
    /* The network: each line's output, damped and scaled; the eight one-poles side by side. */
    for (j = 0; j < STRATA_REVERB_LINES; j++) {
        const strata_ring16 *restrict ring = r->line[j];
        const uint32_t mask = r->line_mask[j], from = w - r->length[j];
        float *restrict sj = s[j];
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) sj[i] = strata_ring_get(ring[(from + (uint32_t)i) & mask]);
    }
    {
        const float a = r->damping;
        float y0 = r->damp[0], y1 = r->damp[1], y2 = r->damp[2], y3 = r->damp[3];
        float y4 = r->damp[4], y5 = r->damp[5], y6 = r->damp[6], y7 = r->damp[7];
        const float g0 = r->gain[0], g1 = r->gain[1], g2 = r->gain[2], g3 = r->gain[3];
        const float g4 = r->gain[4], g5 = r->gain[5], g6 = r->gain[6], g7 = r->gain[7];
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) {
            y0 += a * (s[0][i] - y0); s[0][i] = y0 * g0;
            y1 += a * (s[1][i] - y1); s[1][i] = y1 * g1;
            y2 += a * (s[2][i] - y2); s[2][i] = y2 * g2;
            y3 += a * (s[3][i] - y3); s[3][i] = y3 * g3;
            y4 += a * (s[4][i] - y4); s[4][i] = y4 * g4;
            y5 += a * (s[5][i] - y5); s[5][i] = y5 * g5;
            y6 += a * (s[6][i] - y6); s[6][i] = y6 * g6;
            y7 += a * (s[7][i] - y7); s[7][i] = y7 * g7;
        }
        r->damp[0] = y0; r->damp[1] = y1; r->damp[2] = y2; r->damp[3] = y3;
        r->damp[4] = y4; r->damp[5] = y5; r->damp[6] = y6; r->damp[7] = y7;
    }
    /* The 8-point Hadamard transform scaled by 1 / sqrt(8), the outputs, and what goes back. */
    STRATA_BLOCK_LOOP
    for (i = 0; i < m; i++) {
        const float a0 = s[0][i] + s[1][i], a1 = s[0][i] - s[1][i];
        const float a2 = s[2][i] + s[3][i], a3 = s[2][i] - s[3][i];
        const float a4 = s[4][i] + s[5][i], a5 = s[4][i] - s[5][i];
        const float a6 = s[6][i] + s[7][i], a7 = s[6][i] - s[7][i];
        const float b0 = a0 + a2, b2 = a0 - a2, b1 = a1 + a3, b3 = a1 - a3;
        const float b4 = a4 + a6, b6 = a4 - a6, b5 = a5 + a7, b7 = a5 - a7;
        const float h0 = (b0 + b4) * 0.35355339f, h4 = (b0 - b4) * 0.35355339f;
        const float h1 = (b1 + b5) * 0.35355339f, h5 = (b1 - b5) * 0.35355339f;
        const float h2 = (b2 + b6) * 0.35355339f, h6 = (b2 - b6) * 0.35355339f;
        const float h3 = (b3 + b7) * 0.35355339f, h7 = (b3 - b7) * 0.35355339f;
        out_l[i] += mix * (h0 + h2 + h4 + h6);
        out_r[i] += mix * (h1 + h3 + h5 + h7);
        s[0][i] = h0 + x[i]; s[1][i] = h1 + x[i]; s[2][i] = h2 + x[i]; s[3][i] = h3 + x[i];
        s[4][i] = h4 + x[i]; s[5][i] = h5 + x[i]; s[6][i] = h6 + x[i]; s[7][i] = h7 + x[i];
    }
    for (j = 0; j < STRATA_REVERB_LINES; j++) {
        strata_ring16 *restrict ring = r->line[j];
        const uint32_t mask = r->line_mask[j];
        const float *restrict sj = s[j];
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) ring[(w + (uint32_t)i) & mask] = strata_ring_put(sj[i]);
    }
    r->write = w + (uint32_t)m;
}

void strata_reverb_process(strata_reverb *r, const float *in, float *out_l, float *out_r, int n,
                           float mix) {
    while (n > 0) {
        const int m = n < REVERB_CHUNK ? n : REVERB_CHUNK;
        reverb_chunk16(r, in, out_l, out_r, m, mix);
        in += m;
        out_l += m;
        out_r += m;
        n -= m;
    }
}

/* --- the BBD ensemble ---------------------------------------------------------------------- */

#define BBD_MASK (STRATA_BBD_RING - 1)
/* The shortest delay is 64 frames or more (strata_bbd_block), so a chunk of 32 reads only frames
 * written before it: every read comes first, every write after. */
#define BBD_CHUNK 32

void strata_bbd_process(strata_bbd *restrict c, const strata_bbd_block *restrict b,
                        const float *restrict in, float *restrict out_l, float *restrict out_r,
                        int n, float level) {
    float *restrict ring = c->ring;
    const float step = b->step, low = b->min_frames, span = b->span_frames, lp = b->lp;
    float phase = c->phase, yl = c->lp_l, yr = c->lp_r;
    int w = c->write, base, m, i;
    for (base = 0; base < n; base += m) {
        m = n - base < BBD_CHUNK ? n - base : BBD_CHUNK;
        /* Reads: frame i's delay from the triangle, both sides interpolated, each low-passed. */
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) {
            phase += step;
            phase = phase >= 2.0f ? phase - 2.0f : phase;
            const float tri = phase < 1.0f ? phase : 2.0f - phase;
            const float dl = low + span * tri;
            const float dr = low + span * (1.0f - tri);
            const int il = (int)dl, ir = (int)dr;
            const float fl = dl - (float)il, fr = dr - (float)ir;
            const int at = w + i;
            const float a0 = ring[(at - il) & BBD_MASK], a1 = ring[(at - il - 1) & BBD_MASK];
            const float b0 = ring[(at - ir) & BBD_MASK], b1 = ring[(at - ir - 1) & BBD_MASK];
            yl += lp * (a0 + (a1 - a0) * fl - yl);
            yr += lp * (b0 + (b1 - b0) * fr - yr);
            out_l[base + i] += level * yl;
            out_r[base + i] += level * yr;
        }
        /* Writes. */
        STRATA_BLOCK_LOOP
        for (i = 0; i < m; i++) ring[(w + i) & BBD_MASK] = in[base + i];
        w = (w + m) & BBD_MASK;
    }
    c->write = w;
    c->phase = phase;
    c->lp_l = yl;
    c->lp_r = yr;
}
