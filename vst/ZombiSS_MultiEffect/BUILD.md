# ZOMBI SS Multi-Effect 2.x — build & test

Plain C++17, no VST3 SDK beyond Steinberg's MIT-licensed `pluginterfaces` headers (vendored in `vendor/`). No external libraries.

## Build

Windows VST3 (with the custom editor), cross-compiled from Linux or built in an MSYS2 MinGW64 shell:

```sh
make -j8 CXX=x86_64-w64-mingw32-g++-posix        # cross from Linux
make -j8 CXX=g++                                 # inside MSYS2 MinGW64
```

Native Linux build (DSP only, DAW's generic editor — `createView` returns null):

```sh
make -j8
```

Output: `build/<target>/ZombiSS_MultiEffect.vst3/`.

## Test

```sh
make host && build/x86_64-linux-gnu/vsthost build/x86_64-linux-gnu/ZombiSS_MultiEffect.vst3/Contents/x86_64-linux/ZombiSS_MultiEffect.so
make tools && python3 tools/dsp_tests.py build/x86_64-linux-gnu/render /tmp/zt
make uitest
# optional: host checks with a real capture loaded in the NAM slot
build/x86_64-linux-gnu/vsthost <plugin.so> path/to/model.nam
```

- `tests/vsthost.cpp` — minimal VST3 host: loads the module via `GetPluginFactory`, checks classes, bus negotiation, 32/64-bit processing at block sizes 1…4096 (must be bit-identical), sample-accurate automation, latency-aligned bypass, the input-peak output parameter, gate silence, parameter metadata/string round trips, processor→controller state and garbage-state rejection. On Windows it also opens the editor in a real window and rescales it.
- `tools/dsp_tests.py` — aliasing (Blackman-Harris, inharmonic energy), latency by impulse onset at 44.1–192 kHz, gate floor, bypass, CPU, stability.
- `tools/render.cpp` — offline WAV renderer: `render in.wav out.wav "Amp Gain=8" "Delay On=1" ...` (parameter titles from `src/Params.hpp`, plain values).
- `tools/make_di.py`, `tools/make_test_cab.py`, `tools/analyze.py` — synthetic DI riff, approximate 4x12 V30 minimum-phase IR, tonal-balance report. These are for regression only: tune by ear with a real DI and a real IR.
- `tests/ui_test.cpp` — headless editor-scene checks: every control reachable at its own position, LOAD/EJECT fire on release only, switches toggle with a full edit gesture, NAM display repaints.
- `tools/nam_parity.cpp` — runs a .nam file on raw float32 audio (`nam_parity model.nam in.f32 out.f32 [size] [block] [hostRate]`), prints CPU; used to compare against NeuralAmpModelerCore.
- `tools/render.cpp` also takes `nam=model.nam` and `align=1` (remove reported latency).
- `tools/ui_snapshot.cpp` — renders the editor offscreen to PPM (`ui_snapshot out.ppm [scale] [mouseX mouseY [ctlIndex dragDy]]`).
- `tools/make_font.py` — regenerates `src/ui/FontData.inc` from TTFs (Inter, JetBrains Mono; both SIL OFL).

## Layout

| Path | What |
|---|---|
| `src/dsp/Oversampler.hpp` | Polyphase IIR half-band up/down (HIIR design), 8x ≤52 kHz, 4x ≤104 kHz, 2x ≤208 kHz, none above |
| `src/dsp/Filters.hpp` | TPT one-pole, Simper SVF, Marshall TMB tone stack (bilinear, double), smoothers |
| `src/dsp/Rig.hpp` | Gate, Screamer, Amp, GraphicEq, Chorus, Delay and the chain; ≤32-sample sub-blocks |
| `src/dsp/Nam.hpp` | .nam loader (locale-free JSON), WaveNet A1/A2 + SlimmableContainer, SSE conv kernels, windowed-sinc resampler for non-48k hosts |
| `src/Processor.cpp` | VST3 component/processor: buses, sample-accurate parameter queues, state, latency, tail, meter |
| `src/Controller.hpp` | Edit controller, parameter metadata |
| `src/Editor.cpp` | Win32 view (SetDIBitsToDevice, HiDPI via IPlugViewContentScaleSupport) |
| `src/ui/` | Software rasteriser: SDF shapes, procedural floor/props, SAT-filtered font atlas, the pedal scene |

Only nonlinear stages (screamer, amp) run oversampled; gate detection, EQ, chorus and delay run at host rate. The gate detects on the DI and applies gain after the amp, so it cuts amp hiss without chopping the attack.

## Relationship to the RP2350 firmware

1.0 compiled `firmware/ZombiSS_MultiEffect` directly. 2.0 does not: every effect is new, so the plug-in is no longer a sample-accurate model of the pedal. Porting the 2.0 DSP back to the RP2350 is possible in principle, but the 8x oversampled amp is the expensive part and would need cutting down for a Cortex-M33 at 150 MHz.

State format: magic `ZSS2`, version 1, count, then normalized floats. Unknown extra values are ignored and missing ones take defaults. 2.1 appends an optional trailer: `NAMP` magic, uint32 length, UTF-8 path of the loaded .nam file.

## NAM slot

Models are loaded off the audio thread (in the processor's `IConnectionPoint::notify`, which the editor triggers) and handed to the audio thread through an atomic pointer; the swap happens under a ~10 ms mute. The old model is freed on the next non-audio call. Latency: 0 at the model's own rate (48 kHz for almost all captures), otherwise resampler group delay + one FIFO block, reported with `restartComponent(kLatencyChanged)`. The output was compared with NeuralAmpModelerCore on 19 captures (Lite and Full) and agrees to about 1e-5 relative after warm-up.
