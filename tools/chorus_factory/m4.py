#!/usr/bin/env python3
"""Cortex-M4 check: builds the engine for the F405, runs it on QEMU's STM32F405
board, compares the audio with the host build and counts CPU cycles.

  python3 m4.py [--max]   default or maximum depth; needs qemu-system-arm and pedalflash's gcc (or one on PATH)

Cycles are the executed instructions weighted with the Cortex-M4 TRM timings.
Flash wait states are NOT included: expect real hardware to be somewhat higher.
"""
import os, re, subprocess, sys, tempfile, concurrent.futures as cf_
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, HERE + "/../pedalflash"]
import pedalflash, cflib
W = HERE + "/../../firmware/STM32F405_WeAct"; SRC = W + "/chorus_factory"
GCC = str(pedalflash.find_tool("gcc")); BUDGET = 168e6 / cflib.FS

def cyc(op, args):
    m = op.split(".")[0]
    if re.match(r"vldm|vstm|vpush|vpop", m):
        r = re.search(r"\{(.*)\}", args); a = re.findall(r"([sd])(\d+)", r.group(1)); w = 2 if a[0][0] == "d" else 1
        return 1 + (int(a[-1][1]) - int(a[0][1]) + 1) * w
    if re.match(r"(ldm|stm|push|pop)", m):
        r = re.search(r"\{(.*)\}", args).group(1); k = sum((int(b[1:]) - int(a[1:]) + 1) if b else 1 for a, b in
            ((x.split("-") + [""])[:2] if re.match(r"r\d+-r\d+", x) else (x, "") for x in r.replace(" ", "").split(",")))
        return 1 + k + (3 if "pc" in r else 0)
    if re.match(r"vfm|vfnm|vml|vnml", m): return 3
    if re.match(r"vdiv|vsqrt", m): return 14
    if re.match(r"vldr|vstr", m): return 2 + args.startswith("d")
    if re.match(r"ldrd|strd", m): return 3
    if re.match(r"ldr|str", m): return 2
    if re.match(r"[us]div", m): return 8
    if re.match(r"(b|bl|bx|blx|cbz|cbnz|tbb|tbh)(eq|ne|gt|lt|ge|le|hi|ls|cc|cs|mi|pl)?$", m): return 3
    return 1

DEPTH = "-1.0f"            # -1: each mode's default depth
SYM = {}
TRACE = None               # set to []: (address, [(instruction address, cycles)...]) of every block executed, see flash.py
PROFILE = None             # set to {} to collect cycles per sample by code address
def one(u):
    return (u, *measure([HERE + "/m4_bench.c", SRC + "/chorus_factory.c", SRC + "/cf_models.c", SRC + "/cf_tables.c"],
                        ["-I", SRC, f"-DCF_UNIT={u}", f"-DDEPTH={DEPTH}"]))

