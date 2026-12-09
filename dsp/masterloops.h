/* The master bus's per-sample loops, as plain C for TI's cl6x (masterloops.ti.c).
 *
 * These four are the fixed per-block tax: they run whether one track sounds or eight (the
 * detector and the interleave on every block, the ramp whenever the glue compressor or the
 * output level is not at unity, the limiter whenever the block can reach the threshold), which
 * is why they are worth cl6x even though each is only a few flops a sample. Everything else on
 * the master -- the DJ filter's two cascades, the delay and the reverb -- is already an Enaga
 * block function and so already goes through cl6x in Enaga's own library.
 *
 * Each function is the body of what was a loop in buses.cpp, moved with its arithmetic
 * untouched: the ramp still steps before the first sample, and the limiter is still unity below
 * the threshold, so a quiet master stays bit-exact. Nothing branches or divides. */
#ifndef STRATA_MASTERLOOPS_H
#define STRATA_MASTERLOOPS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The block's peak across both channels: the glue compressor's detector and the limiter's skip
 * test, which is why it is one pass and not two. */
float strata_master_peak(const float *left, const float *right, int n);

/* The sum of both channels' squares over the block: CMP's detector (buses.cpp). */
float strata_master_power(const float *left, const float *right, int n);

/* The compressor's gain and the output level as one ramped pass. `gain` steps by `step` BEFORE
 * each sample, as buses.cpp's loop did, so a block whose gain has not moved is still exact. */
void strata_master_ramp(float *left, float *right, int n, float gain, float step);

/* The soft limiter: unity below `threshold`, the excess above it through enaga_soft_clip scaled
 * by `headroom` (with `inv_headroom` = 1 / headroom from the caller, so nothing divides), sign
 * put back. The ceiling is +-1 whatever comes in. */
void strata_master_limit(float *left, float *right, int n, float threshold, float headroom,
                         float inv_headroom);

/* The master kill EQ (buses.hpp): two Linkwitz-Riley crossovers per channel, at `low_split` and
 * `high_split`, splitting each sample into LOW, MID and HIGH, LOW passed through the upper
 * crossover's all-pass so the three sum flat. Then
 *
 *     eq  = gain_low * LOW + gain_mid * MID + gain_high * HIGH
 *     out = in + wet * (eq - in)
 *
 * The three gains and `wet` step by their `*_step` BEFORE each sample, as strata_master_ramp
 * does, so a block is a linear ramp from the last block's values to this one's. `state_l` and
 * `state_r` are STRATA_KILL_EQ_STATES floats each, zeroed for a stage starting from bypass.
 * Branch-free and division-free; 7 SVF steps a channel a sample. */
#define STRATA_KILL_EQ_STATES 14
void strata_kill_eq(float *left, float *right, int n, float *state_l, float *state_r,
                    const float *low_split, const float *high_split, const float *gains,
                    const float *gain_steps, float wet, float wet_step);

/* The planes into audio()'s interleaved L R L R buffer, and silence in any frames past n. */
void strata_interleave(float *out, const float *left, const float *right, int n, int frames);

/* USB's Out 1-8 (Engine::send_usb): a track's stem planes into its bus (bus += stem, as
 * enaga_add) and, in the same pass, into `frames` as interleaved L R L R for enaga::usb::send. */
void strata_stem_join(float *bus_l, float *bus_r, const float *stem_l, const float *stem_r,
                      float *frames, int n);

/* STEMS (app/storage.hpp, "stems"): one track's planes into the 16-channel file's frames as
 * 16-bit PCM, little-endian as both the C674x and the host store an int16: out[i * stride] is
 * left[i], out[i * stride + 1] right[i]. Rounded to nearest (ties to even), clamped to
 * +-1 full scale (32768 a unit, as Enaga's wav::Writer), NaN as 0. Branch-free. Done here rather
 * than through Writer::write, whose per-sample conversion costs several times more on 16
 * channels a block. */
void strata_stem_pack16(int16_t *out, const float *left, const float *right, int stride, int n);

/* dst[i] += src[i] * (1 - depth * duck[i]): a return ducked by the sidechain curve (0 open,
 * 1 fully down), as the reverb's RDK uses it (dsp/buses.cpp). */
void strata_duck_mix(float *dst, const float *src, const float *duck, float depth, int n);

/* CLP, the master's soft clipper (buses.hpp), first-order antiderivative anti-aliased (ADAA):
 * u = drive * x through enaga_soft_clip's curve, f(u) = u - (4/27) u^3 up to |u| = 1.5 and +-1
 * beyond (unity slope at 0, flat at the ceiling). The ceiling is full scale whatever the drive:
 * CLP drives the mix into the curve, and PSH before it is set lower for the same loudness (LOUD,
 * core/loud.cpp). ADAA replaces f(u[n]) with (F(u[n]) - F(u[n-1])) / (u[n] - u[n-1]), F the
 * antiderivative, which takes most of the clipper's aliasing away for half a sample of delay;
 * where u barely moves it falls back to f of the midpoint. `prev` holds the last input of each
 * channel (2 floats). Branch-free; the division is enaga_reciprocal's estimate. */
void strata_master_clip(float *left, float *right, int n, float drive, float *prev);

/* Mono below a frequency (MNO): the side, (L - R) / 2, through two 12 dB SVF high-passes
 * (`c` is an enaga_svf_coefficients as a1 a2 a3 k), then L = mid + side and R = mid - side.
 * L + R is untouched; the side keeps what is above the corner and loses what is below it at
 * 24 dB an octave. `state` is the two stages' state (4 floats). */
void strata_master_mono_low(float *left, float *right, int n, const float *c, float *state);

/* The reverb return's rumble stage (buses.hpp, RDR): mono = makeup * soft_clip(drive *
 * (left + right) / 2). The low-pass after it is a filterloops cascade. */
void strata_return_drive(const float *left, const float *right, float *mono, int n, float drive,
                         float makeup);

/* OTT on the drum bus, its low band: low = a 12 dB SVF low-pass (`c` as a1 a2 a3 k, `state` 2
 * floats) of the middle, (left + right) / 2, written to `low`; the return is the band's energy
 * (sum of squares) over the block, the detector. */
float strata_low_band(const float *left, const float *right, float *low, int n, const float *c,
                      float *state);

/* And the lift: left += (gain - 1) * low, right the same, `gain` stepping by `step` BEFORE each
 * sample, as strata_master_ramp does. */
void strata_low_lift(float *left, float *right, const float *low, int n, float gain, float step);

#ifdef __cplusplus
}
#endif

#endif
