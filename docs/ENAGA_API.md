# Enaga API cheat sheet

**Every signature here was read out of the headers at the pinned commit `1b41111` and compiled,
and re-checked against release `v0.2.0` (`3da7f89`), release `v0.3.0` (`4878b7c`), release
`v0.4.0` (`7487bbf`), release `v0.5.0` (`5adbf62`), release `v0.6.0` (`0caeebc`) and release `v1.0.0` (`9170a1e`), the current pin.** Up to v0.5.0, nothing STRATA uses changed: `midi.hpp` gained comments, `abi.h` an optional
package icon flag (v0.2.0), `ENAGA_INPUT_USB` and a `battery` entry appended to `enaga_host_t`
(v0.3.0, `enaga::system::battery()`), and `<enaga/string.h>` is new. `<enaga/ui.hpp>` (much larger
in v0.3.0) and `<enaga/bytes.hpp>` are not used by STRATA. `ENAGA_ABI_VERSION` is still 0, but the
host table grew: an app built at v0.3.0 needs v0.3.0 firmware on the unit. v0.4.0 changes no
signature here and leaves `enaga_host_t` as it was (comments only; `ENAGA_ABI_VERSION` still 0).
It adds headers STRATA does not use (`<cmath>`/`<math.h>`, `enaga::dsp::sqrt`/`sin`/`tanh` and
more, `DcBlocker`, `dynamics.hpp`, `sample.hpp`, `voices.hpp`, `sequencer.hpp`, `music.hpp`,
`queue.hpp`, `wav::Writer`, `testing.hpp`). Behaviour that moved: `Settings::save()` returns
`load()`'s error after a load that failed, instead of overwriting the file; `midi_send` refuses
data that does not start with a status byte; `Envelope::render` fills a held sustain without
stepping (same values, faster). v0.5.0 changes no signature here either: `enaga_host_t` gains
`usb_send` and `usb_outputs` at its end (`enaga::usb::send()`/`outputs()`, `ENAGA_USB_OUTPUTS`),
`ENAGA_ABI_VERSION` is still 0, and from v0.5.0 the table only grows at its end. An app built at
v0.5.0 refuses older firmware (its runtime checks the table's size); apps built at v0.4.0 run on
v0.5.0. `update(ms)` gets the time at the call, not at the start of the main-loop pass. 8- and
16-bit atomic read-modify-write links from v0.5.0. **v0.6.0 raises `ENAGA_ABI_VERSION` to 1**: apps
built at v0.5.0 do not start on it (`APP ABI MISMATCH`), and a v0.6.0 build needs v0.6.0 firmware.
What moved for STRATA: the knob-push key codes are renumbered to match the turn order (below);
`enaga_envelope_shape` gains a last field `hold` and `enaga_envelope` a last field `held`, and
`enaga_sample` a last `data16`, so brace initialisers need them; with sustain 0 an envelope ends
(level 0, `idle`) once its decay settles; `Envelope::render` computes a stage eight steps at a
time, within about 1e-5 of `step` (so `render` and `step` are no longer bit-identical); limits went
to 16 files, 16 streams and 64 settings keys. STRATA uses `audio_load_average()` (the top line) and
`audio_overruns()` (the CPU guard, BENCH's OVER column and SETUP's CLICKS). New and not yet used
by STRATA: `audio_load_max()`, the envelope's hold stage,
`EnvelopeShape::from_tau`, `SvfCoefficients::from_q`, `Wave::square`, int16 samples. **v1.0.0 is
Enaga's first stable release** and keeps `ENAGA_ABI_VERSION` at 1: apps built at v0.6.0 run on 1.0
firmware, but a v1.0.0 build refuses 0.6.0 firmware (the host table grew at its end: `input_gain`,
`file_rename`, `text_scaled`, `frame_rate`, `copy_start`, `copy_done`). From 1.0 nothing in
`include/enaga/` is removed, renamed or changed in meaning within 1.x (api.md, "Compatibility").
What moved for STRATA: the effect and dynamics classes' C state is private, so C loops on Enaga's
state go through `state()` (below), and those structs' fields are not part of the interface.
`docs/migrating-to-1.0.md` in the submodule lists the rest; none of it touches STRATA. New and not
yet used by STRATA: `files::rename`, `enaga::copy`, `event_ms()`, `system::input_gain`,
`system::frame_rate`, `wav::StreamPlayer`, the new effects, `Fft`. The pin still has to match the
unit's firmware.
Nothing is from memory. If something you need is missing, read the header — do not guess a name,
because the plausible guesses are mostly wrong (`Oscillator::set`, `SvfCoefficients::set`,
`Envelope::gate`, `--version` on cl6x: all invented, all wrong).

Headers live in `third_party/enaga/include/enaga/`. `docs/api.md` in that submodule is the full
reference; this file is only what STRATA uses.

## Two conventions that run through the whole library

**1. Settings structs are built by a static `make(...)`, at control rate, once per change.**
There are no setters.

```cpp
const SvfCoefficients c  = SvfCoefficients::make(cutoff_hz, resonance, sample_rate);
const EnvelopeShape   s  = EnvelopeShape::make(attack_s, decay_s, sustain, release_s, step_rate);
const BiquadCoefficients b = BiquadCoefficients::make(type, frequency, q, sample_rate, gain_db);
```

**2. Oscillators take `dt` *and* `inv_dt`, because nothing in a hot loop may divide.**
The caller computes both at control rate:

```cpp
const float dt     = frequency / sample_rate;   // cycles per sample, in (0, 0.5)
const float inv_dt = sample_rate / frequency;   // its reciprocal
```

**Prefer the block functions to the per-sample ones** (`Svf::process` over `Svf::step`,
`Envelope::render` over `Envelope::step`). The headers say so, and they are what cl6x optimises.

## App (`<enaga/app.hpp>`)

Subclass `enaga::App`, override what you need, register with `ENAGA_APP(Type)` at file scope
outside any namespace. Defaults do nothing. Destructors never run — save in `stop()`.

```cpp
bool init();                                   // false shows "APP INIT FAILED"
void update(uint32_t ms);                      // main context, >= 750x a second
void draw(Canvas &canvas);                     // main context, every 50 ms (20 fps)
void stop();                                   // 3 s budget, including saves
void on_key(int key, bool down);
void on_encoder(int encoder, int delta);
void on_pad(int pad, unsigned pressure);       // every raw reading, 0-16383
void on_pad_press(int pad, int velocity);      // velocity 1-127
void on_pad_release(int pad);
void on_pad_pressure(int pad, int pressure);   // 0-127 while held, Enaga's own curve
void on_midi(const MidiMessage &message);      // MAIN context, no timestamp
void on_transport(int what, uint32_t position);// MAIN context
void on_midi_sysex(int port, const uint8_t *data, uint32_t bytes, bool start, bool end);
void on_card(bool usable);                     // false: open files are dead, close them
void audio(const float *in, float *out, uint32_t frames);   // INTERLEAVED stereo L R L R
```

`audio()` must write the whole `out` buffer: `2 * frames` floats.

Helpers:

```cpp
enaga::log(const char *text);
uint32_t enaga::ms();
uint32_t enaga::audio_load();        // PER MILLE of the block budget, so 1000 = the whole block
uint32_t enaga::audio_load_peak();
uint32_t enaga::audio_load_average();   // per mille, smoothed over about 0.34 s (256 blocks)
uint32_t enaga::audio_overruns();       // blocks since the app started that overran: each a click
```

## Background job (`<enaga/app.hpp>`, namespace `enaga::worker`, v0.6.0)

```cpp
bool worker::start(void *user, void (*job)(void *user));  // main context, NOT from the job;
                                                          // false while a job still runs
bool worker::yield();     // from the job: true to carry on, false once the app is stopping
                          // (return within 0.5 s); elsewhere true at once
bool worker::running();   // from start() until the job returns; any context
```

One job at a time, on its own 256 KiB stack, run where Enaga's main loop would sleep, in slices of
about 1 ms: never during `update()`, `draw()` or an event, so no locks against them. `yield()`
returns at once inside the slice and otherwise lets the main loop (input, update, draw, the card)
run first. Yield at least every few milliseconds: a job that does not for 1 s stops the app (`APP
NOT RESPONDING`). Paused while the Enaga menu is open. Files work from the job; a `files::load`
callback still runs in the main context, so the job waits for it by yielding. Enaga starts no
slice while file work is queued, so a job waiting for a callback spins at most the rest of the
slice it queued the work in. Enaga's own
PC host runs a job to its end inside `start()`; STRATA's `tests/fakehost.cpp` runs it on a
thread handed control by hand, a yield at a time (`worker_slice`, `worker_wind_up`).
STRATA's use: `app/storage.hpp`, "The background job".

## LEDs (main context only; ignored from `audio()`)

Levels are 0-10.

```cpp
enaga::pad_led(int pad, unsigned red, unsigned green, unsigned blue);   // pad 0-14
enaga::step_led(int step, unsigned red, unsigned green);                // STEP 1-16
enaga::button_led(int key, unsigned red, unsigned green);               // a key with an LED
enaga::vol_led(int channel, unsigned level);                            // 0 = VOL L, 1 = VOL R
enaga::value_led(unsigned red, unsigned green, unsigned blue);          // the VALUE ring
enaga::mic_led(unsigned level);
```

## Screen (`enaga::Canvas`, 128 x 128, 16 greys 0-15)

```cpp
canvas.clear(uint8_t grey = 0);
canvas.pixel(int x, int y, uint8_t grey);
canvas.rect(int x, int y, int w, int h, uint8_t grey);
canvas.text(int x, int y, const char *s, uint8_t grey = 15);   // 5 x 7 font
canvas.data();                                                 // uint8_t[128*128], row-major
```

The built-in font has **upper case, digits and a few symbols only**. There is no `printf` and no
libm: build strings by hand (see `app/app.cpp` for the digit helpers).

## Clock (`<enaga/clock.hpp>`) — Enaga owns this, STRATA does not

```cpp
namespace enaga::clock {
constexpr uint32_t ppqn = ENAGA_CLOCK_PPQN;        // 96
constexpr uint32_t sixteenth = ppqn / 4;           // 24 ticks

// Main context. ALL return false under an external clock source.
bool start();  bool stop();  bool continue_();
bool locate(uint32_t ticks);
bool set_tempo(float bpm);                         // 20-300

// Either context.
State state();                                     // .running .source .tempo .position .fraction
float tempo();  uint32_t position();  int source();  bool running();

// AUDIO context only: the ticks in this block, each with the frame it falls on.
uint32_t ticks(Tick *out, uint32_t max);           // Tick: .tick, .frame
}
```

Sources: `ENAGA_CLOCK_INTERNAL`, `_MIDI`, `_SYNC`. Transport events arriving at `on_transport`:
`ENAGA_TRANSPORT_START`, `_STOP`, `_CONTINUE`, `_LOCATE`.

**The source is the user's CLOCK SRC setting.** Under MIDI or SYNC, `start`/`stop`/`set_tempo`
do nothing and return `false`; follow `on_transport` instead and show `EXT` rather than a tempo
STRATA pretends to own.

## MIDI (`<enaga/midi.hpp>`, namespace `enaga::midi`)

Read from the header at v0.2.0, re-checked at v0.3.0, and compiled (app/engine.cpp, app/app.hpp, tests/test_midi.cpp).

```cpp
int channel();                                     // the user's MIDI CH, 0-15
bool send(const uint8_t *data, uint32_t bytes, uint32_t ports = 0);   // whole messages
bool note_on(int ch, int note, int velocity);      // ch 0-15; data masked to 7 bits
bool note_off(int ch, int note, int velocity = 0);
bool control_change(int ch, int controller, int value);
bool program_change(int ch, int program);
// also poly_pressure, channel_pressure, pitch_bend, song_position, song_select,
// realtime/clock/start/continue_/stop, sysex
```

**Main OR audio context**, never blocks. All or nothing: `false` when the 2 KiB queue lacks room,
and then nothing was queued -- a message is never cut. STRATA sends from `audio()` through
`send` with bytes built by `core/midiout.hpp`'s `midi_message` (core/ cannot include Enaga), so
`note_on` and friends are not called directly. `ports` 0 is the user's MIDI OUT routing.

Incoming: `on_midi(const MidiMessage &)` in the MAIN context, every message but SysEx, running
status expanded, **a note-on at velocity 0 arrives as a note-off** (0x8n), active sensing is
Enaga's (it sends CC 123 on every channel when it stops). `MidiMessage`: `.type()` (`note_on`,
`note_off`, `control_change`, `program_change`, ...), `.channel()` 0-15, `.note()`, `.velocity()`,
`.controller()`, `.value()`, `.program()`, `.port` (`ENAGA_MIDI_DIN` or `_USB`).

