# InfiniFX Guitar DSP Platform
 
 Sample code to accompany YouTube DSP tutorials.

## Tools

- `tools/pedalflash/`: choose your STM32 board, then build a CubeIDE project without the IDE
  and flash it over ST-LINK or USB DFU. See its README.
- `firmware/STM32F405_WeAct/drag_and_drop/`: ready-made files for the WeAct F405. Double-tap reset and
  drag one onto the USB drive.
- `tools/dsp_test/run.sh`: host tests for the ZombiSS delay, reverb and effect switching.
  Needs only gcc.
- `tools/chorus_factory/`: filter design, tests and demo renderer for the F405 Chorus Factory pedal
  (`firmware/STM32F405_WeAct/chorus_factory/`).
- `tools/ninja_warrior/`: table generator, tests, CPU check and demo renderer for the F405 Ninja Warrior pedal
  (`firmware/STM32F405_WeAct/ninja_warrior/`).
- `tools/ir_loader/`: offline web page that turns cabinet WAVs into a file for the PEDAL drive.
- `tools/clean_factory/`: tests, CPU check and demo renderer for the F405 80s Clean Factory pedal
  (`firmware/STM32F405_WeAct/clean_factory/`).
- `tools/splash/`: boot-screen picture for the 80s Clean Factory and its converter.
- `tools/boost_factory/`: Boost Factory validation against ngspice.
