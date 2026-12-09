/* The drum machines' per-sample loops, as plain C for TI's cl6x (drumloops.ti.c).
 *
 * CLAUDE.md: hot inner loops go in *.ti.c, which build_app.py sends to cl6x while everything
 * else goes through GCC. These are the loops the three machines' own cost comments named as the
 * candidates -- KICK's body shaper and click, SNARE's tuned pair, HAT's square bank and VCA --
 * plus the declick ramp all three share. Each one is the body of what was a loop in kick.cpp,
 * snare.cpp or hat.cpp, moved unchanged: same expressions, same order, same enaga math
 * (<enaga/dsp/math.h>, which is inline C and so identical from either compiler). Anything
 * already an Enaga block function (Svf::process, Envelope::render, OnePole::process, the
 * enaga_* buffer calls) is left alone -- those are in Enaga's own cl6x-built library already.
 *
 * State the C++ carries between blocks is passed by pointer and written back, so a voice's
 * phase, slew and RNG stream continue exactly as they did.
 *
 * Buffers never overlap unless a function says it works in place. n is a whole block or a
 * slice of one; nothing here divides or branches. */
#ifndef STRATA_DRUMLOOPS_H
#define STRATA_DRUMLOOPS_H

#include <stdint.h>

#include <enaga/dsp.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- KICK ---- */

/* The body: the FM envelope's decay through the `hold` samples whose phase is pinned (where the
 * shaper reads 0, so the caller has cleared them), then the phase accumulator and Plaits'
 * distorted sine into out[hold..n). *phase and *fm_env carry on from the last block. */
void strata_kick_body(float *out, int hold, int n, float f0_norm, float fm_amount,
                      float fm_decay, float dirtiness, float *phase, float *fm_env);

/* The body with KNK, the knock (kick.cpp): a second, much faster pitch envelope on top of the
 * FM one, the increment f0 * (1 + 3.5 * fm_amount * fm_env + knock_amount * knock_env), still
 * capped at 0.5. A loop of its own so that a kick with KNK at 0 runs strata_kick_body exactly as
 * before, bit for bit and cycle for cycle. *knock_env carries on from the last block. */
void strata_kick_body_knock(float *out, int hold, int n, float f0_norm, float fm_amount,
                            float fm_decay, float knock_amount, float knock_decay,
                            float dirtiness, float *phase, float *fm_env, float *knock_env);

/* TCK, the tick: src (high-passed noise) times an exponential envelope, added into out.
 * *env carries on from the last block. */
void strata_kick_tick(float *out, const float *src, int n, float gain, float decay, float *env);

/* TAIL's rumble (kick.cpp): low-passed noise (two one-poles, `lp_coef`) plus a sine at the
 * kick's own note (phase increment `inc`), shaped by a swell -- a slow envelope less a fast one,
 * so it rises after the hit and dies away like a reverb's low end -- added into out. *slow and
 * *fast fall by their coefficients a sample; *lp1 *lp2 *phase carry on. */
void strata_kick_rumble(float *out, const float *noise, int n, float lp_coef, float *lp1,
                        float *lp2, float *slow, float *fast, float slow_decay, float fast_decay,
                        float *phase, float inc, float gain);

/* KICK's TAPS (kick.hpp): ghost hits at a tempo division after each hit, a sine at the kick's
 * note under a short envelope, each one `feedback` times the one before. `count` is the frames
 * to the next ghost, `period` the division in frames; at a ghost the envelope jumps to `level`,
 * the sine starts again from zero and `level` falls by `feedback`. `env` decays by `decay` a sample. Branch-free. */
void strata_kick_taps(float *out, int n, float *phase, float inc, float *env, float decay,
                      float *level, float feedback, int *count, int period, float gain);

/* The amplitude envelope with HLD (kick.cpp): *level held for *hold samples, then multiplied by
 * `decay` a sample. Writes out[0..n). */
void strata_kick_hold_env(float *out, int n, float *level, int *hold, float decay);

/* The click: a gate high for the first `gate` samples, slewed 0.5 rising / 0.1 falling, less its
 * one-pole high-pass. *slew and *high_pass carry on from the last block. */
void strata_kick_click(float *out, int n, int gate, float *slew, float *high_pass);

/* ---- SNARE ---- */

/* The tuned pair: two phase accumulators through the rational soft sine, with the reference's
 * -0.1 offset and its 0.60 / 0.25 weights. *phase_a and *phase_b carry on from the last block.
 *
 * The snap: a struck head starts sharp and settles, which is most of what makes a synthesised
 * snare read as hit rather than switched on. Both increments are multiplied by 1 + *snap, and
 * *snap is multiplied by `snap_decay` a sample (and dropped to 0 once it is inaudible, so it
 * never idles in the denormals). The caller sets *snap at the hit. */