v0.2.0 coupled DIN and USB out (a computer on USB that stopped reading made every send fail, DIN
included). Fixed in v0.3.0 (`192f03f`): a USB host that has stopped reading is skipped.

## DSP (`<enaga/dsp.hpp>`, namespace `enaga::dsp`)

Needs `runtime/dsp/*.c` linked in; `host/Makefile` already does this, and
`tests/test_enaga_dsp_links.cpp` proves it.

### Oscillator

```cpp
enum class Wave : uint8_t { saw, pulse, triangle, sine };   // saw and pulse are PolyBLEP

void reset(float phase = 0.0f);
float phase() const;
void render_add(float *out, int n, Wave w, float dt, float inv_dt, float level, float width = 0.5f);
void advance(int n, float dt);                              // silent, for a sync master
void sync_add(float *out, int n, const Oscillator &master, float master_dt, float master_inv_dt,
              float &carry, Wave w, float dt, float inv_dt, float level, float width = 0.5f);
void table_add(float *out, int n, const float *table, int bits, float dt, float level);
void morph_add(float *out, int n, const float *a, const float *b, int bits, float morph,
               float dt, float level);
```

`render_add` **adds**, so clear the buffer first (`enaga_clear`) or accumulate deliberately.

### Filters

```cpp
SvfCoefficients::make(cutoff, resonance, sample_rate);     // resonance 0..1
SvfCoefficients::from_g(g, k);
class Svf {
    void reset();
    Out step(float x, const SvfCoefficients &c);           // Out { low, band, high }
    void process(const float *in, float *out, int n, const SvfCoefficients &c,
                 Output output = low_pass);                // low_pass, band_pass, high_pass
    static void cascade(Svf &a, const SvfCoefficients &ca, Svf &b, const SvfCoefficients &cb,
                        const float *in, float *out, int n, Output output = low_pass);
};
```

