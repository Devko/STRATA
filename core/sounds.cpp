// Factory sounds. core/sounds.hpp says what a preset is, what it writes and what it leaves.
//
// As in core/factory.cpp, every value is made from the knob mappings in dsp/*.cpp and the
// references in docs/SOUND.md; each comment names what the preset is for and the one or two
// knobs that make it that. Levels are balanced against the factory kit (host/render.cpp), so a
// preset loaded into the default beat lands near the part it replaces.
//
// And within a machine (the sound review, 2026-11-27): every preset alone on a phrase that suits
// it, its loudest 400 ms measured (LUFS), and LVL moved to bring it within about 1.5 dB of its
// machine's middle. Flipping through a list had jumped 8-14 dB. A few cannot get there on LVL,
// which is already at the top: VA MONO GROWL, WAVE MONO RESO and the three sparse GRAIN presets
// (STUTTR, CHOPS, GLITCH) stay quieter.
//
// The second review (2026-11-30) measured the lists again, each preset soloed on its track's A01
// phrase (BS.1770 integrated loudness), and found them 4-13 LU from end to end. LVL now brings
// the KICK, SNARE, HAT, VA MONO and VA POLY lists to the track's factory sound: TECHNO, CLAP,
// CLOSED, ROLL and STAB. Left as they were: HEAVY (LVL feeds its drive) and the hats' OPEN (it
// rings, and the factory's open steps lock it); the older kicks are at LVL's top, 3-7 LU under
// TECHNO; VA POLY's held PAD (A05's pad), STRING and SWELL stay at LVL 72 or under.
//
// The pitched drums stay on the factory kit's tuning (KICK TUN 55 is G1, the fifth of C), so a
// preset does not knock a kick out of the key the factory patterns are written in.
#include "sounds.hpp"

