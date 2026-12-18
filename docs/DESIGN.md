# Spacez: design record

Spacez recreates the twelve reverb algorithms of the Eventide Space pedal for standalone MPCs. Phase 1 (this document)
is the sound and the controls. The 3D skin (0.2.0) is recorded under "Face" at the end.

Name "Spacez" is a proposal (unconfirmed by the user). uid `Spcz`, slug `spacez`, effect. Not affiliated with Eventide.

## Sources (2026-12-18)

* Eventide H9000 manual, appendix "94 - Space" (the Space algorithms as documented by Eventide, with every control of each
  algorithm in knob order): https://cdn.eventideaudio.com/manuals/h9000/2.0/content/appendix/algorithms/94_Space.html
  This is the main specification. Each algorithm has exactly ten controls, matching the pedal's ten knobs.
* Eventide Space user guide (manualslib.com/manual/910194): blocked by a bot check, so not read; nothing was scraped past
  it. The pedal panel (photo supplied by the user): Mix, Decay, Size, Delay, Low, High in the top row, then Knob, FxMix,
  Contour; the lower knobs change meaning per algorithm. Our reading: the ten knobs are the ten H9000 controls in the
  H9000's order, so slots 1-6 are Mix, Decay, Size, Delay/Predelay, Low, High in nearly every algorithm.
* Sound On Sound review, H9 algorithm guide (confirm the 12 names).

Algorithms (pedal order is not confirmed; we use the H9000 order): Hall, Room, Plate, Spring, DualVerb, Reverse Reverb,
ModEchoVerb, Blackhole, MangledVerb, TremoloVerb, DynaVerb, Shimmer.

## What was and was not available (honest)

Tone3000 checked 2026-12-18 (searches: eventide, eventide space, blackhole, h8000, shimmer, spring reverb, plate reverb):

* **No capture of the Eventide Space itself.** None is possible for the whole pedal: its reverbs are modulated and its
  Shimmer, Reverse and Tremolo algorithms are time-varying or make new notes (a capture records only the linear,
  time-invariant part).
