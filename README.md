# Spacez

![Spacez](docs/screenshots/spacez.png)

A 12-algorithm reverb effect for Akai MPC standalone hardware, by GreasyCratez. Inspired by the multi-algorithm
"Space" style of reverb pedal (not affiliated with or endorsed by its maker; no code, samples or captures of it are used).

**Status 0.2.2.** Sound and parameters are those of 0.1.0; 0.2.0 added the pedal skin; 0.2.1 level-matches three
programs. DSP-tested, validator 0 errors / 0 warnings, host_sim PASS, preset report PASS. Tested on an MPC Key 61
(MPC OS 3.11.0.12), see `tested.json`. Not implemented: a BENT (circuit-bent) page, tap tempo, the hot switch.

## Look (0.2.0)
One page, **PEDAL**. Top left, the pedal as a 3D object: a wide grey cast chassis, a black brushed top plate, six knobs
along the back (Mix, Decay, Size, Delay, Low, High, with the white scale arcs), the algorithm encoder and four more
knobs (Knob 7 to 10) staggered under them, a red dot-matrix display right across, and three chrome footswitches. The
Greasy.wtf mark and the SPACEZ wordmark (a small ringed record-planet in its A) sit between the footswitches.

Live on the pedal: every knob's pointer, the encoder's dot, the display (the algorithm's name), the Active and Freeze
lamps, and the footswitches: **Active**, **Freeze** and **Next** (steps to the next algorithm, round and round).
Under the pedal: the twelve algorithms as keys, one tap each.

**Q-Links** are on the CONTROL DECK on the right, three vertical columns of four, read top to bottom:

| Column | Top to bottom | On the pedal |
|---|---|---|
| REVERB | Mix, Decay, Size, Delay | the first four knobs of the back row |
| CHARACTER | Knob 7, Knob 8, Knob 9, Knob 10 | the four knobs of the front row |
| TONE + OUTPUT | Low, High, Level, Algorithm | the EQ pair, our output level, the encoder |

A little map of the pedal over each column lights the knobs that column turns. Each red window shows the plugin's own
text, which names what the knob does in the current algorithm ("Gravity Inverse 40%", "Wobble 30%"). Touching any knob
on the pedal puts its column on the Q-Links. Freeze and Active are touch only (the footswitches); they stay ordinary
parameters, so they can be automated or put on a pad.

Ours, not on the real pedal: the Level knob, the algorithm keys, Next in place of tap tempo, Freeze in place of the
hot switch. Left out: tap tempo, the hot switch, the three small status lamps.

The pedal picture is baked once in Blender (`tools/render_pedal.py`, print from `tools/face_paint.py`, positions in
`tools/face_geom.py`) and checked in as `tools/chassis/`; `tools/make_skin.py` draws everything else with Pillow.

## Algorithms (Algorithm parameter)
Hall, Room, Plate, Spring, Dual, Reverse, ModEcho, Abyss, Mangle, TremVerb, Dynamic, Shimmer.
Each has 10 knobs: Mix (always) plus Decay, Size, Delay, Low, High, Knob 7-10, whose meaning (and on-screen text)
follows the algorithm. Decay at the top = infinite hold. Freeze holds the tail. Algorithm switches crossfade (60 ms).

## Knob FX (MPC Sample, firmware 1.4.0+)
Knobs: Mix / Decay / Size. SHIFT + knobs: Algo / Delay / High.

## Accuracy
Built from the published description of each algorithm, not from a capture of the pedal (time-varying algorithms
cannot be captured). Not implemented: HotSwitch, Tap, tempo sync, expression, MIDI. See docs/DESIGN.md.

## CPU
About 0.3-1 % of real time per algorithm on a PC (host_sim average 0.49 %); estimate 2-6 % of one MPC core.

## Install
MPC OS 3.10.1+, with External plugins enabled (Preferences > Enhancements (Beta) > Enable Enhancements and External
Plugin Support). Copy the `GreasyCratez - VST - Spacez` folder into a `VST2 Plugins` folder on a drive.

## Build
`python tools/build_all.py` (DSP tests, native build, skin and previews in `docs/skin-preview/`, logo check, LED glow,
arm32/arm64, host_sim, preset report, zip). Needs Pillow and numpy; Blender only to re-bake the pedal picture:
`python tools/face_paint.py`, then `blender -b -P tools/render_pedal.py` (add `-- --draft` for a quick look).

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT (see LICENSE). Code, DSP and art are our own; nothing from the original pedal is included. Fonts are under the SIL
Open Font License (see `tools/fonts/`).

## Changes

* **0.2.2** (2027-01-01): skin only. The pedal and its panels lie on a butcher-block desk.
* **0.2.1** (2026-12-18): first public release. Three programs level-matched against bypass (Mangle, Cathedral,
  Fifths Above, each +4.5 to +5.8 dB over bypass before, now trimmed with Level); the engine is unchanged.