namespace strata {

namespace {

// The chain's FLTR page as the factory kit parks it: drive off, the filter OFF but open with a
// little resonance. Most presets use it; the ones that want drive say so.
#define FLAT {0, 127, 20, 0}
// And on the VAs and the WAVE pair, whose slots 4-7 are FDE TON SAT ACC (core/project.hpp, D8):
// the filter decay tied to DEC, as it always was, TON flat, no saturation and no accent sweep.
#define VOICE {0, kToneFlat, 0, 0}
#define NO_ASR {0, 0, 0, 0}
#define NO_OSC {0, 0, 0, 0}

// --- KICK: TUN FMA FMD CLK / DEC TON DRT LVL (dsp/kick.cpp) ---------------
constexpr SoundPreset kKickPresets[] = {
    // The factory kick (2026-11-30): TECHNO, described with its family below. First in the list
    // because a new KICK track takes the list's first sound (machine_defaults_apply).
    // TUN 68 rather than 55 (engine review, 2026-12-09): DRP's fall pulls the tail under TUN's
    // note, so at 55 the tail sat on 41.8 Hz (E1 +26 cents), between the keys; at 68 the body
    // starts at 57.8 Hz and the tail over 250-450 ms lands on 49.1 Hz, G1, the fifth of C. The
    // family (MINIM, WHOUSE, FAT) is retuned the same way; HEAVY, with no DRP, was on G1 already.
    {"TECHNO", {68, 127, 56, 127}, {70, 127, 20, 0}, {72, 100, 60, 95}, {127, 50, 40, 30}, {90, 0, 0, 41}},
    // The 909-ish kick the factory kit had until 2026-11-30: 27 ms pitch drop, 280 ms to -40 dB,
    // a little drive, a wider sweep and the PNCH page's knock and tick (2026-11-29).
    {"909", {55, 90, 56, 72}, {28, 127, 20, 0}, {72, 60, 44, 127}, {110, 50, 40, 0}, NO_OSC},
    // The long one: DEC 118 is a 400 ms time constant, little click and sweep, a clean sine.
    {"808", {55, 30, 40, 20}, FLAT, {118, 40, 10, 127}, NO_ASR, NO_OSC},
    // Deep house: a rounder, slower drop (FMD 70) and a dark top, a little longer than the 909.
    // The PNCH page's knock and tick (KNK 110, KND 50, TCK 40), as the factory 909 has since the
    // review of 2026-11-29: its attack was 15-20 dB short of the library's kicks from 250 Hz up.
    {"DEEP", {55, 55, 70, 40}, {10, 127, 20, 0}, {90, 45, 20, 127}, {110, 50, 40, 0}, NO_OSC},
    // Short and hard: a big fast sweep, full click, a bright top and real drive. Hard techno.
    // PNCH's knock and tick as the 909 (2026-11-29).
    {"PUNCH", {55, 90, 45, 100}, {40, 127, 20, 0}, {56, 80, 60, 127}, {110, 50, 40, 0}, NO_OSC},
    // Industrial: DRT at the top and the drive near it, a long body that distorts into rumble.
    // PNCH's knock and tick as the 909 (2026-11-29).
    {"DIST", {55, 80, 60, 90}, {100, 127, 20, 0}, {84, 100, 127, 67}, {110, 50, 40, 0}, NO_OSC},
    // Dub: soft attack, no click, a dull top. A kick that sits under a chord rather than on it.
    {"SOFT", {55, 40, 50, 10}, FLAT, {70, 20, 0, 127}, NO_ASR, NO_OSC},
    // The rumble layer, for a second KICK track under the main one (the "low rumble" of a layered
    // techno kick): no click, a slow small sweep, a long dirty body driven hard and then the
    // chain's 24 dB low-pass at 290 Hz (CUT 50, MOD 40), so only the low growl is left. Measured
    // against RY Divinity's kick builder rumbles (techno benchmark, 2026-11-28): 125 Hz at -13 dB
    // and 250 Hz at -29 dB under the fundamental, theirs -16 and -36. DRP 60 lets the pitch fall
    // half an octave as it decays, which puts the low end into the 31 Hz band (-8 dB, theirs -8).
    // Duck it from the main kick.
    {"RUMBLE", {55, 40, 70, 0}, {120, 50, 60, 40}, {96, 40, 127, 51}, {0, 0, 0, 60}, NO_OSC},
    // Tight: a fast, clicky modern techno kick that leaves room for the bass between hits.
    // PNCH's knock and tick as the 909 (2026-11-29).
    {"TIGHT", {55, 85, 35, 100}, {20, 127, 20, 0}, {40, 75, 20, 127}, {110, 50, 40, 0}, NO_OSC},
    // Ambient: a slow, deep drop, no click, the longest tail. A boom on the one, not a groove.
    {"BOOM", {55, 35, 100, 0}, FLAT, {127, 10, 0, 127}, NO_ASR, NO_OSC},
    // Hard: a big fast sweep into a fully dirty body, driven hard. Hard and industrial techno.
    // PNCH's knock and tick as the 909 (2026-11-29).
    {"HARD", {55, 110, 30, 120}, {120, 127, 20, 0}, {64, 110, 127, 60}, {110, 50, 40, 0}, NO_OSC},
    // The techno benchmark (2026-11-28) measured the presets above against techno kicks from
    // sample libraries, twice: the first 20 ms (the knock), and the hit tiled four-on-the-floor
    // (how it sits in a loop). The 909 is 11-25 dB short of them in the attack from 250 Hz to
    // 4 kHz. The four below use the full sweep (FMA 127) and click, moderate drive, a long body
    // (DEC 85-105, which is what brings the loop's balance to the references') and the PNCH page
    // (dsp/kick.hpp): KNK's knock for 250 Hz-1 kHz, a little of TCK's tick. Scored against the
    // references (mean dB off, attack + loop, 63 Hz-8 kHz) they land at 6-10 where the older kicks
    // land at 13-27. Long and driven, they are 4-6 dB louder than the older kicks: a modern techno
    // kick is.
    // Modern techno: the sweep over 27 ms (FMD 56). Closest to the references of all. The body is
    // held at full level for ~130 ms (TAIL's HLD 41), then falls faster (DEC 72), and CHK 90 cuts
    // it at the next hit. As first voiced (DEC 95, no hold, no choke) its low end still rang at
    // -20 dB under the next hit, where library kicks are cut. Score against them 9.9 -> 8.4, the
    // 2-8 kHz part of the attack 4 dB closer (2026-11-29). It is the first entry, above.
    // Warehouse: TECHNO as first voiced, with a longer body (DEC 102) and nothing else. Three
    // blind tests against library kicks (Roland, 2026-11-28): TECHNO and this passed as samples;
    // variants with heavier drive or a big pitch fall were caught every time. So the family keeps
    // TECHNO's recipe.
    {"WHOUSE", {66, 127, 56, 127}, {70, 127, 20, 0}, {102, 100, 60, 93}, {127, 50, 40, 30}, {60, 0, 0, 0}},
    // Heavy: matched to the one library kick Roland singled out in the blind tests
    // (2026-11-28: "basically the thing we would need"), a massive layered techno kick that
    // sweeps from about 300 Hz over 50 ms and holds its sub near full level for 300 ms before it
    // is cut at the next beat. A slower sweep (FMD 72), the full knock held long (KND 100: 16 ms),
    // the drive up, a long held body (TAIL's HLD) under TAIL's rumble, and CHK so the next hit
    // cuts it as the sample is cut. 5 dB off RY 004 and 005 (attack and loop), and its low
    // tail between hits within 1-3 dB of theirs. Loud, as they are: turn its fader down rather
    // than LVL, which would take the drive's density with it.
    {"HEAVY", {55, 127, 72, 127}, {90, 127, 20, 0}, {110, 100, 127, 80}, {127, 100, 40, 0}, {100, 100, 80, 90}},
    // Minimal: TECHNO with a shorter body (DEC 75). Leaves room for a rolling bass between hits.
    {"MINIM", {68, 127, 56, 127}, {70, 127, 20, 0}, {75, 100, 60, 121}, {127, 50, 40, 30}, NO_OSC},
    // Fat: TECHNO with TAIL's hold (HLD 90: the body at full level for about 280 ms, as RY
    // Divinity's layered kicks hold their sub) and its rumble (low noise and the note swelling
    // after each hit, into the chain's drive), cut at the next hit by CHK. The hold is the one
    // change to TECHNO's recipe, which three blind tests showed is what passes as a sample.
    {"FAT", {67, 127, 56, 127}, {70, 127, 20, 0}, {95, 100, 60, 74}, {127, 50, 40, 30}, {100, 100, 80, 90}},
};

// --- SNARE: TUN SNP TON CLP / DEC SPR BDY LVL (dsp/snare.cpp) ------------
// The fifth group is the CLAP page (slots 24-26, BRS HUM VBR): the burst count, how uneven the
// gaps are, velocity to brightness. 0 0 0 is the clap as it always was.
constexpr SoundPreset kSnarePresets[] = {
    // The factory clap: three bursts about 10 ms apart (HUM 50 makes them uneven), all noise,
    // tuned down so the noise reaches 1 kHz without a drum body's boom (core/factory.cpp).
    {"CLAP", {40, 127, 36, 64}, FLAT, {54, 28, 0, 111}, {0, 50, 0, 0}, NO_OSC},
    // The 909 snare: 200 Hz (TUN 64), more drum than noise, a bright band, no clap.
    {"909SN", {64, 70, 70, 0}, FLAT, {50, 28, 40, 91}, NO_ASR, NO_OSC},
    // The 808 snare: tuned higher, less snap, a darker band, a short body.
    {"808SN", {80, 50, 56, 0}, FLAT, {40, 28, 20, 108}, NO_ASR, NO_OSC},
    // A big clap: four bursts (CLP 100), a longer tail. TUN 40 (about 150 Hz) is the point: the
    // noise's high-pass sits at ten times TUN, and at the old 200 Hz it cut everything under 2 kHz
    // while the drum body filled 200 Hz. Techno claps (the benchmark, 2026-11-28) peak at 1-2 kHz
    // with 250 Hz 20 dB down; so does this, and TON 36 keeps some of their 4-8 kHz. Scored as the
    // kicks are (core/sounds.cpp, KICK), 8 against the old voicing's 15.
    // TUN 28 (2026-11-29) lets the noise reach a little lower still, as TCLAP's does.
    {"CLAP4", {28, 127, 36, 100}, FLAT, {48, 22, 0, 118}, NO_ASR, NO_OSC},
    // A snare rim: tuned up, almost no noise, very short. A tick for a sparse groove.
    {"RIMSN", {110, 20, 90, 0}, FLAT, {10, 10, 0, 127}, NO_ASR, NO_OSC},
    // Dirty: noisy, darker, driven hard in the chain. Breaks and electro.
    {"DIRTY", {58, 90, 50, 0}, {50, 127, 20, 0}, {64, 28, 50, 57}, NO_ASR, NO_OSC},
    // A short clap: three bursts close together (SPR 15), a short tail. Tight on the 2 and 4.
    // All noise (SNP 127, 2026-11-29): the drum body boomed 20 dB over the library's claps at
    // 125-250 Hz.
    {"SHORT", {64, 127, 30, 64}, FLAT, {30, 15, 20, 127}, NO_ASR, NO_OSC},
    // A tight snare: more drum than noise, short. Busy grooves. Tuned a little lower with more
    // body (BDY 90): its 125-250 Hz were 15-20 dB under the library's snares.
    {"TIGHT", {54, 54, 80, 0}, FLAT, {25, 28, 90, 106}, NO_ASR, NO_OSC},
    // A noise wash: all noise, a bright band, a long tail. Ambient hits and risers' ends. TON 80
    // takes off the 16 kHz fizz that stood 11 dB over the library's crashes.
    {"NOISE", {50, 127, 80, 0}, FLAT, {90, 28, 0, 61}, NO_ASR, NO_OSC},
    // A dark clap: tuned down (so the noise reaches down to 1 kHz), the band low, a little drive.
    // Deep and dub techno. No drum body (BDY 0; it boomed 14 dB over the library's claps at 125
    // Hz), the band a little up, and CLAP's HUM 50 so the bursts are not a machine's even 10 ms.
    {"DARK", {36, 127, 24, 64}, {40, 127, 20, 0}, {50, 28, 0, 91}, {0, 50, 0, 0}, NO_OSC},
    // The techno clap: voiced like CLAP4 (TUN 40, the body nearly gone), short. Scored against
    // the benchmark's claps: 8, where CLAP scores 18. The CLAP page (2026-11-29): four bursts
    // (BRS 70) at uneven gaps (HUM 50), and the band up (TON 40) for the 4-8 kHz the library's
    // claps have (14-18 dB short before).
    {"TCLAP", {40, 127, 40, 64}, FLAT, {48, 22, 10, 106}, {70, 50, 0, 0}, NO_OSC},
    // TCLAP with its band opened (BND 127, the engine review of 2026-12-09): the noise at Q 0.8
    // instead of SNP's 2.5, a wide crack with air over it where TCLAP honks at its band. The
    // level is the same (BND makes its noise up).
    {"CRACK", {40, 127, 40, 64}, FLAT, {48, 22, 10, 106}, {70, 50, 0, 127}, NO_OSC},
    // Hats on the snare's noise (the techno benchmark, 2026-11-28). Modern techno hats are
    // broadband noise rising to 8 kHz with real energy from 1 kHz up; HAT's 808 model is a narrow
    // band over six squares, and its CLOSED scores 33 against them (mean dB off, attack + loop).
    // All noise (SNP 127, no body), TUN 70 puts the noise's high-pass near 3.5 kHz and its band
    // wide open: 5. A closed hat, short, for the offbeat and the 16ths.
    {"CLHAT", {70, 127, 64, 0}, FLAT, {10, 28, 0, 75}, NO_ASR, NO_OSC},
    // And open: tuned a little lower, a 60 ms hold before a longer fall. Under 2 dB from the
    // references' open hats from 500 Hz up, where HAT's OPEN is 5-20 dB thin.
    {"OPHAT", {60, 127, 64, 0}, FLAT, {60, 28, 0, 68}, NO_ASR, NO_OSC},
};

// --- HAT: TUN TON NOI DTN / DEC CHO CHK LVL (dsp/hat.cpp) -----------------
// CHK (slot 10) is never written (sound_preset_writes); the 64 here is only a placeholder. The
// fifth group is the CYM page (slots 24-26, TLV TDC THP): a long high-passed tail with its own decay.
//
// The preset review of 2026-11-29 scored each hat against RY Phantom's and Oblivion's hats, rides,
// shakers and crashes from 500 Hz up. The six squares' narrow band left most presets 15-45 dB thin
// from 500 Hz to 2 kHz, where the library's hats have real energy. The re-voiced ones lower TON
// and raise NOI (the noise fills the band the squares leave), and the long ones hand their ring to
// CYM's tail rather than to DEC. CLOSED and OPEN, the factory kit's hats, moved the same way.
constexpr SoundPreset kHatPresets[] = {
    // The factory closed hat: the band at about 2.8 kHz, noise filling under it, short.
    {"CLOSED", {64, 86, 90, 64}, FLAT, {22, 64, 64, 77}, NO_ASR, NO_OSC},
    // The factory open hat: a little less noise, longer. The demo's track 3 locks these three
    // bytes (DEC NOI LVL) on its open steps (core/factory.cpp, open_hat).
    {"OPEN", {64, 86, 70, 64}, FLAT, {60, 50, 64, 73}, NO_ASR, NO_OSC},
    // Tight: short, a fast choke, for busy 16ths. More noise and the band lower than it was (TON
    // 80, NOI 110): it scored 39 against the library's closed hats, a whistle more than a hat; 17 now.
    {"TIGHT", {70, 80, 110, 64}, FLAT, {16, 40, 64, 71}, NO_ASR, NO_OSC},
    // The 808's squares with a breath of noise, darker, a little longer: the classic metallic tick.
    {"808HH", {64, 80, 30, 64}, FLAT, {30, 60, 64, 87}, NO_ASR, NO_OSC},
    // A shaker: all noise, short, squares nearly in unison, the band down at TON 80 where a
    // shaker's grains are (its 500 Hz-1 kHz were 15-25 dB under the library's shakers).
    {"SHAKE", {64, 80, 127, 40}, FLAT, {26, 30, 64, 69}, NO_ASR, NO_OSC},
    // A ride: lower, clangy (DTN 110), long. Use it open, on the offbeat or on every beat. The
    // band lower and some noise for the stick's wash, and CYM's tail (TLV 80) for the ring.
    {"RIDE", {50, 84, 60, 110}, FLAT, {90, 90, 64, 44}, {80, 60, 40, 0}, NO_OSC},
    // Trash: noisy and metallic, medium length. An industrial open hat.
    // The band lower (TON 69, 2026-11-29), as the other re-voiced hats.
    {"TRASH", {80, 69, 90, 127}, FLAT, {56, 60, 64, 57}, NO_ASR, NO_OSC},
    // Dark: a closed hat with the band down (TON 70), for deep and dub grooves.
    {"DARK", {58, 70, 40, 64}, FLAT, {22, 64, 64, 94}, NO_ASR, NO_OSC},
    // A tick: very short, 16ths that sit under everything. Noise and a lower band (TON 90) so it
    // ticks rather than whistles: 48 against the library's closed hats before, 21 now.
    {"TICK", {74, 90, 100, 64}, FLAT, {10, 30, 64, 71}, NO_ASR, NO_OSC},
    // Sizzle: a long, noisy, bright open hat. The offbeat in a big room. The body shorter (DEC
    // 60, it rang 4x longer than the library's open hats) and the sizzle in CYM's tail.
    {"SIZZLE", {64, 92, 116, 64}, FLAT, {60, 70, 64, 51}, {70, 50, 50, 0}, NO_OSC},
    // A shimmer: metallic squares spread wide (DTN 110), a long ring. A cymbal for ambient
    // sections. The body about a second and the rest of the ring in CYM's tail (TLV 100, TDC 90),
    // the band lower with noise: it had nothing under 2 kHz and rang for four seconds.
    {"SHIMMR", {80, 90, 90, 110}, FLAT, {100, 100, 64, 37}, {100, 90, 30, 0}, NO_OSC},
    // AIR (the engine review of 2026-12-09): the noise joins after the band-pass, so the band is
    // the metal and the noise is untuned air over it rather than a whistle at the band. A closed
    // and an open hat, the band higher (TON 105) and more noise, as the review rendered them;
    // LVL matched to CLOSED and OPEN (measured on the machine, 300 blocks).
    {"AIRY", {64, 105, 110, 64}, FLAT, {22, 64, 64, 86}, NO_ASR, NO_OSC, {127, 0, 0, 0}},
    {"AIROPN", {64, 105, 110, 64}, FLAT, {60, 50, 64, 72}, NO_ASR, NO_OSC, {127, 0, 0, 0}},
};

// --- PERC: TUN RAT IDX IDD / DEC SWP SWT LVL (dsp/perc.cpp) ---------------
// RAT 0-63 picks one of sixteen ratios four knob steps wide (kRatioTable); the values below sit
// in the middle of their step.
constexpr SoundPreset kPercPresets[] = {
    // The factory rimshot: high, short, inharmonic (ratio pi), a softer index than it had.
    {"RIM", {76, 48, 45, 20}, FLAT, {16, 30, 10, 106}, NO_ASR, NO_OSC},
    // A tom: 120 Hz, ratio 2 (tuned), a soft index that dies fast, a body and a boing. Shorter
    // (DEC 70: it rang twice as long as the library's toms) with more index for the stick's
    // attack, its 1-8 kHz 15-20 dB under them before (2026-11-29).
    {"TOM", {32, 29, 40, 40}, FLAT, {70, 40, 60, 100}, NO_ASR, NO_OSC},
    // A cowbell: about 800 Hz, ratio sqrt(2) (metallic), the index higher and held longer (IDD
    // 100) so it clanks: its 2 kHz was 10 dB under the library's percussion (2026-11-29).
    {"COWBEL", {80, 17, 70, 100}, FLAT, {50, 0, 10, 92}, NO_ASR, NO_OSC},
    // A bell: high, ratio 3.5, a bright index that rings (IDD 110) over a long decay.
    {"BELL", {100, 53, 80, 110}, FLAT, {110, 0, 10, 50}, NO_ASR, NO_OSC},
    // A blip: high and pure (IDX low), very short: the bleep in bleep techno.
    {"BLIP", {108, 9, 20, 30}, FLAT, {20, 10, 20, 107}, NO_ASR, NO_OSC},
    // A conga: 160 Hz, ratio 1, a short boing on a medium body.
    // Tuned a little down with more index (2026-11-29): closer to the library's toms.
    {"CONGA", {32, 9, 55, 30}, FLAT, {60, 50, 40, 84}, NO_ASR, NO_OSC},
    // Metal: a ratio swept past 4 (inharmonic clang), a heavy index. Industrial hits.
    // More index and shorter (2026-11-29): it rang twice as long as the library's percussion.
    {"METAL", {70, 90, 125, 70}, FLAT, {52, 20, 30, 82}, NO_ASR, NO_OSC},
    // A clave: high, ratio 1, a short wooden knock.
    {"CLAVE", {96, 9, 30, 20}, FLAT, {18, 0, 10, 116}, NO_ASR, NO_OSC},
    // A zap: the full pitch sweep falling fast. The laser in electro and minimal.
    // Tuned down a little with a softer index (2026-11-29): it had nothing under 250 Hz.
    {"ZAP", {82, 29, 35, 40}, FLAT, {40, 127, 30, 99}, NO_ASR, NO_OSC},
    // A dub tom: low, tuned (ratio 2), a long body with a slow fall. Under a delay send.
    // Lower and shorter (2026-11-29): it rang four times as long as the library's toms.
    {"DUBTOM", {16, 29, 20, 50}, FLAT, {82, 50, 80, 83}, NO_ASR, NO_OSC},
    // A chime: high, a ratio past 4 swept into a glassy partial, ringing for seconds while the
    // index fades. Ambient sparkle.
    {"CHIME", {110, 70, 50, 120}, FLAT, {127, 0, 10, 47}, NO_ASR, NO_OSC},
    // A knock: sqrt(2), a heavy index gone in a few ms, very short. A metallic tick.
    // More index, held longer (2026-11-29).
    {"KNOCK", {50, 17, 105, 40}, FLAT, {16, 20, 10, 111}, NO_ASR, NO_OSC},
    // The NOIS page (the fifth group: NSE NDC NCL, dsp/perc.hpp). A shaker: the noise alone
    // (NSE 127) in a band at about 7 kHz, as long as DEC says.
    {"SHAKER", {64, 9, 0, 20}, FLAT, {34, 0, 10, 108}, {127, 127, 96, 0}, NO_OSC},
    // A brush: the noise alone lower down, about 2 kHz, longer and softer. Ghost notes.
    {"BRUSH", {64, 9, 0, 20}, FLAT, {56, 0, 10, 92}, {127, 127, 60, 0}, NO_OSC},
    // TOM with the stick on it: a 25 ms snap of noise at 4 kHz over the full FM tom.
    {"SNPTOM", {32, 29, 40, 40}, FLAT, {70, 40, 60, 96}, {44, 36, 86, 0}, NO_OSC},
};

// --- VA MONO: TUN MOD CUT RES / DEC ENV GLD LVL, ASR, OSC (dsp/va.cpp) ----
// MOD: 0-63 LP24, 64-95 LP12, 96-111 BP12, 112-127 HP12. CUT 35 Hz * 2^(8.42 * CUT/127).
// RES: about +12 dB of peak at 64, self-oscillating from 124. OSC is WAV OS2 SUB DRV: WAV 0-31
// saw, 32 square, up to a thin pulse at 127; OS2 0 off, 1-63 detune (D14 at 30, D46 at 55),
// 64-127 sync (S+0 to S+24); SUB the triangle an octave down; DRV the drive into the filter.
// TON (slot 5) above 64 is a 12 dB high-pass after the voice: 74 is about 40 Hz, 76 45 Hz, 80 60 Hz.
// FDE (slot 4) gives the filter its own decay, DEC's curve: 40 is about 75 ms, 50 110 ms, 70 250 ms.
// The last four bytes are the ANLG page: DRF, the oscillators' drift (2026-12-09), about 3 cents
// of slow wander at 50. A little on everything, most on the held sounds (DRONE 70), least on the
// acid lines and the sub, which a real one holds in tune.
//
// The preset review of 2026-11-29 played every bass on a rolling 16th line at C2 (the factory
// patterns' register) against RY Oblivion's bass loops at 135 BPM, and the leads and acid lines
// against its synth and acid loops (mean dB off per octave band). Two things stood out on nearly
// every bass: the triangle sub an octave down put 13-18 dB more into the 31 Hz band than those
// loops have, where the kick's fundamental lives, and 2-16 kHz sat 20-50 dB under them. The
// re-voiced ones below take TON's high-pass to 74-78, so the sub stays a weight rather than a
// rumble under the kick, and put the harmonics back with drive, a higher CUT and FDE. LVL makes
// up what the high-pass takes (K-weighted, loudest 400 ms of the line). ROLL, the factory bass,
// followed on Roland's word (2026-11-29), with TON 72 and less drive so it keeps its level.
constexpr SoundPreset kMonoPresets[] = {
    // The factory bass: 24 dB at 450 Hz with some resonance, a short three-octave "wow" on its
    // own filter decay, the sub under it for the weight and TON 72 under the sub's rumble.
    {"ROLL", {64, 40, 58, 56}, {45, 72, 0, 0}, {46, 72, 18, 127}, NO_ASR, {0, 0, 80, 30},
     {30, 0, 0, 0}},
    // Acid: the 303 move. CUT 40 (about 220 Hz) with the resonance up, the envelope wide, the saw
    // driven hard into the filter. SUS holds each note for its LEN, so DEC is only the filter's
    // sweep: accent and slide do the rest. A raw saw, no sub. Write the line around C3: the
    // benchmark's 303 loops (2026-11-28) have 125 Hz-1 kHz within 6 dB and their fundamental
    // band 18 dB down, and so does this an octave up. At CUT 26 the old voicing had its 63 Hz band
    // loudest and 500 Hz-1 kHz 23 dB under the references: a dull bass rather than acid. FDE 50
    // holds the sweep open a little longer than the old tie: 1-4 kHz of the line 2-5 dB closer
    // to the acid loops (2026-11-29).
    {"ACID", {64, 20, 40, 90}, {50, 64, 0, 0}, {50, 80, 0, 70}, {0, 100, 8, 0}, {0, 0, 0, 90},
     {20, 0, 0, 0}},
    // The same line on a square: hollower, rubberier. FDE 50 and more drive, as ACID.
    {"ACIDSQ", {64, 20, 44, 90}, {50, 64, 0, 0}, {50, 80, 0, 65}, {0, 100, 8, 0}, {40, 0, 0, 100},
     {20, 0, 0, 0}},
    // A thick bass: two saws 14 cents apart, the sub under them, driven hard into a 24 dB filter
    // that opens higher (CUT 58) and closes slowly (FDE 70). Holds for its LEN. It was the sub at
    // the top into a filter at 220 Hz: 2-8 kHz 30-50 dB under the bass loops. Now within 6 dB of
    // them up to 2 kHz, the sub's rumble under 45 Hz high-passed (TON 76).
    {"FAT", {64, 30, 58, 36}, {70, 76, 0, 0}, {70, 60, 0, 93}, {0, 100, 24, 24}, {0, 30, 60, 100},
     {40, 0, 0, 0}},
    // A reese: wider detune (46 cents), slower beating, long, driven hard so the beating grinds.
    // CUT 72 and the drive bring 2-4 kHz up about 40 dB, to the bass loops'; TON 78 keeps the sub
    // from booming under the kick. Drum and bass, dubstep, dark techno.
    {"REESE", {64, 40, 72, 30}, {0, 78, 0, 0}, {80, 40, 0, 91}, {0, 110, 30, 60}, {0, 55, 40, 100},
     {40, 0, 0, 0}},
    // A sub: 12 dB at 100 Hz, the triangle sub at full and little else. Weight under a busy kit.
    {"SUB", {64, 70, 22, 0}, VOICE, {90, 10, 0, 96}, NO_ASR, {0, 0, 127, 0}, {16, 0, 0, 0}},
    // A pluck: a 33% pulse, brighter, short, a fast sweep with some bite. Lines and arps. FDE 40
    // and a little more drive and CUT for the top the synth loops have; TON 80 (60 Hz) thins the
    // low end a lead line does not need.
    {"PLUCK", {64, 40, 58, 64}, {40, 80, 0, 0}, {30, 90, 0, 127}, NO_ASR, {64, 0, 0, 50},
     {30, 0, 0, 0}},
    // A growl: the band-pass, nasal and hollow, driven in the voice. It was driven in the chain
    // too until D8 gave the synths one filter and no chain drive; LVL went to the top to make up
    // part of the level that took (about 9 dB at peak; it is still the quieter for it). Mid bass.
    {"GROWL", {64, 100, 46, 40}, VOICE, {84, 60, 10, 127}, NO_ASR, {0, 20, 60, 80}, {30, 0, 0, 0}},
    // A glide bass: portamento on every note (GLD 64, about 40 ms), a rounder filter, the sub,
    // its rumble under 45 Hz high-passed (TON 76).
    {"GLIDE", {64, 40, 56, 50}, {0, 76, 0, 0}, {60, 70, 64, 120}, NO_ASR, {0, 0, 80, 16},
     {30, 0, 0, 0}},
    // A sync lead: OSC 2 synced an octave and a bit above (S+14), held, a little glide. Play it
    // an octave or two up.
    {"SYNC", {64, 70, 88, 30}, VOICE, {80, 40, 30, 57}, {0, 110, 40, 80}, {0, 100, 0, 40},
     {40, 0, 0, 0}},
    // A lead: a square with a slight detune, 12 dB, resonance and glide. Melodies.
    {"LEAD", {64, 70, 78, 60}, VOICE, {70, 46, 36, 51}, {0, 115, 40, 90}, {40, 22, 0, 30},
     {50, 0, 0, 0}},
    // A drone: SUS up, so each note holds for its LEN; a slow attack and a long tail, the
    // filter held half open (FSU), two saws beating slowly. Long notes, one or two a bar.
    {"DRONE", {64, 40, 60, 50}, VOICE, {80, 40, 20, 59}, {40, 110, 80, 64}, {0, 40, 60, 0},
     {70, 0, 0, 0}},
    // A dub bass: the 24 dB filter nearly closed, a soft sweep, the sub strong, held for its
    // LEN. Round and deep under a dub chord. A touch of drive and CUT 42 so it is heard on small
    // speakers too (it had nothing above 500 Hz), TON 74 under 40 Hz.
    {"DUBBAS", {64, 30, 42, 20}, {0, 74, 0, 0}, {90, 30, 0, 75}, {0, 100, 30, 0}, {0, 0, 110, 40},
     {30, 0, 0, 0}},
    // A rubber bass: a square, short, resonant, a quick sweep. The offbeat techno bass. More
    // drive and its own filter decay (FDE 40) for bite, TON 76 under the kick.
    {"RUBBER", {64, 40, 46, 80}, {40, 76, 0, 0}, {38, 80, 0, 127}, NO_ASR, {32, 0, 60, 70},
     {30, 0, 0, 0}},
    // SIGNATURE (2026-12-06): four sounds after named styles, each fitted to reference one-shots
    // from RY Elysium's Afterlife-style Serum renders (harmonics 1-16, the envelope's first 1.2 s
    // and the brightness at 30 and 150 ms, all at the reference's own F) by a search over the
    // knobs, then rounded by hand to values that play across the keyboard. The numbers after
    // each name are that distance, the best older preset's first: lower is closer. Where the fit
    // and the style's published recipe disagreed, the recipe won.
    //
    // Modern acid, as Charlotte de Witte and Regal play it: the 303 line held open and squelching
    // rather than a short blip -- SUS and FSU keep the resonant peak up for the step's LEN, a long
    // filter decay, RES just under self-oscillation and a little drive. Run it into the chain's
    // reverb and delay. 51 -> 15 against three acid one-shots (ACID, the closest older one, 51).
    // ACC 60, the accent sweep: accent a run of steps and each one opens further.
    {"ACIDLD", {64, 20, 38, 89}, {72, 82, 0, 60}, {89, 100, 0, 79}, {4, 32, 8, 112}, {0, 0, 0, 15},
     {24, 0, 0, 0}},
    // A ladder bass after Stephan Bodzin's Minimoog lines: two saws a little apart over a strong
    // sub, the 24 dB filter low with moderate resonance, a medium sweep, a touch of glide, driven
    // hard. Held for its LEN. Put a slow LFO on CUT for his moving sequences. 17 -> 14.
    {"LADDER", {64, 20, 40, 30}, {72, 74, 0, 0}, {48, 64, 20, 108}, {0, 86, 24, 30}, {0, 32, 88, 105},
     {45, 0, 0, 0}},
    // A dark reese for Moderat-style and broken techno: a pulse and a second oscillator 25 cents
    // apart beating slowly, the 24 dB filter half open with resonance, held open, driven. No sub:
    // put SUB or a second track under it. 18 -> 13.
    {"DRKRSE", {64, 20, 76, 66}, {64, 76, 0, 0}, {56, 76, 0, 83}, {0, 98, 30, 115}, {60, 36, 0, 92},
     {45, 0, 0, 0}},
    // The Afterlife lead (Tale Of Us, Anyma): a thin pulse synced over its partner, the 12 dB
    // filter high with resonance, held, a long filter decay that stays open (FSU), a little glide
    // and real drive. Wants the reverb send up and the delay. 21 -> 13.
    {"DARKLD", {64, 70, 88, 74}, {85, kToneFlat, 0, 0}, {84, 66, 30, 71}, {0, 84, 40, 105}, {75, 100, 22, 108},
     {50, 0, 0, 0}},
    // A reese with a steady sub (engine review, 2026-12-09): REESE's two saws 46 cents apart
    // cancel their own fundamental, 24-35 dB deep, so its first harmonic dropped more than 10 dB
    // a fifth of the time, and its sub sat at 22 Hz where TON took it out. Here the saws play an
    // octave up (TUN 96) over the sub at the note (SUB 80), TON 72 keeping it: the fundamental is
    // never more than 10 dB down and 60-120 Hz is 5 dB fuller. LVL 80 brings it back to REESE's
    // loudness (K-weighted, held C2 and G2, host).
    {"SUBRSE", {96, 40, 72, 30}, {0, 72, 0, 0}, {80, 40, 0, 80}, {0, 110, 30, 60}, {0, 55, 80, 100},
     {40, 0, 0, 0}},
};

// --- VA POLY: TUN MOD CUT RES / DEC ENV DET LVL, ASR, OSC (dsp/vapoly.cpp) ----
// Presets that hold (SUS above 0) have LVL well down: five voices held are far more energy than a
// 200 ms stab (core/factory.cpp's A05 PAD measured it: 5 dB). A sub on every note of a chord is
// mud, so only the stab and the keys keep a little.
// DRF (the ANLG page, the last four bytes' first) drifts each voice and gives each its own
// cutoff, up to 12% off at 50: most on the pads and strings (64-70), least on the organ (20).
constexpr SoundPreset kPolyPresets[] = {
    // The factory stab: 12 dB at 1 kHz, 210 ms, a little detune, no sub, a little drive, TON 78
    // under it. The dub-techno chord.
    {"STAB", {64, 70, 78, 36}, {0, 78, 0, 0}, {66, 56, 28, 93}, NO_ASR, {0, 0, 0, 30},
     {40, 0, 0, 0}},
    // A05 PAD's sound: 0.4 s swell, 70% sustain, 2 s release, darker, wider: two saws a voice.
    {"PAD", {64, 70, 58, 30}, VOICE, {96, 56, 80, 60}, {85, 89, 91, 0}, {0, 40, 0, 0},
     {64, 0, 0, 0}},
    // Strings: brighter and wider than PAD, a slower swell, the filter held open (FSU).
    {"STRING", {64, 70, 80, 16}, VOICE, {100, 30, 100, 72}, {95, 100, 96, 50}, {0, 50, 0, 0},
     {64, 0, 0, 0}},
    // Keys: a quick attack, half sustain, a short release, on a square: an organ-ish comp.
    {"KEYS", {64, 70, 64, 24}, VOICE, {80, 50, 40, 54}, {0, 64, 60, 30}, {40, 0, 40, 0},
     {40, 0, 0, 0}},
    // The rave stab: two saws a voice, open, a short decay, resonance, driven. 5TH OCT chords.
    {"RAVE", {64, 64, 90, 56}, VOICE, {50, 70, 60, 103}, NO_ASR, {0, 45, 0, 50}, {40, 0, 0, 0}},
    // A poly pluck: a 33% pulse, the 24 dB filter, a fast deep sweep. Arps and chord riffs.
    // Re-voiced 2026-11-29 against RY Oblivion's synth loops: CUT 66, FDE 40 and more drive for
    // 4-8 kHz (19-33 dB under them before, 7-10 now), TON 82 (70 Hz) to keep a chord's low notes
    // off the bass.
    {"PLUCK", {64, 40, 66, 64}, {40, 82, 0, 0}, {40, 80, 30, 100}, NO_ASR, {64, 0, 0, 40},
     {40, 0, 0, 0}},
    // Brass: a swell on two saws, the 24 dB filter opening with it and holding (FSU). Opened up
    // (CUT 76, ENV 60) and driven (2026-11-29): 4-8 kHz of a chord line had sat 36-61 dB under
    // RY Oblivion's stab loops, 17-27 now. TON 78 keeps the chord's low end off the bass.
    {"BRASS", {64, 40, 76, 30}, {0, 78, 0, 0}, {70, 60, 50, 66}, {40, 100, 40, 60}, {0, 20, 0, 60},
     {50, 0, 0, 0}},
    // The dub chord: like STAB but darker, longer and more resonant, OSC 2 a little apart.
    // Put the delay send up and filter it.
    // A little more open, with more envelope (2026-11-29): its top was 20-30 dB short of the stabs.
    {"DUBCHD", {64, 70, 68, 50}, VOICE, {80, 65, 30, 73}, NO_ASR, {0, 20, 40, 0}, {50, 0, 0, 0}},
    // A warm pad: the 24 dB filter low, a slow swell and a long release, two saws a voice.
    // CUT 60 and ENV 45 (2026-11-29): still warm, but it had nothing above 1 kHz.
    {"WARM", {64, 40, 60, 20}, VOICE, {100, 45, 70, 65}, {70, 100, 100, 30}, {0, 35, 20, 0},
     {64, 0, 0, 0}},
    // A swell: a slow attack with the filter opening over it (ENV up, a long DEC). Ambient.
    {"SWELL", {64, 70, 54, 40}, VOICE, {110, 90, 60, 72}, {95, 110, 100, 0}, {0, 45, 0, 0},
     {70, 0, 0, 0}},
    // A hoover-ish rave chord: two wide saws, driven, a little resonance, held.
    {"HOOVER", {64, 64, 80, 40}, VOICE, {60, 60, 40, 72}, {10, 100, 40, 60}, {0, 60, 0, 60},
     {50, 0, 0, 0}},
    // An organ: a square with the sub, the filter open, held while the key is. Chords.
    {"ORGAN", {64, 70, 90, 10}, VOICE, {64, 0, 30, 57}, {0, 127, 20, 64}, {40, 0, 80, 0},
     {20, 0, 0, 0}},
    // The techno stab (the benchmark, 2026-11-28, against Riemann's chords and RY Divinity's
    // stabs): STAB's sub under every voice is mud and its top stops short of 8 kHz. One saw a
    // voice, no sub, the filter higher (CUT 76) with a wider, shorter sweep, a little drive and TON
    // 80 (a high-pass near 60 Hz) to keep it off the kick and bass. Scores 5.5 where STAB scores 10.
    {"TSTAB", {64, 70, 76, 40}, {0, 80, 0, 0}, {55, 75, 28, 102}, NO_ASR, {0, 0, 0, 30},
     {40, 0, 0, 0}},
    // SIGNATURE (2026-12-06), fitted as VA MONO's are (core/sounds.cpp, VA MONO). Every fit
    // pushed OS2 to its widest detune: the references are many-saw unisons. MIX's WID unison
    // (64-127) did not bring them closer (the pluck and the stab measured 4-8 further off at 90),
    // so these are voiced at WID 0; WID 1-63 changes nothing measurable.
    //
    // A detuned pluck, as Ben Böhmer, Afterlife and RÜFÜS DU SOL use for arps: two saws at the
    // widest detune, the 24 dB filter bright with resonance, a short fall to a low sustain and a
    // release that lets the notes overlap. Under a dotted-eighth delay. 32 -> 17.
    {"SUPRPL", {64, 40, 94, 97}, {77, 82, 0, 0}, {32, 10, 30, 72}, {0, 50, 74, 10}, {0, 63, 0, 0},
     {40, 0, 0, 0}},
    // The big rave stab of peak-time techno (Charlotte de Witte, Afterlife): two saws at the widest
    // detune, bright, resonant and driven, held for the step's LEN and cut short, then SAT 110
    // after the filter for the references' bite (the fit pinned it at the top of its range). Play
    // it as a fifth or a minor chord (CHORD 5TH, MIN). 30 -> 17.
    {"BIGSTB", {64, 64, 90, 100}, {60, 78, 110, 0}, {118, 53, 56, 50}, {10, 127, 36, 57}, {0, 63, 0, 69},
     {40, 0, 0, 0}},
    // A soft melodic-house pad (Ben Böhmer, Lane 8): two saws apart, the filter warm with little
    // resonance and a gentle envelope, a slow swell and a long release, the sweep held (FSU).
    // Chorus send and a long reverb. 12 -> 11.
    {"SOFTPD", {64, 70, 77, 15}, VOICE, {98, 33, 101, 60}, {65, 120, 96, 84}, {0, 56, 0, 46},
     {64, 0, 0, 0}},
    // Deep keys: a soft attack, a long fall, a narrow pulse and a detuned partner, resonant and
    // driven. Afterlife's sad chords and Böhmer's piano-ish comps. 45 -> 15.
    {"DEEPKY", {64, 70, 56, 100}, {78, kToneFlat, 0, 0}, {119, 63, 40, 54}, {40, 25, 72, 40}, {90, 59, 40, 100},
     {50, 0, 0, 0}},
};

// --- WAVE MONO: TBL POS CUT RES / DEC ENV MOT LVL, ASR, OSC WRP DET SUB GLD (dsp/va.cpp) ----
// TBL is eight counts a table (dsp/wavetable.cpp's order): 4 CLS, 12 PWM, 20 SYN, 28 FMT, 36 RSW,
// 44 HRM, 52 FLD, 60 PHD, 68 FM1, 76 TIN, 84 DGT, 92 VOW, 100 GRL, 108 EPN, 116 PLK, 124 MLT.
// POS 0-127 is frames 0-15. MOT 64 is none: above it the filter envelope moves the position up,
// below it down. The filter is the VA's 24 dB one, so CUT, RES, DEC and ENV read as on VA MONO.
// DET 0 is one reader; 40 is 6 cents between two, 80 is 24.
//
// The basses here were measured as VA MONO's were (2026-11-29, a rolling C2 line against RY
// Oblivion's bass loops) and showed the same two gaps: the sub a rumble 12-18 dB over theirs at
// 31 Hz, and the top dull. This machine has no DRV, so the re-voiced ones take the sub down, TON
// 76 (45 Hz) under it, and CUT up; LVL was already at or near the top, so a few are 1-2 dB under
// their old level. SWEEP, the default for a new WAVE MONO track, is one of them.
constexpr SoundPreset kWaveMonoPresets[] = {
    // The envelope sweeps the classic table from its sine to its square: a wavetable "wow".
    // 4 kHz of the line 12 dB closer to the bass loops than it was, the 31 Hz rumble gone.
    {"SWEEP", {4, 0, 80, 40}, {0, 76, 0, 0}, {60, 40, 110, 127}, NO_ASR, {0, 0, 30, 0}},
    // A resonant sweep with no filter in it: the RESO SAW table's peak moves with the envelope.
    {"RESO", {36, 10, 100, 0}, {0, 76, 0, 0}, {60, 10, 120, 127}, NO_ASR, {0, 0, 40, 0}},
    // A growl bass: the GROWL table half way, held, the envelope pulling it into the snarl.
    // The filter higher with more envelope (2026-11-29): its top was 25-30 dB short of the bass loops.
    {"GROWL", {100, 40, 76, 50}, VOICE, {70, 65, 100, 102}, {0, 100, 20, 0}, {0, 0, 70, 0}},
    // A talking lead: FORMANT, two readers a little apart, a touch of glide.
    // Less sub and TON 76 under it (2026-11-29): a lead does not need the rumble.
    {"FORMNT", {28, 64, 80, 20}, {0, 76, 0, 0}, {60, 30, 90, 127}, {0, 100, 20, 40}, {0, 30, 20, 30}},
    // Early digital: the stepping DIGITAL spectra, short and bright. Bleeps and arps.
    {"DIGI", {84, 30, 110, 30}, VOICE, {56, 40, 100, 127}, NO_ASR, {0, 0, 0, 0}},
    // A vowel lead: VOWELS opening from "oo" as the envelope rises, glide on every note.
    // The filter higher with more envelope (2026-11-29), so the vowels are heard.
    {"VOWEL", {92, 20, 106, 20}, VOICE, {80, 35, 120, 83}, {0, 110, 30, 60}, {0, 40, 0, 40}},
    // A bent bass: PHASE DIST with WRP bending the cycle as well. CZ-style. CUT 80 opens 8 kHz by
    // 14 dB; the sub and TON 76 as the others.
    {"WARP", {60, 40, 80, 50}, {0, 76, 0, 0}, {60, 60, 90, 127}, NO_ASR, {60, 0, 40, 0}},
    // An FM bass: the FM RATIO table, the sub under it (half what it was, TON 76 under 45 Hz),
    // the filter more open.
    {"FMBASS", {68, 50, 82, 30}, {0, 76, 0, 0}, {60, 50, 40, 127}, NO_ASR, {0, 0, 50, 0}},
    // Acid on a wavetable: the SYNC table, resonant and closed, held, the envelope wide. CUT 46
    // rather than 30: at 30 its fourth to eighth harmonics were 33-38 dB under the library's acid
    // one-shots, a thud more than a squelch (2026-11-29); the 500 Hz-2 kHz of a line 5-7 dB closer.
    {"ACIDWV", {20, 30, 46, 96}, VOICE, {44, 100, 64, 81}, {0, 100, 8, 0}, {0, 0, 0, 0}},
    // A harmonic bass: HARMONICS, the envelope adding partials, the sub under it.
    // The filter higher with more envelope (2026-11-29).
    {"HARMBS", {44, 20, 76, 30}, VOICE, {60, 55, 90, 121}, NO_ASR, {0, 20, 100, 0}},
    // A fold lead: the FOLD table pushed by the envelope, held, a little glide. CUT 106 lets its
    // highest partials through (17 dB more), TON 80 (60 Hz) thins the low end a lead does not use.
    {"FOLD", {52, 30, 106, 30}, {0, 80, 0, 0}, {70, 40, 110, 82}, {0, 100, 30, 0}, {30, 30, 0, 30}},
    // A tine: FM TINE from its sine, short, bright: a bell pluck for lines.
    {"TINE", {76, 10, 110, 10}, VOICE, {70, 20, 100, 110}, NO_ASR, {0, 0, 0, 0}},
    // A scanning lead: each note runs HARMONICS from its sine to its brightest over one beat,
    // slow to start (SCN FWD, synced). MOT stays out of it, so the scan is the only movement.
    // CUT 110, so the scan reaches its brightest partials (its 4-8 kHz were 44-58 dB under the
    // synth loops, now about 33), and TON 80 as FOLD.
    {"SCANLD", {44, 0, 110, 20}, {0, 80, 0, 0}, {70, 20, 64, 127}, {0, 100, 30, 0}, {0, 30, 0, 30},
     {1, 96, 127, 90}},
    // A wobble bass: GROWL scanned up and back once a beat (SCN PING, synced), held.
    // The filter higher with more envelope (2026-11-29).
    {"WOBBLE", {100, 20, 86, 50}, VOICE, {70, 55, 64, 100}, {0, 100, 20, 0}, {0, 0, 70, 0},
     {5, 96, 110, 64}},
    // A reese on a wavetable (engine review, 2026-12-09): the CLASSIC table near its saw, two
    // readers about 34 cents apart (DET 95), the sub at 45, held a bar, SCN SINE rocking POS so
    // the beating moves as well as grinds.
    {"REESE", {4, 85, 56, 30}, {0, 76, 0, 0}, {100, 25, 64, 120}, {0, 110, 20, 0}, {0, 95, 45, 0},
     {7, 76, 100, 64}},
};

// --- WAVE POLY: TBL POS CUT RES / DEC ENV MOT LVL, ASR, OSC WRP DET SUB DRV (dsp/vapoly.cpp) --
// Held presets keep LVL down, as on VA POLY. Their DET is each voice's two readers.
constexpr SoundPreset kWavePolyPresets[] = {
    // A pad on HARMONICS: a slow swell, two readers beating, the envelope brightening it.
    {"PAD", {44, 30, 80, 20}, VOICE, {96, 30, 90, 70}, {85, 89, 91, 40}, {0, 60, 0, 0}},
    // An electric piano: E-PIANO barking as it is struck and mellowing as it holds.
    {"EPIANO", {108, 20, 100, 10}, VOICE, {90, 20, 90, 63}, {0, 70, 60, 64}, {0, 20, 0, 0}},
    // A bell: FM TINE from its sine, the tine rising on the strike and ringing away.
    {"BELL", {76, 0, 110, 10}, VOICE, {110, 20, 110, 62}, NO_ASR, {0, 30, 0, 0}},
    // Mallets: the MALLET table at marimba, struck brighter. Chords and patterns.
    {"MALLET", {124, 30, 110, 10}, VOICE, {80, 20, 100, 79}, NO_ASR, {0, 0, 0, 0}},
    // A pluck: PLUCK from its bright end to its dull one as the envelope falls. The filter more
    // open (CUT 120: its top harmonics were 22-27 dB under the library's synth one-shots, about 13
    // now) and TON 80 (60 Hz) under it (2026-11-29).
    {"PLUCK", {116, 127, 120, 20}, {0, 80, 0, 0}, {70, 20, 0, 110}, NO_ASR, NO_OSC},
    // A choir: VOWELS held, two readers, a slow swell.
    {"CHOIR", {92, 50, 80, 10}, VOICE, {100, 20, 80, 64}, {90, 100, 96, 50}, {0, 50, 0, 0}},
    // A PWM pad: the PWM table's widths, two readers, held.
    {"PWMPAD", {12, 40, 80, 20}, VOICE, {96, 30, 100, 66}, {80, 95, 90, 50}, {0, 40, 0, 0}},
    // Glass: FM TINE held, two readers, a slow swell: a crystalline ambient pad.
    {"GLASS", {76, 60, 100, 10}, VOICE, {110, 20, 80, 52}, {60, 90, 100, 30}, {0, 40, 0, 0}},
    // A digital pad: the stepping DIGITAL spectra, held, the envelope moving through them.
    {"DIGPAD", {84, 40, 70, 20}, VOICE, {100, 30, 100, 64}, {90, 100, 100, 40}, {0, 50, 0, 0}},
    // A resonant pad: RESO SAW's moving peak, held, a long slow sweep.
    {"RESOPD", {36, 20, 90, 20}, VOICE, {110, 20, 110, 64}, {90, 95, 100, 30}, {0, 50, 0, 0}},
    // A stab on HARMONICS: short, warm, for dub chords. CUT 100 (its top harmonic was 26 dB
    // under the library's stabs, 7 now) and TON 78 to keep the chord off the bass (2026-11-29).
    {"STAB", {44, 60, 100, 30}, {0, 78, 0, 0}, {64, 50, 80, 88}, NO_ASR, {0, 20, 0, 0}},
    // A vowel stab: VOWELS opening on the strike. Chord hits that talk.
    {"VOXSTB", {92, 40, 90, 20}, VOICE, {60, 30, 100, 90}, NO_ASR, {0, 30, 0, 0}},
    // A drifting pad: VOWELS gliding between random vowels about every five seconds (SCN DRFT).
    // Its own filter decay and TON 76 (2026-11-29).
    {"DRIFT", {92, 10, 80, 10}, {40, 76, 0, 0}, {100, 20, 64, 65}, {90, 100, 96, 50}, {0, 50, 0, 0},
     {9, 12, 110, 64}},
    // A swirling pad: the PWM table's widths swung to and fro about every three seconds (SCN
    // SINE), free of the tempo.
    {"SWIRL", {12, 0, 80, 20}, VOICE, {96, 30, 64, 66}, {80, 95, 90, 50}, {0, 40, 0, 0},
     {7, 16, 127, 64}},
    // SIGNATURE (2026-12-06), fitted as VA MONO's are. A glassy pluck for melodic techno arps: the
    // VOWELS/GROWL end of the tables, two readers apart, a bright resonant filter, a short fall
    // to a held body and a long release. 56 -> 14 (WAVE POLY's PLUCK was the furthest of all).
    {"GLASPL", {99, 70, 120, 60}, VOICE, {36, 72, 60, 72}, {4, 64, 74, 30}, {36, 38, 0, 5}},
    // An airy pad (Böhmer, RÜFÜS DU SOL, ambient sets): the PWM table's widths, the Juno-style pad
    // those records lean on, two readers beating, a slow swell, the filter fairly open with some
    // resonance and an envelope that brightens the swell and holds (FSU), driven a little.
    // The fit chose PWM over HARMONICS on its own. 17 -> 11.
    {"AIRPAD", {12, 82, 92, 50}, VOICE, {120, 71, 55, 60}, {63, 103, 91, 114}, {15, 48, 0, 79}},
    // The engine review (2026-12-09). A dark pad: the vowel table low and slow, its 1-4 kHz about
    // 12 dB under CHOIR's, drifting through the vowel frames by itself (SCN DRFT to the top
    // frame, a slow free SPD), LVL at the held sounds' 72. Put WID about 40 on it.
    {"DRKPAD", {92, 100, 58, 20}, VOICE, {100, 15, 64, 72}, {90, 100, 100, 40}, {0, 50, 30, 0},
     {9, 8, 127, 64}},
    // A growl stab: STAB's warm saw frames with SFM 80, FM from a triangle an octave under each
    // voice, for weight and a chewing low end under a dark chord rather than a brighter top.
    {"GRLSTB", {44, 50, 84, 30}, {0, 78, 0, 80}, {64, 50, 80, 88}, NO_ASR, {0, 20, 0, 0}},
};

// --- FM4: ALG RAT IDX FBK / DEC IEN VEL LVL, ASR ATK SUS REL ISU, OSC DET FIN BRT CAR ----------
// (dsp/fm.cpp). ALG is sixteen counts an algorithm: 8 is A1, 24 A2 ... 72 A5 (two pairs), 88 A6,
// 120 A8 (the organ). RAT the same over 0.5 1 2 3 3.5 4 7 14: 24 is 1, 72 is 3.5, 104 is 7.
// IDX is square law. FIN 64 is the ratio as RAT says it; CAR 13 is a carrier at 1, 38 at 0.5.
// The insert filter stays open: FM's brightness is its index. Held presets keep LVL down.
constexpr SoundPreset kFmPresets[] = {
    // An electric piano: two pairs at 1:1, a hair of detune, the strike bright and the ring mellow.
    // The index (95) and IEN at the top put the brightness in the strike, VEL makes a hard hit
    // bark, and a touch of feedback adds edge. At IDX 50 it had almost nothing above 1 kHz even
    // in its attack, an organ more than a piano (the sound review, 2026-11-27).
    // ISU 15 (engine review, 2026-12-09): a little of the index held after the strike, so the
    // tine's second harmonic still rings at 1 s (-9 dB under the fundamental, where it had fallen
    // to -57) and the note keeps its bell rather than turning into a sine.
    {"EPIANO", {72, 24, 95, 10}, FLAT, {96, 127, 120, 80}, {0, 0, 0, 15}, {30, 64, 60, 13},
     {0, 40, 0, 0}},
    // A bell: 1:3.5, inharmonic, ringing for seconds while the index falls away.
    {"BELL", {72, 72, 60, 0}, FLAT, {115, 110, 60, 72}, NO_ASR, {40, 64, 30, 13}},
    // A bass: the full stack with feedback, short and growling, the index snapping shut. More
    // index and feedback (2026-11-29): 4-8 kHz of a rolling line had sat 7-23 dB under RY
    // Oblivion's bass loops, now level with them.
    {"BASS", {8, 24, 80, 55}, FLAT, {60, 110, 70, 122}, NO_ASR, {0, 64, 0, 13},
     {0, 64, 0, 0}},
    // Brass: a slow index rise to a held, half-open tone. Chords. IDX 75 and feedback for the
    // rasp: 4-8 kHz of a chord line had been 19-58 dB under the stab loops, now 7-12 (2026-11-29).
    {"BRASS", {40, 24, 75, 50}, FLAT, {80, 90, 60, 61}, {40, 100, 30, 80}, {20, 64, 40, 13}},
    // An organ: four sines at 1 and 2, detuned into a chorus, held, with feedback (and the index
    // where an algorithm has a modulator) adding the upper drawbars: 1-2 kHz of a chord line had
    // been 31-54 dB under the stab loops, a flute more than an organ (2026-11-29).
    {"ORGAN", {120, 40, 30, 30}, FLAT, {64, 0, 0, 72}, {0, 127, 20, 0}, {30, 64, 0, 13}},
    // Mallets: 1:4, the index all in the strike.
    {"MALLET", {72, 88, 40, 0}, FLAT, {75, 127, 80, 100}, NO_ASR, {0, 64, 40, 13}},
    // A pad: one modulator under three carriers, a slow swell, detuned, held.
    // More index and feedback (2026-11-29): 500 Hz-2 kHz were 30-40 dB short of the library's pads.
    // LVL stays at the held presets' 72, so it is about 2 dB quieter than it was.
    {"PAD", {88, 24, 60, 40}, FLAT, {90, 60, 30, 72}, {90, 110, 90, 60}, {60, 64, 30, 13}},
    // Glass: 1:7, bright and brittle, the feedback adding a breath.
    {"GLASS", {56, 104, 45, 20}, FLAT, {85, 110, 70, 92}, NO_ASR, {20, 64, 50, 13}},
    // A blip: two pairs at 1:1, the index all in the strike, short. The bleep in bleep techno.
    // More index (2026-11-29): still a bleep, with a few more partials.
    {"BLIP", {72, 24, 90, 0}, FLAT, {55, 127, 80, 120}, NO_ASR, {0, 64, 40, 13},
     {0, 50, 0, 0}},
    // A chime: 1:14, high glassy partials over a long ring.
    {"CHIME", {72, 120, 40, 0}, FLAT, {120, 110, 60, 72}, NO_ASR, {30, 64, 30, 13}},
    // A dub stab: pairs at 1:1, the index falling over a medium decay, a touch of detune and of
    // feedback. At IDX 45 it was a sine thud, its fourth harmonic up 26-44 dB under the
    // library's stabs; IDX 80 with IEN 110 puts the strike back (2026-11-29).
    {"DUBSTB", {72, 24, 80, 30}, FLAT, {70, 110, 60, 99}, NO_ASR, {20, 64, 50, 13},
     {0, 45, 0, 0}},
    // A drone: three carriers over one modulator, a slow swell, the index held, feedback for
    // breath. Long notes.
    {"DRONE", {88, 40, 50, 40}, FLAT, {100, 30, 30, 72}, {60, 120, 100, 90}, {50, 70, 30, 13}},
    // (EPIANO, BASS, BLIP and DUBSTB end on ACC, the last four bytes' second: an accent strikes
    // harder, with up to half as much index again. 2026-11-30.)
    // The modulator waves (WAV, the last four bytes' first; 2026-11-30). A reed: two pairs at
    // 1:1 with SIN2, whose odd harmonics make the hollow tone of a clarinet or a reed organ. Held.
    {"REED", {72, 24, 62, 20}, FLAT, {80, 60, 60, 72}, {10, 100, 30, 80}, {20, 64, 40, 13},
     {1, 0, 0, 0}},
    // A horn: BRASS's algorithm with HALF, whose even harmonics are the nasal part of a brass
    // tone. HALF's first harmonic is half the sine's, so the same IDX is mellower: IDX is up.
    {"HORN", {40, 24, 90, 40}, FLAT, {80, 90, 60, 59}, {45, 100, 35, 85}, {15, 64, 40, 13},
     {2, 0, 0, 0}},
    // A tine: two pairs at 1:1 with DBL, glassy from the first turn of IDX, ringing.
    {"TINE", {72, 24, 45, 0}, FLAT, {100, 120, 90, 71}, NO_ASR, {25, 64, 50, 13}, {3, 0, 0, 0}},
    // SIGNATURE (2026-12-06), fitted as VA MONO's are. Airy keys for melodic techno and house
    // (Afterlife's and Ben Böhmer's chord keys): the full stack with feedback, which puts a breath
    // of air over the tone as the references have (4 kHz up within 1 dB of them), a softer strike,
    // a long ring with the index falling over it, wide detune. 62 -> 11 against two keys one-shots
    // (EPIANO, built for the classic bark, 62).
    {"AIRKEY", {5, 24, 95, 56}, FLAT, {116, 96, 120, 57}, {30, 0, 70, 42}, {75, 64, 60, 13},
     {0, 40, 0, 0}},
    // RT4 and DC4, operator 4's own ratio and index decay (the engine review, 2026-12-09). A DX
    // electric piano: EPIANO with operator 4 at 14:1 (RT4 127) and its index falling about four
    // times as fast as the body's (DC4 30): the tine's ding over the strike, gone before the note.
    {"DXEP", {72, 24, 95, 10}, FLAT, {96, 127, 120, 80}, NO_ASR, {30, 64, 60, 13}, {0, 40, 127, 30}},
    // A tubular bell: BELL with operator 4 at the inharmonic 1.41 (RT4 25) and a quicker decay
    // (DC4 50): the clang of the strike over the long hum.
    {"TUBBEL", {72, 72, 60, 0}, FLAT, {115, 110, 60, 72}, NO_ASR, {40, 64, 30, 13}, {0, 0, 25, 50}},
};

// --- GRAIN: POS SIZ DEN SPR / PIT SHP DEC LVL / ATK SUS REL --- / SCN PSP INT (dsp/grain.cpp) -
// POS and PIT are never written (sound_preset_writes): where in YOUR sample the cloud reads, and
// the key it is tuned to, belong to the sample, not to the sound. The 0 and 64 here are only
// placeholders. Levels: a sustained cloud of a normalised sample near the VA POLY pads.
constexpr SoundPreset kGrainPresets[] = {
    // The all-rounder: 150 ms grains, four in the air, 70 ms of spray, a hair of detune, held.
    // Where to start with any sample.
    {"CLOUD", {0, 84, 104, 48}, FLAT, {64, 0, 127, 118}, {20, 0, 40, 0}, {0, 24, 0, 0}},
    // A pad: long grains, little spray, a slow swell that holds while the key or LEN does and
    // fades over three seconds.
    {"PAD", {0, 100, 104, 26}, FLAT, {64, 0, 127, 124}, {70, 127, 85, 0}, {0, 20, 0, 0}},
    // A freeze: the moment at POS held for ever -- long grains, dense, a little spray to keep
    // the grains from combing.
    {"FREEZE", {0, 108, 120, 18}, FLAT, {64, 0, 127, 108}, {40, 0, 90, 0}, {0, 10, 0, 0}},
    // A shimmer: the pad with a third of its grains an octave up, a longer release.
    {"SHIMMR", {0, 100, 112, 30}, FLAT, {64, 10, 127, 124}, {80, 120, 100, 0}, {0, 104, 0, 0}},
    // The shimmer turned over: a share of the grains a fourth under the note and an octave down
    // in turn (INT DARK), for a cloud that sinks instead of shining.
    {"UNDER", {0, 100, 112, 30}, FLAT, {64, 10, 127, 124}, {80, 120, 100, 0}, {0, 112, 112, 0}},
    // A drift: a slow scan through the sample (7% of real time) under a wide spray and detune.
    // It never repeats; lock POS per bar to give it a shape.
    {"DRIFT", {0, 96, 110, 60}, FLAT, {64, 0, 127, 112}, {60, 0, 80, 0}, {24, 30, 0, 0}},
    // A stretch: the sample at half speed and its own pitch. A loop at half tempo, or a voice
    // drawn out.
    {"STRTCH", {0, 90, 96, 3}, FLAT, {64, 0, 127, 112}, {0, 0, 0, 0}, {62, 0, 0, 0}},
    // A stutter: plucked 90 ms grains with gaps between them, half a second long. Put it on
    // every step and lock POS.
    {"STUTTR", {0, 70, 20, 0}, FLAT, {64, 90, 74, 127}, NO_ASR, NO_OSC},
    // Chops: short percussive 60 ms grains fading over a third of a second, for rhythmic slicing
    // with POS locks.
    {"CHOPS", {0, 56, 40, 2}, FLAT, {64, 127, 66, 127}, NO_ASR, NO_OSC},
    // A haze: dense, long grains sprayed wide with a little detune, a slow swell and fade.
    // Turns any sample into a wash.
    {"HAZE", {0, 104, 120, 90}, FLAT, {64, 0, 127, 112}, {90, 120, 110, 0}, {10, 40, 0, 0}},
    // A glitch: short grains, sparse, sprayed far and plucked. Lock POS and DEN per step.
    {"GLITCH", {0, 40, 60, 100}, FLAT, {64, 60, 70, 127}, NO_ASR, NO_OSC},
    // Tape: a slow scan a little under real time, long grains, held. A worn loop.
    {"TAPE", {0, 96, 104, 10}, FLAT, {64, 0, 127, 112}, {20, 0, 60, 0}, {80, 10, 0, 0}},
};

#undef FLAT
#undef NO_ASR
#undef NO_OSC

struct Bank {
    const SoundPreset *presets;
    int count;
};

template <int N>
constexpr Bank bank(const SoundPreset (&presets)[N]) {
    return {presets, N};
}

Bank bank_for(uint8_t machine) {
    switch (MachineId(machine)) {
        case MachineId::kick: return bank(kKickPresets);
        case MachineId::snare: return bank(kSnarePresets);
        case MachineId::hat: return bank(kHatPresets);
        case MachineId::perc: return bank(kPercPresets);
        case MachineId::va_mono: return bank(kMonoPresets);
        case MachineId::va_poly: return bank(kPolyPresets);
        case MachineId::wave_mono: return bank(kWaveMonoPresets);
        case MachineId::wave_poly: return bank(kWavePolyPresets);
        case MachineId::fm: return bank(kFmPresets);
        case MachineId::grain: return bank(kGrainPresets);
        default: return {nullptr, 0};
    }
}

constexpr uint64_t kSrcFltrAmp = 0x0FFFu;                       // params 0-11
constexpr uint64_t kAsrBits = uint64_t(0xF) << kSoundAsrFirst;  // params 24-27
constexpr uint64_t kDrumPageBits = uint64_t(0x7) << kSoundAsrFirst;  // params 24-26
constexpr uint64_t kOscBits = uint64_t(0xF) << kSoundOscFirst;  // params 28-31
constexpr uint64_t kScnBits = uint64_t(0xF) << kSoundScnFirst;  // params 40-43
constexpr int kHatChoke = 10;
constexpr int kGrainPos = 0;
constexpr int kGrainPit = 8;

static_assert(kSoundScnFirst + 4 == kKitScnEnd, "the SCN page is the four kit bytes before MIX");
static_assert(kKitParams <= 64, "sound_preset_writes is one bit a parameter");

}  // namespace

int sound_preset_count(uint8_t machine) { return bank_for(machine).count; }

const SoundPreset *sound_preset(uint8_t machine, int index) {
    const Bank b = bank_for(machine);
    return index >= 0 && index < b.count ? &b.presets[index] : nullptr;
}

uint64_t sound_preset_writes(uint8_t machine) {
    switch (MachineId(machine)) {
        case MachineId::kick: return kSrcFltrAmp | kAsrBits | kOscBits;   // PNCH and CUT (dsp/kick.hpp)
        // SNARE's CLAP and HAT's CYM pages (slots 24-26). HAT's slot 27, OPN, is how the track
        // plays its long steps rather than a sound, so a preset keeps it, as it keeps CHK.
        case MachineId::snare: return kSrcFltrAmp | kAsrBits;   // CLAP and BND (dsp/snare.cpp)
        case MachineId::perc: return kSrcFltrAmp | kDrumPageBits;   // NOIS (dsp/perc.hpp)
        // And AIR, the first of the SCN slots (dsp/hat.cpp); the other three are not read.
        case MachineId::hat:
            return (kSrcFltrAmp | kDrumPageBits | (uint64_t(1) << kSoundScnFirst)) &
                   ~(uint64_t(1) << kHatChoke);
        // And DRF, the first of the SCN slots (the ANLG page); the other three are not read.
        case MachineId::va_mono:
        case MachineId::va_poly:
            return kSrcFltrAmp | kAsrBits | kOscBits | (uint64_t(1) << kSoundScnFirst);
        // And WAV and ACC, the first two of the SCN slots (dsp/fm.hpp); the other two are not read.
        case MachineId::fm:
            return kSrcFltrAmp | kAsrBits | kOscBits | kScnBits;   // WAV ACC RT4 DC4
        case MachineId::wave_mono:
        case MachineId::wave_poly: return kSrcFltrAmp | kAsrBits | kOscBits | kScnBits;
        case MachineId::grain:
            return (kSrcFltrAmp | kAsrBits | kOscBits) & ~(uint64_t(1) << kGrainPos) &
                   ~(uint64_t(1) << kGrainPit);
        default: return 0;
    }
}

namespace {

// The preset's value for KitTrack parameter p (only meaningful where the mask is set).
uint8_t value_of(const SoundPreset &s, int p, uint8_t machine) {
    if (p < 4) return s.src[p];
    if (p < 8) return s.fltr[p - 4];
    if (p < 12) return s.amp[p - 8];
    if (p >= kSoundAsrFirst && p < kSoundAsrFirst + 4) return s.asr[p - kSoundAsrFirst];
    if (p >= kSoundOscFirst && p < kSoundOscFirst + 4) return s.osc[p - kSoundOscFirst];
    if (p >= kSoundScnFirst && p < kSoundScnFirst + 4) {
        // FM4's OPS knobs and the VAs' ANLG are their own numbers: left out is SIN and no
        // accent lift, or no drift.
        if (machine == uint8_t(MachineId::fm) || machine_reads_drift(machine) ||
            machine_reads_air(machine)) {
            return s.scn[p - kSoundScnFirst];
        }
        const bool scans = s.scn[0] != 0 || s.scn[1] != 0 || s.scn[2] != 0 || s.scn[3] != 0;
        return scans ? s.scn[p - kSoundScnFirst] : kKitScnDefault[p - kSoundScnFirst];
    }
    return 0;
}

}  // namespace

bool sound_preset_apply(uint8_t machine, int index, uint8_t *params) {
    const SoundPreset *s = sound_preset(machine, index);
    if (s == nullptr || params == nullptr) return false;
    const uint64_t mask = sound_preset_writes(machine);
    for (int p = 0; p < kKitParams; p++) {
        if ((mask >> p) & 1u) params[p] = value_of(*s, p, machine);
    }
    return true;
}

bool sound_preset_matches(uint8_t machine, int index, const uint8_t *params) {
    const SoundPreset *s = sound_preset(machine, index);
    if (s == nullptr || params == nullptr) return false;
    const uint64_t mask = sound_preset_writes(machine);
    for (int p = 0; p < kKitParams; p++) {
        if (((mask >> p) & 1u) && params[p] != value_of(*s, p, machine)) return false;
    }
    return true;
}

bool machine_defaults_apply(uint8_t machine, uint8_t *params) {
    if (params == nullptr) return false;
    if (machine == uint8_t(MachineId::sample)) {
        // PIT unity, STA 0, LEN all, SLC 1; drive off, filter open, no resonance, mode OFF;
        // no attack, DEC hold, forward one-shot, the factory LOOP track's level. STA, LEN, SLC
        // and DEC agree with the browser's pick (kSamplePickResets; tests/test_sounds.cpp).
        static constexpr uint8_t kSample[12] = {64, 0, 127, 0, 0, 127, 0, 0, 0, 127, 0, 100};
        for (int p = 0; p < 12; p++) params[p] = kSample[p];
        // And the ASR page it reads, SUS 0 and REL 0: the one-shot it always was.
        for (int p = 0; p < 4; p++) params[kSoundAsrFirst + p] = 0;
        return true;
    }
    const SoundPreset *s = sound_preset(machine, 0);
    if (s == nullptr) return false;
    for (int p = 0; p < 12; p++) params[p] = value_of(*s, p, machine);
    if (machine_has_asr_page(machine)) {
        for (int p = 0; p < 4; p++) params[kSoundAsrFirst + p] = s->asr[p];
        if (machine_has_osc_page(machine)) {
            for (int p = 0; p < 4; p++) params[kSoundOscFirst + p] = s->osc[p];
        }
    }
    if (machine_has_scn_page(machine)) {
        for (int p = 0; p < 4; p++) params[kSoundScnFirst + p] = value_of(*s, kSoundScnFirst + p, machine);
    }
    return true;
}

}  // namespace strata
