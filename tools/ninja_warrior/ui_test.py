#!/usr/bin/env python3
"""Runs the built Ninja Warrior firmware on the virtual board and works its controls.
  python3 ui_test.py [screens.png]     needs: pip install unicorn pillow, arm-none-eabi-nm on PATH,
                                       and a build (drag_and_drop/update.py)"""
import os, re, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); W = HERE + "/../../firmware/STM32F405_WeAct"; sys.path.insert(0, W + "/bootloader")
from virtual_board import *
base = W + "/ninja_warrior/build/pedalflash/default/ninja_warrior"; fails = 0
sym = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.check_output(["arm-none-eabi-nm", base + ".elf"], text=True).splitlines() if len(l.split()) == 3}
S = lambda n: next(v for k, v in sym.items() if k.lstrip("_ZL0123456789") == n.lstrip("_") or k == n)
MS, DET, SET, OLED = sym["s_ms"], S("s_detents"), S("g_set"), S("g_oled")
KEY, PUSH, FOOT, TAP, OK, BACK = (2, 13), (2, 2), (2, 3), (2, 4), (2, 5), (1, 1); shots = []
def check(ok, what, info=""):
    global fails; fails += not ok; print(f"{'PASS' if ok else 'FAIL'}  {what:58} {info}")
b = Board(); b.dfu(open(W + "/bootloader/bootloader.bin", "rb").read()); b.dfu(open(base + ".bin", "rb").read(), 0x08010000)
def wait(ms): t = b.r32(MS) + ms;  [b.run([MS], limit=20_000) for _ in iter(lambda: b.r32(MS) < t, False)]
def boot(): b.start(); r = b.run([MS], [sym["main"] & ~1]); assert r == sym["main"] & ~1, r; wait(600)      # the display needs time to start
def press(pin, ms=60): b.pins = {**AB, pin: int(pin == KEY)}; wait(ms); b.pins = dict(AB); wait(60)      # KEY goes to 3V3, the others to GND
AB, EXTI_PR = {}, 0x40013C14
def enc(a, c):
    """encoder contacts on C0/C1: set the levels, then run the interrupt the edge causes, through the vector table"""
    for bit, v in ((0, a), (1, c)):
        if AB.get((2, bit), 1) == v: continue
        AB[(2, bit)] = v; b.pins = {**b.pins, **AB}
        assert b.io[0x40013808] >> 4 * bit & 15 == 2 and b.io[0x40013C00] & b.io[0x40013C08] & b.io[0x40013C0C] & 1 << bit, "EXTI not set up"
        b.io[EXTI_PR] = 1 << bit; psr = b.u.reg_read(UC_ARM_REG_XPSR); b.call(struct.unpack("<I", b.flash[0x10000 + 4 * (22 + bit):][:4])[0] & ~1); b.u.reg_write(UC_ARM_REG_XPSR, psr)      # as an interrupt does
SEQ = [(1, 1), (0, 1), (0, 0), (1, 0)]                   # A closes first
def click(n, steps=4, gap=3, rest=40):
    global phase
    for _ in range(abs(n)):
        for _ in range(steps): phase = (phase + (1 if n > 0 else -1)) % 4; enc(*SEQ[phase]); wait(gap)
        wait(rest)
phase = 0
def turn(n): click(n * DIR) if n else wait(40)
DIR = 1
ID = {n: i for i, n in enumerate(re.findall(r"P_(\w+)", re.search(r"enum \{ (P_GATE_ON.*?)P_COUNT", open(W + "/ninja_warrior/ultimate.h").read(), re.S)[1]))}; N = len(ID) + (len(ID) & 1)
def state(): d = bytes(b.u.mem_read(SET, 12 + 32 * N)); v = struct.unpack(f"<{6 + 16 * N}H", d); return dict(preset=v[0], out=v[1], level=v[2], input=v[3], hold=v[4], p=[v[6 + i * N:6 + (i + 1) * N] for i in range(16)])
def shot(name): wait(30); shots.append((name, bytes(b.u.mem_read(OLED + 1, 128 * 8))))
def cur(): s = state(); return s["p"][s["preset"]]
g8 = lambda n: b.u.mem_read(S(n), 1)[0]; page = lambda: (b.r32(S("s_page")), b.r32(S("s_line")), g8("s_edit"))
def cabs(names, spoil=()):                 # what ir-loader.html writes
    d = b""; hd = struct.pack("<II", 0x31424143, len(names))
    for i, n in enumerate(names):
        one = struct.pack("<2080f", *([0.5] + [0.0, 0.5] * 0 + [0.5 if k % 2 == 0 and k < 130 else 0.0 for k in range(1, 2080)])); h = 2166136261
        for w in struct.unpack("<2080I", one): h = (h ^ w) * 16777619 & 0xFFFFFFFF
        hd += struct.pack("<12sI", n.encode(), h ^ (i in spoil)); d += one
    return hd.ljust(96, b"\0") + d
