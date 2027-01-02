# Ninja Warrior

A complete guitar rig in one pedal, for the WeAct STM32F405RGT6 core board. Mono guitar in, stereo out.

**Gate > compressor > drive > amp > cabinet > modulation > delay > reverb**, plus a tuner. 16 presets.

**Flash it:** double-tap **NR** (or hold the footswitch while powering on) and drag
[`ninja-warrior.uf2`](../drag_and_drop/) onto the PEDAL drive. New board? Do the one-time install in
[that folder's README](../drag_and_drop/README.md) first.

**Status:** tested on the PC and on an emulated STM32F405. **Not yet run or heard on real hardware.**

## What is in it

| Section | Choices |
|---------|---------|
| Gate | threshold and release |
| Comp | Dyna Comp, dbx 160X, 1176LN |
| Drive | TS808, Klon, RAT, DS-1, Big Muff, Fuzz Face, treble booster, clean boost |
| Amp | Tweed Bass, Black Twin, AC30 TB, Plexi 1959, JCM800, SLO-100, Rectifier, 5150, Mark IIC+, Tweed Dlx, JTM45, Hiwatt |
| Cab | 4x12 V30 / Green / 75W / Dark, 2x12 Blue / US, 4x10 Tweed, 1x12 Tweed, and 4 of your own |
| Mod | CE-1, CE-2, Dimension D, Tri Stereo, TC SCF, flanger, Phase 90, Small Stone, Uni-Vibe, rotary, two tremolos |
| Delay | DD-2, SDE-3000, DM-2, ping-pong, dual, tape, reverse |
| Reverb | plate, hall, room, non-linear, spring, shimmer |

## Presets

| # | Name | Amp | # | Name | Amp |
|---|------|-----|---|------|-----|
| 1 | GLASS 84 | Black Twin | 9 | SINGING SLO | SLO-100 |
| 2 | LA SESSION | Black Twin | 10 | MUFF LEAD | Hiwatt |
| 3 | CHIME AC | AC30 TB | 11 | VIBE FUZZ | JTM45 |
| 4 | TWEED EDGE | Tweed Dlx | 12 | FUNK SNAP | Black Twin |
| 5 | PLEXI ROCK | Plexi 1959 | 13 | ROTARY SOUL | Tweed Bass |
| 6 | BRIT 800 | JCM800 | 14 | AMBIENT PAD | Black Twin |
| 7 | RECTO METAL | Rectifier | 15 | BASS SOLID | Tweed Bass |
| 8 | 5150 TIGHT | 5150 | 16 | FLAT DI | none |

Matched in loudness to within 1.5 dB. The tones were set from measurements, not by ear: expect to adjust them.

## Controls

Same hardware and [wiring](../wiring/ninja-warrior-wiring-and-checklist.pdf) as the 80s Clean Factory.

| Control | Tap | Hold |
|---------|-----|------|
| KEY (on the board) | next preset | bypass; 3 s: input test |
| Footswitch | bypass | next preset |
| Tap switch | delay tempo | tuner, or freeze the reverb while held (OUTPUT page, *Hold TAP*) |
| Encoder push or CONFIRM, main page | open the section, or change preset | section on / off; on PRESET: back to the factory preset |
| Encoder push or CONFIRM, in a section | edit / done | section on / off |
| BACK | undo the edit, or go back | same |

- Edits stay in the preset you are on and are saved 3 seconds after the last change.
- Any control leaves the tuner. It covers 60 to 1000 Hz, so not a bass's low E.
- `IN CLIP`: the input is too hot. Turn the guitar down, or lower the buffer's gain.

**Outputs**
- STEREO, or MONO for one amp or speaker.
- L CAB R AMP: left with the cabinet for a mixer or headphones, right without it for a real guitar amp.
- ST NO CAB: both sides without the cabinet.

## Your own cabinets

Open [`tools/ir_loader/ir-loader.html`](../../../tools/ir_loader/ir-loader.html) in a browser (it works
offline and sends nothing anywhere), drop up to four WAV impulse responses on it, press save, and drag the
resulting `my-cabs.uf2` onto the PEDAL drive. They appear after the built-in cabinets in the CAB menu.
Each is shortened to 1024 samples (21 ms) and matched in level. A new file replaces all four; the firmware and the
presets are not touched.

## How close is it?

| Part | Basis |
|------|-------|
| Tweed Bass, Black Twin, AC30, Plexi, JCM800, SLO, 5150 | circuit values from schematics (5F6-A, AB763, AC30 TB, 1959, 2203, SLO, 5150) |
| Tweed Dlx, Hiwatt | partly estimated |
| Rectifier, Mark IIC+, JTM45 | **values from memory, treat as "in the style of"** |
| All amps | speaker load, supply sag and several loop gains are estimated. Power stages have no blocking distortion |
| TS808, Klon, RAT, Big Muff, Fuzz Face, booster | fitted to this repo's [circuit models](../../ZombiSS_MultiEffect/BOOST_FACTORY.md): tone within 0.5 to 4.3 dB, harmonics typically within 3 dB |
| DS-1 | tone within 0.9 dB, but harmonics are off by 5 dB typically and 14 dB at worst: the least accurate drive |
| Cabinets | synthesised from typical response curves. **Not recordings of real cabinets.** Load your own for that |
| CE-1, CE-2, Dimension D, Tri Stereo, TC SCF | [Chorus Factory](../chorus_factory/README.md) filters and sweeps with a cheaper delay |
| Phase 90, Small Stone, Uni-Vibe, flanger, rotary, tremolos | published figures for the sweep ranges; lamp, JFET, resonance and rotor details estimated |
| Delays and reverbs | [80s Clean Factory](../clean_factory/README.md) types; tape, reverse, spring and shimmer are new and partly or fully my own design |

**Aliasing:** at high gain and high notes, distortion adds faint non-musical tones. A 1.2 kHz note at half gain
keeps them 45 to 93 dB down; at full gain 40 to 84 dB down. 5150, Mark IIC+, AC30 and JCM800 are the worst.

AC30 TB and Tweed Dlx have no middle control, so the menu shows `none`.

## Processor load

The engine alone needs at most 73 % of the chip (counted on the emulator). The Clean Factory needs about 7 %
more on a real board than the same model predicts, and this pedal also reads large tables from flash. So expect:

| | Estimate for the real board |
|---|---|
| Heaviest preset (AMBIENT PAD) | 69 % |
| Everything on, heaviest drive | 85 % |
| Same, in the 8 ms of a cabinet change | 91 % |

The top line shows the real figure. If it stays above 97 %, the pedal drops the reverb, then the modulation, and
shows `CPU!` until you change something, rather than breaking up.

## For developers

- `ultimate.c`: signal chain and parameters. `uf_gate/drive/amp/cab/tuner.c`: guitar side. `uf_comp/mod/echo/verb.c`: effects.
- `uf_front_tables*.c` are generated by `tools/ninja_warrior/front/design.py`.
- Tests, all in `tools/ninja_warrior/`: `test.py`, `front/test.py`, `cpu.py`, `ui_test.py`; `demo.py` renders the presets.
- After changing an amp, drive or cabinet: `level.py -w` matches the presets again.
- Flash map: firmware below 0x080C0000, your cabinets there, settings at 0x080E0000.
- The boot screen is redrawn from a film cover. Fine for your own pedal; replace it before selling any.
