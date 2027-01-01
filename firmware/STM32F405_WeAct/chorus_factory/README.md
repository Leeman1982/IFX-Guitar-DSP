# Chorus Factory

Twelve classic chorus units (32 modes) in one pedal, for the WeAct STM32F405RGT6 core board.
Mono guitar in, stereo out.

**Flash it:** double-tap **NR** (or hold the footswitch while powering on) and drag
[`chorus-factory.uf2`](../drag_and_drop/) onto the PEDAL drive. New board? Do the one-time install in
[that folder's README](../drag_and_drop/README.md) first.

Changed the code? `python3 tools/pedalflash/pedalflash.py go firmware/STM32F405_WeAct/chorus_factory`

**Status:** tested on the PC and on an emulated STM32F405. **Not yet run on real hardware.**

## How close is each unit?

- **Measured / schematic:** the numbers come from a service schematic or a published measurement.
- **Partly:** the topology and some numbers are sourced, the rest is estimated.
- **Estimated:** right kind of circuit, but the numbers are my judgement. Tune these by ear.

| # | Unit | Modes | BBDs | Accuracy | What is estimated |
|---|------|-------|------|----------|-------------------|
| 1 | Boss CE-1 | Chorus, Vibrato | MN3002 | Measured / schematic | filter before the BBD; how the sweep follows the LFO |
| 2 | Boss CE-2 | CE-2, CE-2B | MN3007 | Measured / schematic | clock range at full depth |
| 3 | Roland Dimension D | 1, 2, 3, 4 | 2 x MN3007 | Measured / schematic | compander detail |
| 4 | Roland JC-120 | Chorus, Vibrato | MN3002 | Estimated | rate, depth and filters (borrowed from the CE-1) |
| 5 | Roland Juno | 60: I, II, I+II; 6: I, II, I+II; JX-3P | 2 x MN3009 | Measured / schematic | Juno-6 and JX-3P delay range |
| 6 | EHX Small Clone | Deep, Shallow | MN3007 | Partly | rate range, shallow depth, filters |
| 7 | TC Electronic SCF | Chorus, Pitch, Flange | MN3007 (assumed) | Partly | delay window per mode, filters |
| 8 | Arion SCH-1 | Stereo, Wet only | MN3207 | Partly | delay window, filters, stereo polarity |
| 9 | Dytronics Tri Stereo Chorus | Preset, Manual | 3 x MN3007 | Partly | delays, depths, panning |
| 10 | Roland RS-202 | Ensemble, Fast | 3 x MN3002 | Partly | delays, depths, panning (original is mono) |
| 11 | Roland RS-505 | RS-505, RS-09 | 4 x SAD512D | Partly | delays, depths |
| 12 | Shin-ei Uni-Vibe | Chorus, Vibrato | none | Estimated | capacitor, photocell and lamp values from memory |

The Uni-Vibe is a phaser, not a chorus. It is here because it was sold with a "chorus" switch.
`cf_models.c` tags every number `[SCH]`, `[PUB]` or `[EST]`.

## Stereo

- **Stereo originals** keep their own wiring. CE-1 and JC-120: dry left, wet right. Dimension D,
  Juno, SCF, Tri Stereo and RS-505: each as in the hardware.
- **Mono originals** (CE-2, Small Clone, SCH-1, Uni-Vibe) use the Boss CE-3 wiring: left = dry + wet,
  right = dry - wet.
- **If you sum dry + wet and dry - wet to mono, the chorus cancels.** Going into one amp or a mono
  mixer, set *Output* to MONO.
- Juno I+II and the vibrato modes are mono, as on the originals.

## Wiring

Full picture: [wiring.png](../wiring/wiring.png). It is drawn for the 80s Clean Factory; this pedal is
wired the same, without the tap switch.

| F405 pin | Goes to |
|----------|---------|
| PB12 | PCM1808 LRC, PCM5102 LCK |
| PB13 | PCM1808 BCK, PCM5102 BCK |
| PB14 | PCM1808 OUT |
| PB15 | PCM5102 DIN |
| PC6 | PCM1808 SCK |
| PC7 | PCM5102 XSMT |
| PB6 / PB7 | OLED SCL / SDA (optional) |
| PC0 / PC1 / PC2 | encoder A / B / push, to GND (optional; swap A and B if it runs backwards) |
| PC3 | footswitch to GND (optional) |
| PA8 | status LED through ~1k to GND (optional) |

- PCM1808 FMT, MD0 and MD1 to GND; PCM5102 SCK to GND; guitar through a buffer into PCM1808 LIN.
- PCM5102 left and right are the stereo outputs.
- Pots are optional: put `CF_POTS=1` in `pedalflash.json` and wire PA0-PA3 as Rate, Depth, Effect,
  Level. Leave it at 0 without pots, because floating pins would move the settings.

## Controls

| Control | Tap | Hold |
|---------|-----|------|
| KEY (on the board) | next unit | bypass |
| Footswitch | bypass | next unit |
| Encoder push | edit / done | stock settings for this mode |

- **Fixed-rate units** (Dimension D, Juno, JC-120 chorus, Tri Stereo preset, RS-202, RS-505): Rate and
  Depth at **5.0 are exactly stock**. Rate trims from 1/4x to 4x, Depth from 0 to 2x.
- **Units with real knobs:** 0 to 10 covers the original's range.
- **Effect** 5.0 is the original's wet level.
- **Hiss** adds BBD noise. 0 is silent, 100 % is roughly datasheet level.
- Each unit remembers its own settings. They are saved 3 seconds after the last change.
- The board LED flickers fast if the DSP ever misses a block.

## How it works

- **Real bucket brigade.** Each BBD has its true number of buckets and a clock that runs between the
  audio samples. The LFO moves only the clock, so pitch bend and aliasing come out by themselves.
  The method is Holters and Parker's (below).
- **Filters from component values.** `tools/chorus_factory/design.py` turns resistor and capacitor
  values into `cf_tables.c`.
- **Dimension D mix**, read off its schematic: `out = dry + bass lift + other side's wet - own wet`,
  with a separate high-pass on each wet path. Mode 4 lowers the own-side wet by 10 dB.
- **Bucket overload:** loud signals distort softly in the BBD. In the CE-2 the treble boost before the
  BBD makes bright, loud playing distort first.
- **CPU limit:** very deep settings are reduced slightly to keep the total BBD clock rate in budget.

## Tests

```
python3 tools/chorus_factory/test.py          # 79 checks; needs gcc, numpy, scipy
python3 tools/chorus_factory/m4.py [--max]    # needs qemu-system-arm and pedalflash's compiler
python3 tools/chorus_factory/demo.py out [guitar.wav]      # hear every mode
```

- `test.py` measures delay sweep, LFO rate and frequency response **from the audio** and compares
  them with the hardware figures. Response matches the circuits within 0.1 dB from 200 Hz to 8 kHz
  for the nine units where a fixed response can be measured (not the two with companders, nor the
  Uni-Vibe).
- `m4.py` runs the engine on an emulated STM32F405. The audio matches the PC build to about 1e-5.
- CPU load from `m4.py`: 7-55 % at default settings, 62 % worst case. This excludes flash wait
  states, so real hardware will read somewhat higher. The OLED shows the true figure.

## Sources

- Roland SDD-320 service notes, 30 Oct 1979 (schematic).
- [coral-ensemble](https://github.com/dataforte-audio/coral-ensemble): CE-1 and CE-2 figures quoted from
  the Boss service notes. Facts only; none of its GPL code is used.
- [Florian Anwander](https://www.florian-anwander.de/roland_string_choruses/): Dimension D, Juno, JX-3P,
  RS-202, RS-505 and RS-09 modulation data.
- [Juno-60 chorus analysis](https://github.com/pendragon-andyh/Juno60) by Andy Harman.
- M. Holters, J. Parker, *A Combined Model for a Bucket Brigade Device and its Input and Output
  Filters*, DAFx-18, with its Juno-60 filter values.
- C. Raffel, J. Smith, *Practical Modeling of Bucket-Brigade Device Circuits*, DAFx-10.
- [TC Electronic SCF manual](https://www.manualsdir.com/manuals/280364/tc-electronic-scf-stereo-chorus-flanger.html?page=10).

Product names belong to their owners and only say which unit each model imitates.
