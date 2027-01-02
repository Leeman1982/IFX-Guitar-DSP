# Drag-and-drop flashing (WeAct STM32F405RGT6)

## Every time
1. Plug in USB-C and **tap NR twice**, about as fast as a double-click. A drive called **PEDAL** appears.
2. Drag one `.uf2` file onto it. The board restarts with the new firmware and the drive disappears.

| File | What it is |
|------|------------|
| `blinky-test.uf2` | LED test: 1 Hz blink. Try this first. |
| `ninja-warrior.uf2` | Ninja Warrior: drives, amps, cabinets and effects, stereo out |
| `80s-clean-factory.uf2` | 80s Clean Factory: compressor, chorus, delay, reverb, stereo out |
| `chorus-factory.uf2` | Chorus Factory: twelve chorus units, stereo out |
| `zombiss-multi-effect.uf2` | the ZombiSS effects chain |

No drivers, no Python. Saved settings are kept.

Other ways to get the drive: hold **KEY** while powering on or resetting (on the Chorus Factory,
Clean Factory and Ninja Warrior, the footswitch works too).

## Once per board: install the drive
The chip's built-in loader cannot show a drive, so the board needs this one time:
1. Hold **B0**, tap **NR**, release **B0**.
2. Write `INSTALL-ONCE.hex` with STM32CubeProgrammer (choose *USB*, *Connect*, open the file, *Download*).
   Or: `python3 tools/pedalflash/pedalflash.py flash firmware/STM32F405_WeAct/drag_and_drop/INSTALL-ONCE.bin --board weact-f405 --method dfu`
3. Tap NR. The PEDAL drive appears, because no firmware is installed yet.

This replaces whatever was on the board.

## If something goes wrong
- **No drive:** tap faster or slower; the second tap must come within half a second. Check that the
  cable carries data.
- **"Drive was removed" or a copy error at the very end:** the board restarts as soon as it has the
  last block. If the new firmware runs, ignore it.
- **Nothing works:** repeat the one-time install. B0 + NR is in the chip's ROM and cannot be erased.

`python3 update.py` rebuilds these files from source.
