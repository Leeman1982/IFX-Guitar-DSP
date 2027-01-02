# 80s Clean Factory

Compressor, chorus, delay and reverb in one pedal, for the WeAct STM32F405RGT6 core board.
Mono guitar in, stereo out. Eight presets.

**Flash it:** double-tap **NR** (or hold the footswitch while powering on) and drag
[`80s-clean-factory.uf2`](../drag_and_drop/) onto the PEDAL drive. New board? Do the one-time install in
[that folder's README](../drag_and_drop/README.md) first.

Changed the code? `python3 tools/pedalflash/pedalflash.py go firmware/STM32F405_WeAct/clean_factory`

**Status:** tested on the PC and on an emulated STM32F405. Starts and shows its menu on a real board (GLASS: 59-60 % CPU).
**Its audio has not been confirmed on real hardware yet.**

## Presets

| # | Name | Compressor | Chorus | Delay | Reverb |
|---|------|-----------|--------|-------|--------|
| 1 | GLASS | Dyna Comp | CE-2 | DD-2, 380 ms | plate |
| 2 | LA SESSION | dbx 160X | Tri Stereo | dual 480 / 360 ms | hall |
| 3 | DOTTED 8TH | 1176 | off | SDE-3000, 375 ms | hall |
| 4 | JAZZ COMBO | off | JC-120 | off | room |
| 5 | FUNK SNAP | Dyna Comp | Dimension D 1 | off | room |
| 6 | DREAM HALL | dbx 160X | Dimension D 4 | ping-pong, 430 ms | long hall |
| 7 | GATED | 1176 | Dimension D 1 | off | non-linear |
| 8 | SLAP DM | Dyna Comp | off | DM-2, 130 ms | plate |

They are matched in loudness to within 1 dB and stay within 1.5 dB of the bypassed signal.

## How close is each unit?

| Section | Unit | Accuracy | Notes |
|---------|------|----------|-------|
| Comp | MXR Dyna Comp | Schematic | every part value from the schematic; transistor gain and pot taper estimated |
| Comp | dbx 160X | Published figures | RMS detector, 125 dB/s release. Attack measures 15.8 / 6.7 / 2.8 ms for 10 / 20 / 30 dB (manual: 15 / 5 / 3). Fixed at 4:1; knee width estimated |
| Comp | UREI 1176LN | Partly | FET feedback limiter at 4:1. Attack and release are fixed inside the original's range |
| Chorus | CE-2, JC-120, Dimension D, Tri Stereo, TC SCF | see the [Chorus Factory](../chorus_factory/README.md) | the same engine |
| Delay | Boss DD-2 | Published figures | 12 bits behind a compander, 40 Hz to 7 kHz |
| Delay | Roland SDE-3000 | Partly | modulation as published; treble stops near 11 kHz instead of 17 kHz |
| Delay | Boss DM-2 | Estimated | dark and saturating; no service data found. It also runs far longer than a real DM-2 |
| Delay | Ping-pong, Dual 3:4 | - | not copies of a unit |
| Reverb | Plate, Hall, Room, Nonlin | In the style of | my own algorithms, guided by the AMS RMX16 manual's descriptions. Not models of an RMX16 or Lexicon |

The source tags numbers `[SCH]`, `[PUB]` or `[EST]`.

## Wiring

Full picture, parts list and step-by-step checklist:
[wiring.png](../wiring/wiring.png), [checklist.png](../wiring/checklist.png),
[PDF of both](../wiring/wiring-and-checklist.pdf).

Pins: as the [Chorus Factory](../chorus_factory/README.md#wiring), plus an optional tap switch:

| F405 pin | Goes to |
|----------|---------|
| PC4 | tap-tempo switch to GND (optional) |
| PC5 | CONFIRM button to GND (optional) |
| PB1 | BACK button to GND (optional) |

The diagram uses a 9-pin OLED + encoder module: CON = PC5, SDA = PB7, SCL = PB6, PSH = PC2, TRA = PC0,
TRB = PC1, BAK = PB1, GND, VCC = 3V3. If the encoder runs backwards, swap TRA and TRB.

Everything except the two audio modules is optional. There is no support for pots.

## Controls

| Control | Tap | Hold |
|---------|-----|------|
| KEY (on the board) | next preset | bypass |
| Footswitch | bypass | next preset |
| Tap switch | tempo | - |
| Encoder push, main page | open the section, or change preset | section on / off; on PRESET: back to the factory preset |
| Encoder push, inside a section | edit / done | section on / off |
| CONFIRM | same as the encoder push | same |
| BACK, while editing | undo this edit | same as tap |
| BACK, otherwise | back to the main page, then to its top line | same as tap |

- **A control does nothing?** Hold KEY for 3 seconds. The input test shows every control live (0 = pressed
  or closed), counts the encoder clicks and names the last pins that moved, so a wire on the wrong pin
  shows up. Tap KEY to leave.
- Edits stay in the preset you are on, and are saved 3 seconds after the last change.
- The boot screen shows for 2.5 seconds. Sound starts at once, and any control skips it. To change
  it, edit `tools/splash/deathship.png` and run `tools/splash/make.py`.
- *Tap note* sets what the tempo means: 1/4, dotted 1/8 or 1/8.
- Delay goes up to 1190 ms, or 590 ms for ping-pong. A slower tempo is halved until it fits.
- *Decay* is the reverb time in seconds. On NONLIN it is the length of the burst.
- Bypass and preset changes do not click. In bypass the echoes and reverb ring out.
- **One amp or a mono mixer?** Set *Output* to MONO. Summing the left and right outputs yourself can
  cancel the chorus.

## Limits

- **The compressor raises hiss.** With Sustain at 10 the Dyna Comp adds almost 40 dB of gain to
  quiet signals, as the real one does. Hum and noise before the pedal come up with it.
- **Delay and reverb run at 24 kHz** to fit the chip, so echoes and reverb have no treble above
  about 11 kHz. The dry and chorus signal is full bandwidth.
- **Pick level matters.** Thresholds assume peaks around 0.2 V. Use *Sustain* to match your pickups.
- **CPU:** 31-66 % for the presets and 75 % for the heaviest combination tried, before flash wait
  states, so real hardware will read higher. The OLED shows the true figure. If the chip is ever
  overloaded, the pedal drops the reverb and shows `CPU: NO VERB` until the next change.
- All pedals share one flash sector for settings. Switching firmware keeps them, until the log fills
  up (after about 280 saves) and is cleared for the pedal you are running.

## Tests

```
python3 tools/clean_factory/test.py           # 92 checks; needs gcc, numpy
python3 tools/clean_factory/cpu.py            # needs qemu-system-arm and pedalflash's compiler
python3 tools/clean_factory/ui_test.py        # works the built firmware's controls on a virtual board
python3 tools/clean_factory/demo.py out [guitar.wav]       # hear every preset
sh tools/flash_log_test/run.sh                # settings storage
```

## Sources

- [Dyna Comp schematic](http://www.geofex.com/FX_images/dynacomp.gif), R. G. Keen, and
  [an analysis of it](https://cushychicken.github.io/ltspice-mxr-dyna-comp-compressor).
- [dbx 160X/160XT manual](https://www.manualslib.com/manual/1392726/Dbx-160xt.html?page=18).
- Universal Audio's published 1176LN specifications.
- [SDE-3000](https://www.guitarworld.com/features/roland-sde-3000-digital-delay), Guitar World.
  DD-2 bandwidth and converter figures: effectsdatabase.com and modulargrid.net.
- [AMS RMX16 manual](https://www.barryrudolph.com/recall/manuals/ams_neve_rmx_16.pdf), program descriptions.
- J. Dattorro, *Effect Design Part 1*, JAES 1997: the plate and hall tank.

Product names belong to their owners and only say which unit each model imitates.