b.dfu(cabs(["MY V30", "BROKEN"], [1]), 0x080C0000)
# start at the application, as the bootloader does
app = struct.unpack("<II", b.flash[0x10000:0x10008]); real_start = b.start
def start(): real_start(); b.u.reg_write(UC_ARM_REG_MSP, app[0]); b.u.reg_write(UC_ARM_REG_SP, app[0]); b.pc = app[1] | 1
b.start = start; b.ram = bytes(0x20000)
boot(); s = state(); check(s["preset"] == 0 and s["level"] == 40 and s["input"] == 12, "empty flash: preset 1, 0 dB")
art = bytes(int(v, 16) for v in re.findall(r"0x(\w\w),", open(W + "/ninja_warrior/splash.h").read())); fb = lambda: bytes(b.u.mem_read(OLED + 1, 1024))
check(fb() == art, "boot screen shown"); shot("boot screen"); wait(2600); check(fb() != art, "boot screen gives way to the menu"); shot("main")
d0 = b.r32(DET); click(1); DIR = 1 if b.r32(DET) - d0 == 1 else -1; click(-1); check(b.r32(DET) == d0, "encoder contacts: one click, one step, both ways"); press(BACK)
for i in range(1, 16): press(KEY); shot(f"preset {i + 1}") if i in (6, 13) else None
check(state()["preset"] == 15, "KEY: steps through all 16 presets"); press(KEY); check(state()["preset"] == 0, "and round to the first")
press(KEY, 700); on = g8("g_bypass"); shot("bypassed"); press(FOOT); check(on == 1 and g8("g_bypass") == 0, "KEY held: bypass; footswitch: back on")
press(FOOT, 700); check(state()["preset"] == 1, "footswitch held: next preset"); press(KEY, 60)
def goto(line): press(BACK); press(BACK); press(BACK); turn(line); press(PUSH)
GATE, COMP, DRIVE, AMP, CAB, MOD, DELAY, REVERB, OUT, TUNER = range(1, 11)
SIZE = dict(zip(range(1, 10), (2, 3, 4, 8, 3, 4, 6, 5, 4))); COUNT = {COMP: 3, DRIVE: 8, AMP: 12, CAB: 9, MOD: 12, DELAY: 7, REVERB: 6}
TYPE = {COMP: "CMP", DRIVE: "DRV", AMP: "AMP", CAB: "CAB", MOD: "MOD", DELAY: "DLY", REVERB: "REV"}
for pg, n in COUNT.items():
    goto(pg); ok = page() == (pg, 0, 0); press(PUSH); seen = [cur()[ID[TYPE[pg] + "_TYPE"]]]
    for _ in range(n - 1): turn(1); seen.append(cur()[ID[TYPE[pg] + "_TYPE"]])
    turn(1); ok &= sorted(seen) == list(range(n)) and cur()[ID[TYPE[pg] + "_TYPE"]] == seen[0]
    shot(f"{TYPE[pg]} page"); press(PUSH); o = cur()[ID[TYPE[pg] + "_ON"]]; press(OK, 700); ok &= cur()[ID[TYPE[pg] + "_ON"]] == 1 - o; press(OK, 700); ok &= cur()[ID[TYPE[pg] + "_ON"]] == o
    check(ok, f"{TYPE[pg]} page: {n} types, then round again; hold: on / off", str(seen) if not ok else "")