`cascade` is two poles in series for about the price of one — this is how to get 24 dB.

```cpp
BiquadCoefficients::make(Type, frequency, q, sample_rate, gain_db = 0.0f);
class Biquad { void process(const float *in, float *out, int n, const BiquadCoefficients &c); };
class OnePole { static float coefficient(float cutoff, float sample_rate); };
class Fir { void init(const float *taps, int length); };
```

### Envelope and LFO

```cpp
EnvelopeShape::make(attack_s, decay_s, sustain, release_s, step_rate);

class Envelope {
    void gate_on(bool retrigger_from_zero = false);
    void gate_off();
    void kill();
    Stage stage() const;    // idle, attack, decay, sustain, release
    bool active() const;
    float level() const;
    float step(const EnvelopeShape &s);
    void render(float *out, int n, const EnvelopeShape &s);
};

enum class LfoShape : uint8_t { sine, triangle, saw, square, sample_hold };
class Lfo {
    void reset(float phase = 0.0f);
    float phase() const;
    float step(LfoShape shape, float dt, Random &random);   // dt = rate / step_rate
    float value(LfoShape shape) const;
};
```

`step_rate` is whatever rate you step it at: the sample rate for an amplitude envelope, the
control rate (once per block) for modulation.

### Effects

```cpp
class StereoDelay {
    void init(float max_seconds, float sample_rate);
    void set(float seconds, float feedback, float tone, bool ping_pong);   // feedback 0-0.95
    void process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float wet);
    enaga_stereo_delay *state();   // v1.0.0: for C loops on the same delay (state_ is private)
};
class Reverb {
    void init(float sample_rate);
    void set(float decay_s, float damping);
    void process(const float *in_l, const float *in_r, float *out_l, float *out_r, int n, float mix);
};
class Chorus { void init(float sample_rate); void set(float sweep_hz, float depth); void process(...); };
class DelayLine { void allocate(uint32_t max_samples); };
```

