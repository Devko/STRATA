/* The insert chain's hand-written per-sample loops, as plain C for TI's cl6x (chainloops.ti.c).
 *
 * chain.cpp's own cost comment names exactly these three -- drive, lo-fi and the duck -- as the
 * loops CLAUDE.md's *.ti.c rule bites on: everything else in the chain is already an Enaga block
 * function (Svf::process, Svf::cascade, enaga_ramp_stereo_add, enaga_mix), which cl6x builds as
 * part of Enaga's own DSP library. Eight chains run every block, so these are eight passes each.
 *
 * Each function is the body of what was a loop in chain.cpp, moved with its arithmetic
 * untouched, through the same inline enaga math. State that carries between blocks (the lo-fi
 * sample-and-hold) arrives by pointer. Nothing branches, nothing divides, nothing allocates. */
#ifndef STRATA_CHAINLOOPS_H
#define STRATA_CHAINLOOPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Drive, in place: an asymmetric soft clip, `negative` driving the negative half less than
 * `positive` drives the positive one, which is where the even harmonics come from -- and then a
 * DC blocker, because an asymmetric clip also shifts the wave off zero: by up to 7% of full
 * scale at middle settings on a sustained note. `dc` is the blocker's state (last input, last
 * output) and `pole` its coefficient (chain.cpp, kDcPole). */
void strata_chain_drive(float *mono, int n, float positive, float negative, float pole, float *dc);

/* The insert chain's DRV and SAT, in place: the soft clip biased off zero, as a tube's grid is,
 * out = scale (soft_clip(gain x + bias) - offset), offset = soft_clip(bias), then the same DC
 * blocker and clamp. A quiet signal sits on the curve's straight middle and comes out nearly
 * clean; a loud one reaches its bent shoulder on one side first, so the even harmonics grow with
 * the level (-37 dB H2 at -25 dB in, -20 dB at -6 dB) instead of the fixed -22 dB at any level
 * that a different gain on each half gave (the engine review of 2026-12-09). The positive side
 * tops out at scale (1 - offset), the negative at -1. chain.cpp works out gain, scale and offset
 * at control rate. */
void strata_chain_drive_bias(float *mono, int n, float gain, float bias, float scale,
                             float offset, float pole, float *dc);

/* The DC blocker alone, in place: strata_chain_drive's, y = x - x' + pole y', with no clip in
 * front of it and no clamp after. A synth track with SAT at 0 runs it (chain.cpp, dc_block_). */
void strata_chain_dc_block(float *mono, int n, float pole, float *dc);

/* Lo-fi, in place: the sample-and-hold whose clock is a 32-bit phase wrap, then the bit crush,
 * in one pass. `levels` is the number of quantisation steps and `step` its reciprocal (both
 * control rate, so the loop does not divide); `ceiling` bounds the held sample before it goes
 * through an int. *phase and *hold carry on from the last block. */
void strata_chain_lofi(float *mono, int n, uint32_t increment, float levels, float step,
                       float ceiling, uint32_t *phase, float *hold);

/* The sidechain duck, in place: the mixer's one curve for the whole block, at this track's
 * depth. One multiply-add a sample, which is the point of the mixer rendering the envelope once
 * for all eight tracks. */
void strata_chain_duck(float *mono, const float *duck, int n, float depth);

/* A choke group's fade (Engine::choke_group), in place over a track's block from where the
 * choke lands: `gain` steps down by `step` BEFORE each sample and stops at 0, so the voices it
 * cut go quiet over 1 / step frames instead of clicking. Returns the gain the next block starts
 * from; 0 means the fade is over. Runs only while a choke is fading. */
float strata_choke_fade(float *mono, int n, float gain, float step);

/* A stereo track's pan and level (WID, core/width.hpp): enaga_ramp_stereo_add for a PAIR in --
 * `left` into `out_l` at the left gain, `right` into `out_r` at the right -- the gains ramping by
 * their steps before each sample, as Enaga's does. *gain_l and *gain_r carry on. */
void strata_ramp_pair_add(const float *left, const float *right, float *out_l, float *out_r, int n,
                          float *gain_l, float *gain_r, float step_l, float step_r);

/* A mono track's pan and level with WIDTH (InsertChain::process): `mono` x and `side` s, the
 * delayed highs, into out_l += gain_l (x + w s) and out_r += gain_r (x - w s). All three gains
 * ramp by their steps before each sample; *gain_l, *gain_r and *width carry on. At the middle
 * L + R is exactly the track without the side. */
void strata_ramp_width_add(const float *mono, const float *side, float *out_l, float *out_r, int n,
                           float *gain_l, float *gain_r, float *width, float step_l, float step_r,
                           float step_w);

/* SLAP's time, a frame at a time: `current` glides towards `target` by `rate` of the gap each
 * frame (a one-pole, so a change bends like tape), and each frame's delay goes into `delay` for
 * DelayLine::read_linear. *current carries on. */
void strata_slap_glide(float *delay, int n, float *current, float target, float rate);

/* SLAP's line is never cleared (InsertChain::forget_slap): a tap reaching back past the `fresh`
 * frames written since the line was let go reads silence, as a cleared line would. `delays` is
 * each frame's delay when gliding (strata_slap_glide), or null with `delay` the whole delay of
 * every frame (DelayLine::read). The newest frame written is 0 back. */
void strata_slap_fresh(float *taps, const float *delays, int delay, int fresh, int n);

/* SLAP's mix, in place: `mono` += gain * echo, and `taps` becomes what the line takes next,
 * mono (as it was) + feedback * echo. The gain ramps by `step` before each frame. */
void strata_slap_mix(float *mono, float *taps, int n, float feedback, float *gain, float step);

/* The pair's middle, in place into `left`: (left + right) / 2. What a stereo track sends and
 * what a bounce of it records: for a voice in the middle, exactly the mono track's block. */
void strata_pair_mid(float *left, const float *right, int n);

/* The sidechain duck's curve (Duck::render), a value a frame into `out`: a linear attack to 1, a
 * hold of `hold` frames, a linear release to 0. `*stage` is 0 idle, 1 attack, 2 hold, 3 release,
 * `*held` the hold's frames left and `*amount` the level, all carried from block to block. A
 * retrigger at frame `at` (-1: none) starts the attack and the hold again. Branch-free: each
 * frame works out every stage's next value and selects one, so cl6x pipelines the loop. */
void strata_duck_curve(float *out, int n, int at, float attack_step, float release_step, int hold,
                       int *stage, int *held, float *amount);

#ifdef __cplusplus
}
#endif

#endif
