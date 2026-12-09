/* Send A's classic delay and send C's chorus, per sample (sendloops.h). Built by cl6x when it is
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