`init`/`allocate` take memory from a pool, so **call them in `App::init()`, never in `audio()`**.
Delay plus reverb measured **16% of the audio budget together** — budget for them.

`strata_classic_delay` (`dsp/sendloops.ti.c`) runs on `StereoDelay::state()`. From v1.0.0
`enaga_stereo_delay`'s fields "are not part of the interface and may change in any release": the
struct is unchanged at v1.0.0, but re-check it at every pin move.

### Math (no libm) and buffers

```cpp
exp2, exp, log2, semitones, sin_turns, cos_turns, tan_pi, reciprocal,
soft_clip, clamp, lerp, floor_int, pi
class Random { ... bipolar() ... };

enaga_clear, enaga_add, enaga_mix, enaga_scale, enaga_multiply, enaga_mix_product,
enaga_soft_clip_buffer, enaga_ramp_stereo_add
```

## Gotchas found in practice

These cost real time to discover while writing the drum machines. They are not in Enaga's docs.

**`Envelope` with `sustain = 0` ends `idle` once its decay settles (from v0.6.0).** Up to v0.5.0
it parked in the `sustain` stage with `active()` true forever. STRATA's voices test the level,
which works on both:

```cpp
const bool finished = envelope.stage() != Envelope::attack && envelope.level() < 1e-4f;
```