goto(CAB); press(PUSH)
while cur()[ID["CAB_TYPE"]] != 8: turn(1)
shot("user cab"); press(BACK); check(cur()[ID["CAB_TYPE"]] != 8, "user cab listed, damaged one left out; BACK undoes")
goto(AMP); turn(1); press(PUSH); g0 = cur()[ID["GAIN"]]; turn(-3); g1 = cur()[ID["GAIN"]]; check(g1 < g0, "amp gain edited", f"{g0} -> {g1}"); press(OK)
goto(AMP); press(PUSH)
while cur()[ID["AMP_TYPE"]] != 2: turn(1)
press(PUSH); shot("AC30: no middle"); goto(AMP); [turn(9)]; check(page()[1] == 8, "last line is Back"); press(PUSH); check(page()[:2] == (0, AMP), "Back line: main page, on AMP")
def taps(n, gap):
    for _ in range(n): t = b.r32(MS); b.pins = {**AB, TAP: 0}; wait(60); b.pins = dict(AB); wait(gap - (b.r32(MS) - t))
k = ID["DLY_NOTE"]; taps(4, 500); want = {0: 500, 1: 375, 2: 250}[cur()[k]]; d = cur()[ID["DLY_MS"]]; check(abs(d - want) < 6, "tap tempo, 120 bpm", f"{d} ms, want {want}")
# tuner: stand in for the pitch detector with fixed answers
T = sym["UF_TunerHz"] & ~1; old = bytes(b.u.mem_read(T, 16)); fix = lambda hz: b.u.mem_write(T, bytes.fromhex("0148" "00ee100a" "7047") + struct.pack("<f", hz)) if T % 4 == 0 else b.u.mem_write(T, bytes.fromhex("00bf" "0148" "00ee100a" "7047") + struct.pack("<f", hz))
press(TAP, 700); check(g8("s_tuner") == 1, "tap held: tuner"); wait(100); shot("tuner, silent")
for hz, n in ((82.41, "low E in tune"), (112.0, "A, sharp")): fix(hz); b.u.ctl_remove_cache(T, T + 16); wait(200); shot("tuner: " + n)
b.u.mem_write(T, old); b.u.ctl_remove_cache(T, T + 16); p0 = state()["preset"]; press(FOOT); check(g8("s_tuner") == 0 and g8("g_bypass") == 0 and state()["preset"] == p0, "any control leaves the tuner and does nothing else")
goto(OUT); shot("output"); press(PUSH); turn(2); shot("split output"); press(PUSH); check(state()["out"] == 2, "output mode"); turn(1); press(PUSH); turn(-6); press(PUSH); check(state()["level"] == 34, "output level")
turn(2); press(PUSH); turn(1); press(PUSH); check(state()["hold"] == 1, "hold-TAP setting")
b.pins = {**AB, TAP: 0}; wait(900); check(g8("s_tuner") == 0, "tap held now freezes instead of opening the tuner"); b.pins = dict(AB); wait(80)
before = state(); wait(3300); b.ram = bytes(0x20000); b.start(); b.run([MS], [sym["main"] & ~1]); wait(900); check(state() == before, "settings survive a power cycle")
log0 = len(b.log); press(KEY, 60); check(state()["preset"] == (before["preset"] + 1) % 16, "a control works during the boot screen")
q = state(); press(KEY, 3300); check(state() == q and g8("g_bypass") == 0, "KEY held 3 s: input test, menu and bypass untouched")
for p in (OK, (0, 2)): b.pins = {**AB, p: 0}; wait(150)
click(3); shot("input test"); b.pins = dict(AB); press(KEY); wait(100)
check(not any("erase" in l for l in b.log[log0:]), "no flash erase while playing")
print(fails, "failure(s)")
if len(sys.argv) > 1:
    from PIL import Image, ImageDraw
    im = Image.new("RGB", (4 * 272, (len(shots) + 3) // 4 * 160), (40, 40, 40)); dr = ImageDraw.Draw(im)
    for i, (n, f) in enumerate(shots):
        x, y = i % 4 * 272 + 8, i // 4 * 160 + 6; o = Image.new("L", (128, 64)); [o.putpixel((c, r), 255 * (f[r // 8 * 128 + c] >> (r & 7) & 1)) for r in range(64) for c in range(128)]
        im.paste(o.resize((256, 128), 0), (x, y)); dr.text((x, y + 131), n, fill=(230, 230, 230))
    im.save(sys.argv[1])
sys.exit(fails > 0)