def measure(sources, flags):
    """Builds and runs a bench with mark_begin/mark_end around two blocks of 64 samples per test case.
    Returns {case: (cycles, instructions, icount instructions) per sample} and the audio it wrote."""
    d = tempfile.mkdtemp(); elf, out, ld = d + "/m4.elf", d + "/out.bin", d + "/m4.ld"
    script = open(W + "/bsp/stm32f405_flash.ld").read()      # QEMU always boots from the start of flash
    assert "ORIGIN = 0x08010000" in script; open(ld, "w").write(script.replace("ORIGIN = 0x08010000", "ORIGIN = 0x08000000"))
    subprocess.check_call([GCC, "-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard", "-O2", "-ffunction-sections",
        "-DSTM32F405xx", *flags, f'-DUNIT_FILE="{out}"', "-I", W + "/bsp", "-I", W + "/cmsis/Device", "-I", W + "/cmsis/Core",
        *sources, W + "/bsp/startup.c", W + "/bsp/syscalls.c",
        "-T", ld, "--specs=nosys.specs", "--specs=nano.specs", "-Wl,--gc-sections", "-Wl,--no-warn-rwx-segments", "-lm", "-o", elf])
    dis = subprocess.check_output([re.sub(r"gcc(\.exe)?$", r"objdump\1", GCC),
                                   "-d", "--no-show-raw-insn", elf], text=True)
    ins, sym = {}, {}
    for ln in dis.splitlines():
        m = re.match(r"([0-9a-f]{8}) <(.*)>:", ln)
        if m: sym[m[2]] = int(m[1], 16); continue
        m = re.match(r"\s*([0-9a-f]+):\t(\S+)\s*(.*)", ln)
        if m and not m[2].startswith("."): ins[int(m[1], 16)] = cyc(m[2], m[3])
    q = subprocess.Popen(["qemu-system-arm", "-M", "olimex-stm32-h405", "-display", "none", "-kernel", elf, "-semihosting-config",
        "enable=on,target=native", "-d", "exec,nochain,in_asm", "-accel", "tcg,one-insn-per-tb=off", "-D", "/dev/stdout"],
        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, errors="ignore")
    tb, cur, on, total, count, seq = {}, None, False, {}, {}, 0
    bb, be = sym["mark_begin"], sym["mark_end"]
    il, cost_of = {}, {}                                          # block -> (cycles, instructions)
    for ln in q.stdout:
        if ln.startswith("Trace"):
            a = int(re.search(r"\[[0-9a-f]+/([0-9a-f]+)/", ln)[1], 16)
            if a == bb: on = True
            elif a == be: on = False; seq += 1
            elif on:
                if a not in cost_of:
                    l = [ins[i] for i in range(a, a + tb[a], 2) if i in ins]; cost_of[a] = (sum(l), len(l))
                if PROFILE is not None: PROFILE[a] = PROFILE.get(a, 0) + cost_of[a][0] / 128
                if TRACE is not None:
                    if a not in il: il[a] = [(i, ins[i]) for i in range(a, a + tb[a], 2) if i in ins]
                    TRACE.append(il[a])
                c, k = cost_of[a]; total[seq // 2] = total.get(seq // 2, 0) + c; count[seq // 2] = count.get(seq // 2, 0) + k
        elif ln.startswith("0x"): cur = int(ln.split(":")[0], 16); tb[cur] = 0; cost_of.pop(cur, None); il.pop(cur, None)
        elif ln.startswith("OBJD-T:"): tb[cur] += len(ln.split()[1]) // 2          # code bytes in this block
    q.wait()
    audio = np.fromfile(out, np.float32)
    # independent instruction count: QEMU's 1-instruction-per-ns clock, read by the bench through SysTick
    t = subprocess.run(["qemu-system-arm", "-M", "olimex-stm32-h405", "-display", "none", "-kernel", elf, "-semihosting-config",
        "enable=on,target=native", "-icount", "shift=0"], capture_output=True, text=True, timeout=60)
    ic = [int(x, 16) / 0.168 / 64 for x in (t.stdout + t.stderr).split()]
    if PROFILE is not None: SYM.update(sym)
    return {m: (total[m] / 128, count[m] / 128, ic[m]) for m in total}, audio

if __name__ == "__main__":
    if "--max" in sys.argv: DEPTH = "1.0f"
    bad = 0; peak = 0
    with cf_.ThreadPoolExecutor(os.cpu_count()) as ex:
        res = list(ex.map(one, range(cflib.lib.t_units())))
    x = 0.3 * np.sin(0.0327 * (np.arange(2560) % 2048))        # the bench's input, on the host build
    for u, cost, audio in res:
        modes = cflib.lib.t_modes(u); audio = audio.reshape(modes, 40, 2, 64); cflib.lib.t_fresh()
        for m in range(modes):
            k = cflib.info(u, m)["knob"]; cflib.lib.t_select(u, m); cflib.lib.t_service(); cflib.lib.t_knobs(*(cflib._f(v) for v in (k[0], 1.0 if DEPTH != "-1.0f" else k[1], k[2])))
            l, r = cflib.run(x); l2, r2 = audio[m, :, 0].ravel(), audio[m, :, 1].ravel()
            err = max(np.abs(l - l2).max(), np.abs(r - r2).max()); c, i, ic = cost[m]; peak = max(peak, c); ok = err < 2e-3 and abs(i / ic - 1) < 0.05; bad += not ok
            nm = f"{cflib.lib.t_name(u, -1).decode()} {cflib.lib.t_name(u, m).decode()}"
            print(f"{'PASS' if ok else 'FAIL'}  {nm:22} {i:5.0f} instr/sample (icount {ic:5.0f})  {c:5.0f} cycles = {100*c/BUDGET:4.1f} % of the F405   |M4 - host| {err:.1e}")
    print(f"worst case {100*peak/BUDGET:.0f} % before flash wait states; {bad} failure(s)"); sys.exit(bad)
