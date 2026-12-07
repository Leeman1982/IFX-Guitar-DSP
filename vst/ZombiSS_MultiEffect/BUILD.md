# ZOMBI SS Multi-Effect

The Windows x64 VST3 exposes the RP2350 firmware's 35 effect controls, six switches, master volume and a DAW bypass. Each plug-in instance owns its own DSP state. Automation uses discrete encoder positions and applies changes at the sample offsets supplied by the host. DAW sessions store the control positions. Filter state and previously played echoes live in memory while processing.

## Rebuild on Windows

The supplied plug-in is ready to use. For development, use a 64-bit MSYS2 UCRT64 shell with GNU Make and the MinGW-w64 C and C++ compilers. After extracting this source archive, open that shell in the directory containing the Makefile.

```sh
pacman -S --needed make mingw-w64-ucrt-x86_64-gcc
make -j4 CC=gcc CXX=g++
make verify-host CC=gcc CXX=g++
```

The bundle is under `build/<compiler-target>/ZombiSS_MultiEffect.vst3`. Its module and the optional test executable can be exercised together.

```sh
target=$(gcc -dumpmachine)
cd "build/$target"
./verify.exe ZombiSS_MultiEffect.vst3/Contents/x86_64-win/ZombiSS_MultiEffect.vst3
```

The distributed build uses the x64 MinGW-w64 GCC 14 POSIX toolchain and its standard MSVCRT target. UCRT64 selects a different C library. Small differences in transcendental functions across C libraries or processor targets are possible. Compile with ordinary IEEE float semantics. The Makefile disables fast math and floating-point contraction.

## Firmware and interface provenance

- `dsp/` contains the byte-for-byte C sources and headers from `firmware/ZombiSS_MultiEffect` at commit `1e05f4977d2fe9f0ce027c055dbe5630383a7371` of Leeman1982/IFX-Guitar-DSP. The firmware licence credits pms67. SOURCE-SHA256.txt covers each C source and header.
- `compat/pico/platform.h` removes only the Pico SRAM section attribute.
- `vendor/pluginterfaces/` contains the official Steinberg VST3 interfaces at commit `4f547e8e102b47de4a8b8aaf343c73b700786372`. Their MIT licence accompanies the headers.
- `src/Engine.hpp` contains the digital I/O conversion, the host-rate adapter and parameter mapping. The direct 48 kHz path calls the firmware's EffectChain_Process once per input sample.
- `src/Processor.cpp` handles the VST3 buses, automation, bypass, latency and state. `Controller.hpp`, `Editor.cpp` and `Factory.cpp` provide the control surface and VST3 module interface.
- `tests/verify.cpp` loads the module as a host and compares its output with a separately linked firmware reference. It also exercises session recall, latency, routing and control changes. The Windows test opens and operates the editor.

A Linux x86-64 development build can be produced with GNU Make, GCC and G++. It uses the DAW's generic parameter editor. Run `make -j4 all verify-host`, then pass the compiled .so to the verify executable under build/x86_64-linux-gnu.

[Original firmware](https://github.com/Leeman1982/IFX-Guitar-DSP/tree/1e05f4977d2fe9f0ce027c055dbe5630383a7371/firmware/ZombiSS_MultiEffect)