void strata_snare_pair(float *out, int n, float dp_a, float dp_b, float *phase_a, float *phase_b,
                       float *snap, float snap_decay);

/* ---- HAT ---- */

#define STRATA_HAT_OSCILLATORS 6

/* The metallic source: six band-limited squares off 32-bit accumulators, mixed as
 * 0.33 * (how many are high) - 1, crossfaded towards clocked sample-and-hold noise by
 * `noisiness`. Each square is the per-sample difference of a triangle folded out of its phase,
 * times scale[j] = -0.165 / step[j] (the caller's, at control rate, so the loop does not
 * divide): the naive square everywhere but across an edge, where it is the edge averaged over
 * the sample. Six naive squares between 2 and 9 kHz folded back at -6.7 dB against the signal
 * in the 8-16 kHz band; these fold at about -18 dB. phase[] (STRATA_HAT_OSCILLATORS of them),
 * *hold_phase, *hold and *rng all carry on from the last block; the RNG advances only on a
 * sample-and-hold clock edge, so the noise stream is unchanged. *rng must be non-zero. */
void strata_hat_squares(float *out, int n, uint32_t *phase, const uint32_t *step,
                        const float *scale, uint32_t sample_hold_step, uint32_t *hold_phase,
                        float *hold, uint32_t *rng, float noisiness);

/* The VCA, in place: the envelope times the trigger level, then asymmetric (x4 positive, x0.1
 * negative) through the soft clip. */
void strata_hat_vca(float *buf, const float *env, int n, float trigger_level);

/* The hat's back half in ONE loop: the band-pass, the VCA (strata_hat_vca) and the high-pass, as
 *
 *     strata_svf_inplace(band, band_c, ENAGA_SVF_BAND, buf, n)
 *     strata_hat_vca(buf, env, n, trigger_level)
 *     strata_svf_inplace(high, high_c, ENAGA_SVF_HIGH, buf, n)
 *
 * ran it as three passes. Each filter's state is a recurrence of about 21 cycles a sample on
 * cl6x, and two of them in one loop overlap. Same steps, same order: bit-exact (test_drums.cpp). */
void strata_hat_back(float *buf, const float *env, int n, enaga_svf *band,
                     const enaga_svf_coefficients *band_c, enaga_svf *high,
                     const enaga_svf_coefficients *high_c, float trigger_level);

/* HAT's AIR (hat.cpp): strata_hat_squares with the squares and the clocked noise left apart, in
 * two buffers -- the same oscillators, the same noise stream. */
void strata_hat_squares_apart(float *squares, float *noise, int n, uint32_t *phase,
                              const uint32_t *step, const float *scale, uint32_t sample_hold_step,
                              uint32_t *hold_phase, float *hold, uint32_t *rng);

/* strata_hat_back with the noise split around the band-pass: `before` of it crossfaded into the
 * squares ahead of the band-pass, as strata_hat_squares does, and `after` of the noise times
 * `noise_level` crossfaded in behind it (Plaits' hi_hat.h order, whose level is 0.5), so that
 * share is not tuned by the band. Then the VCA and the high-pass. `squares` becomes the output. */
void strata_hat_back_air(float *squares, const float *noise, const float *env, int n,
                         enaga_svf *band, const enaga_svf_coefficients *band_c, enaga_svf *high,
                         const enaga_svf_coefficients *high_c, float trigger_level, float before,
                         float after, float noise_level);

/* ---- PERC ---- */

/* PERC's FM pair (perc.cpp): one bend for both operators from the pitch sweep, both phases
 * wrapped, out[i] = sin(carrier + index * sin(modulator)), the sweep and the index decaying
 * geometrically. Was perc.cpp's fm_block, a C++ loop GCC compiled for the device: 8% of the
 * guest's samples on scenario_stack, the largest single function (cl6x profile, 2026-11-30).
 * Moved unchanged, so bit-exact (test_drumloops.cpp). The four states carry on by pointer;
 * dp_cap is the cap on a phase increment a sample (PERC's kMaxDt). */
void strata_perc_fm(float *out, int n, float *carrier_phase, float *mod_phase, float *index,
                    float *sweep, float dt_carrier, float dt_mod, float sweep_amount,
                    float sweep_decay, float index_decay, float dp_cap);

/* ---- shared ---- */

/* Steps the xorshift generator *state n times without using the numbers: what enaga_noise_add
 * would leave in *state after n samples. */
void strata_rng_skip(uint32_t *state, int n);


/* out += gain * in, gain walking by step each sample: the ramp a stolen voice fades out with.
 * All three machines' steal path, which is why it lives here once. */
void strata_mix_ramp(float *out, const float *in, int n, float gain, float step);

#ifdef __cplusplus
}
#endif

#endif