**A hold stage exists from v0.6.0** (`EnvelopeShape::make` with `hold_s`), but STRATA's snare
predates it. The 909 snare needs one (40–70 ms before the noise decays). The way it gets one
without a second envelope: build the shape with `sustain = 1.0`, then on the hold's last
frame hand `render()` a shape whose sustain is 0. The sustain stage follows the new sustain value
smoothly, so the envelope starts falling with no `gate_off` and no extra state.

**`EnvelopeShape::make` takes a time-to-1%, not a time constant.** The header says "to within 1%
of their target". Reference designs almost always publish a time constant (tau). The two differ by
`ln(100) = 4.60517`, so a published tau must be multiplied by that before being passed in. Getting
this wrong makes every envelope about 4.6× too short.

**`SvfCoefficients::make` takes resonance 0–1, not Q.** To set an exact Q from a reference, go
through `from_g` instead:

```cpp
const SvfCoefficients c = SvfCoefficients::from_g(tan_pi(cutoff_hz / sample_rate), 1.0f / q);
```

**`Oscillator` cannot do everything.** It cannot hold or pin its phase (the 909 kick needs the
phase pinned at 0.25 for 1.3 ms to make its click), it cannot take a custom waveshaper, and it has
no naive square — `Wave::pulse` is PolyBLEP-corrected. For the 808 hi-hat's six squares that
correction is both unwanted and expensive: six PolyBLEP pulses per voice would have been the single
costliest thing in the app. Six plain 32-bit phase accumulators read at their top bit are what the
reference does and are far cheaper. Writing a bare float accumulator is the right call whenever a
machine needs a shape or a phase behaviour the class does not offer.

**No libm, so some basics need building.** A square root at control rate is
`exp2(0.5f * log2(x))`; an absolute value is a select, not `fabsf`. Enaga's `soft_clip` is a cubic
and stands in acceptably for the rational soft clips that reference designs tend to use.

**An instant attack works but is not documented.** An `EnvelopeShape` whose attack time is under
one step gets coefficient 1.0, so `EnvelopeShape::make(0.0f, ...)` is a genuine zero-length
attack. That is what a sliced one-shot wants — its transient *is* the sound, and any attack ramp
softens it.