* **EVENTIDE H8000 REVERB IRS** by pasttofuture (https://www.tone3000.com/tones/eventide-h8000-reverb-irs-56681), IR,
  2 files ("6th Dimension", "Monolith_TAPE"), licence **T3K** (use in software, never redistribute the file). The Space's
  ModEchoVerb and Blackhole come from the H8000 ("H8000 classic"), so these are the best reference for Blackhole's
  size, tail density and tone. Same creator also has "BOSS RX 100 SPRING REVERB IRS".
* Spring and plate reference IRs exist (Fender Spring Reverb Tank, Deluxe Reverb Tank 4AB3C1B, Fender Twin Stereo Spring,
  Plate Reverb 1964, Alesis Microverb III plates, Yamaha SPX990), none of them the Space.
* **Nothing was downloaded**: the handbook needs the user's OK first (file, site, size). With it, the IRs are used on this
  PC only, as a measurement to voice against (decay time, spectral tilt, echo density), never shipped or copied.

How an IR is used here: render the same burst through Spacez and compare RT60 per band, early/late energy and spectral
tilt. It cannot fix modulation, pitch shifting, dynamics or tremolo, which come from the manual.

## Plan

One engine, one algorithm running at a time (a short crossfade when it changes), ten controls shared by all.

Parameter order (permanent once released): 0 Level, 1 Algorithm, 2 Mix, 3 Decay, 4 Size, 5 Delay, 6 Low, 7 High,
8..11 Knob 7..10, 12 Freeze, 13 Active. Controls are 0..100; each algorithm gives the ten knobs its own meaning, and the
value text shows it (for example "Wobble 40%"). Program 0 value is Level, harmless.

| # | Algorithm | Model |
|---|---|---|
| 1 | Hall | 8-line FDN with a 3-band decay (crossovers 300 Hz and 1.5 kHz), band levels, modulation |
| 2 | Room | early-reflection taps plus a small FDN, diffusion, shelving EQ with a movable high corner |
| 3 | Plate | Dattorro plate tank, size, low/high damping, transducer distance, diffusion, tone |
| 4 | Spring | 1-3 dispersive spring lines (allpass chirp chain), tension, damping, resonance, tube-style tremolo before the reverb |
| 5 | DualVerb | two FDN reverbs (A, B) with their own decay, pre-delay and tone, mixed |
| 6 | Reverse Reverb | true reverse swell of the last window, forward reverb behind it, feedback, late dry |
| 7 | ModEchoVerb | infinite reverb into a feedback echo, swept / flanged / chorused |
| 8 | Blackhole | very large FDN, regular or inverse decay, feedback around everything |
| 9 | MangledVerb | stereo FDN into two kinds of distortion, wobble detune |
| 10 | TremoloVerb | big reverb behind a tremolo: 10 shapes incl. envelope follower and ADSR |
| 11 | DynaVerb | reverb with an Omnipressor-style dynamics section (gate to dynamic reversal), sidechain mix |
| 12 | Shimmer | FDN with two pitch shifters in the feedback path, three band decays, pitch freeze |

Realtime: everything allocated in the constructor (sized for 96 kHz), no host calls from any thread, prepare/reset deferred
to the audio thread (crash-hardened shell of Netherworld). Control step every 32 samples.

Known simplifications (Phase 1): the HotSwitch (ramp to a second set of knob positions), tempo mode / Tap, expression
pedal, presets in the pedal's sense and MIDI are not implemented. The Knob FX map uses Mix / Decay / Size and
SHIFT Algorithm / Delay / High. Freeze works on the FDN algorithms, Plate and Spring; Reverse ignores it.

## Validation

`tests/dsp_test.cpp`: every algorithm renders finite and bounded; RT60 follows Decay; INF stays alive and Freeze holds;
no input gives silence; wet level matched across algorithms (level-match house rule); CPU per algorithm; algorithm switch
click-free. Then `python tools/build.py`, host_sim, and (with the user's OK) listening on the Key 61.

## Face (0.2.0, 2026-12-18)

Skin only: `src/` untouched, parameters and their order unchanged. Route: handbook `pedal-3d-process.md` (Blender plate +
live parts + control deck), copied from Chirpz 0.2.0's toolchain. Reference: `briefs/Spacez-ref/photo_front.jpg` and
`photo_angle.jpg` (both cut from the screenshot the user supplied; small, about 220 px wide, so fine detail was read as
far as it goes and no further). Compare sheet: `briefs/Spacez-ref/compare.png` (`face_compare.py`).

| Part | Real pedal (photo) | Ours |
|---|---|---|
| Enclosure | wide landscape box, grey cast chassis lip, black brushed top plate | the same: 7.5 x 4.8 in model, grey cast material, black brushed plate with the print projected on it |
| Back row | six black knobs, white line pointers; white arcs round five of them, none round Mix | the same six (Mix, Decay, Size, Delay, Low, High), arcs round five, "EQ" between Low and High |
| Front row | a pointerless encoder, then four knobs staggered between the back row's | the same; the encoder picks the algorithm (a white dot steps round its cup), the knobs are Knob 7 to 10 |
| Knob caps | straight-sided soft black caps | ribbed soft-black geometry, pointer drawn live in the plate's perspective |
| Display | full-width smoked lens, red slanted characters | smoked lens, a 12-character slanted red dot matrix, one film-strip frame per algorithm, warped onto the lens |
| Footswitches | three chrome switches: Active, a hot switch, tap | three chrome switches: Active, Freeze, Next (next algorithm) |
| Lamps | lit lamp by Active, one by each other switch, three small status lamps | Active (orange-red) and Freeze (green) only: no lamp without a job |
| Lettering | small white title-case sans, thin underlines and arrows by the switches | Barlow Semi Condensed SemiBold, larger than the real print so it reads at screen size, same underlines and arrows |
| Maker's logo | bold white logo between the first two switches | the Greasy.wtf mark (`gc_mark`), white, same place |
| Product name | thin capitals with a bar-less A | SPACEZ in thin capitals (Montserrat Regular with a light stroke; Light vanished at screen size), our own bar-less A |
| Extras | six jacks along the back | not visible from our camera; modelled, hidden behind the box |

Our spin (one idea): the wordmark's A has no crossbar; a little ringed record-planet floats where the bar would be.
The deck repeats the pedal's own materials (cast frame, brushed plate, the red hairline, value windows made of the
display's lens), so it reads as a second unit of the same make.

Q-Links: the pedal is built in rows, the family rule is vertical columns of four, and the real knob rows do not stack
into fours. So, as the 3D process says, the pedal keeps its real layout and the deck carries the columns: REVERB (Mix,
Decay, Size, Delay), CHARACTER (Knob 7 to 10), TONE + OUTPUT (Low, High, Level, Algorithm). A thumbnail of the pedal
over each column lights the knobs it turns. Freeze and Active are the footswitches (touch), not on a Q-Link on this
page; Program Mode maps them in a fourth column.

Value text: the plugin's display text already carries the knob's current name, so the deck needs no per-algorithm
labels. The windows are 198 px wide with 22 px text; the longest text ("Gravity Regular 100%", about 202 px) is a few
pixels over and is squeezed or clipped at the very ends on the device (unverified which).

Unverified on hardware: everything (installed on the Key 61 on 2026-12-18, app restarted, not yet seen). In particular the Next footswitch, which is twelve stacked radio
buttons, each shown by `IndexedEnabling` for one algorithm and picking the next one; the pieces are documented and used
elsewhere in the family, the combination is new here.

What still differs from the real pedal, and why: no tap tempo, hot switch or small status lamps (not implemented in
the DSP, so not drawn); the display is a dot matrix with slightly tall dots, slanted (the photo is too small to say how the real
characters are built); the face lettering is larger; the camera is a three-quarter view, so the arcs' tops are hidden behind the knobs.

Review round (2026-12-18, a second pair of eyes on the finished previews, read-only). Fixed: the knob pointers had a
second short line at the cap's side that read as a hook at low settings (now one straight line); "Algorithm" and "EQ"
were small and grey (now white, "Algorithm" at the full label size); the wordmark was too thin (Light to Regular, a
bigger planet); the Freeze lamp sat on its label (moved right); the deck's little pedal maps touched the Q-Link frames
(smaller, moved up); a diagonal reflection in the value windows read as a fault (removed). Left as they are, on
purpose: Mix without an arc and the encoder under it (that is the real pedal), the deep front wall of the box (the
three-quarter camera), the long value texts (they come from the plugin; changing them is a `src/` change).

Checks on the final skin: `build_all.py` clean (DSP tests, validator 0 errors / 0 warnings, host_sim 19 passed,
preset report PASS, `logo_check` PASS), `preview_ui.py` 0 problems, `desktop_all.py Spacez --snap` 1 tab drawn with no
snapshot problems, compare sheet looked at against the front photo.

Found while skinning, not changed (it is `src/`): the plugin's display text already ends in the unit ("35%",
"+0 dB") and the parameters also carry a unit label, so a host that appends the label shows it twice ("35% %"). The
MPC does not append it (docs/host-contract.md); desktop hosts and the SDK's `preview_ui.py` do.