**There is no interpolated read anywhere in the library.** No resampler, no fractional delay tap,
no arbitrary-phase table read. `Oscillator::table_add` takes a `dt` over a power-of-two table and
is no use for arbitrary PCM. Anything that plays a sample at a non-unity rate writes its own tap
gather and interpolator — and must do its own bounds work, because an out-of-range read on this
chip does not fault, it silently returns garbage.

**There is no int16-to-float buffer conversion either**, so a sampler's convert sits in its hot
loop. Fold the `1/32768` (and any channel halving) into the output gain so it costs one multiply
per block rather than one per sample.

**`enaga_reciprocal` is an estimate, good to about 2e-7.** Fine for audio, not fine for deciding
how many samples it is safe to read: anything that computes a loop bound from it needs an exact
integer check afterwards. "Never read outside the buffer" is not a 2e-7 kind of rule.

## Files (`<enaga/files.hpp>`) — main context only

```cpp
const char *files::data_folder();                       // "/ENAGA/DATA/STRATA"
int32_t files::read_all(path, void *buffer, uint32_t max);
int32_t files::save(path, const void *data, uint32_t bytes);     // blocking, survives a pulled card
int32_t files::load(path, void *buffer, uint32_t max, done, user);   // background; done() in main
int32_t files::info(path, Info &out);
int32_t files::remove(path);  int32_t files::make_folder(path);
class files::File { ... };     class files::Stream { ... };
```

Writable paths only: `files::data_folder()`, `/SAMPLES`, `/RECORD`. At most **8 open files and
8 streams**. A `Stream` ring must be a power of two, at least `ENAGA_STREAM_RING_MIN`, and
belongs to Enaga until `close`.

## Settings (`<enaga/settings.hpp>`)

`enaga::Settings` — `load()`, `save()`, `get(key, fallback)`, `text(key, fallback)`,
`set(key, value)`, `changed()`. KEY=VALUE text in the data folder. **32 keys maximum.**

## System

```cpp
int enaga::system::device();        // ENAGA_DEVICE_SMPLTREK, _LOFI12XT, _CYDRUMS, _UNKNOWN
void enaga::system::open_menu();
void enaga::system::set_busy(bool);
void enaga::system::speaker(bool);
bool enaga::system::headphones();
int  enaga::system::input(int source, int level = ENAGA_INPUT_NORMAL);
```

## Constants (`<enaga/abi.h>`)

```cpp
ENAGA_SAMPLE_RATE    48000
ENAGA_BLOCK_FRAMES   64          // 1.33 ms; 496,000 CPU cycles
ENAGA_CLOCK_PPQN     96
```

Keys: `ENAGA_KEY_F1`=19, `F2`=26, `F3`=20, `F4`=27, `F5`=22, `F6`=29, `F7`=21, `F8`=28,
`STEP1`=32 (`STEP n = ENAGA_KEY_STEP1 + n - 1`), `OK`=23, `CLR`=30, `UP`=17, `RIGHT`=18,
`LEFT`=24, `DOWN`=25, `OCTAVE_LEFT`=16, `OCTAVE_RIGHT`=31, `SELECT_LEFT`=8, `SELECT_RIGHT`=9,
`PUSH_A`=0, `PUSH_B`=1, `PUSH_C`=2, `PUSH_D`=3, `PUSH_VALUE`=4.

**The knob pushes are numbered like the turns from v0.6.0**: `0-3 = A-D, 4 = VALUE`, as
`on_encoder(int encoder, ...)` numbers them. Up to v0.5.0 `PUSH_B` was 0 and `PUSH_A` 1. STRATA uses
the names only, so nothing changed for it. The firmware swaps the two switch bits to do it, so the
emulator's `--key` (which presses the panel's switch bits) and the scenarios are unchanged: `--key 1`
is knob A's push on every version.

Pads: the lower row is **even** ids 0, 2, 4, 6, 8, 10, 12, 14; the upper row is **odd** ids
1, 3, 5, 7, 9, 11, 13.
