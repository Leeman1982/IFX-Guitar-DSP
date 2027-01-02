#!/usr/bin/env python3
"""Runs the built 80s Clean Factory firmware on the virtual board and works its controls.
  python3 ui_test.py [screens.png]     needs: pip install unicorn pillow, arm-none-eabi-nm on PATH,
                                       and a build (drag_and_drop/update.py)"""
import os, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); W = HERE + "/../../firmware/STM32F405_WeAct"; sys.path.insert(0, W + "/bootloader")
from virtual_board import *
base = W + "/clean_factory/build/pedalflash/default/clean_factory"; fails = 0
sym = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.check_output(["arm-none-eabi-nm", base + ".elf"], text=True).splitlines() if len(l.split()) == 3}
S = lambda n: next(v for k, v in sym.items() if k.lstrip("_ZL0123456789") == n.lstrip("_") or k == n)
MS, DET, SET, OLED = sym["s_ms"], S("s_detents"), S("g_set"), S("g_oled")
KEY, PUSH, FOOT, TAP, OK, BACK = (2, 13), (2, 2), (2, 3), (2, 4), (2, 5), (1, 1); P = 22; shots = []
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
def state(): d = bytes(b.u.mem_read(SET, 8 + 8 * P * 2)); v = struct.unpack(f"<{4 + 8 * P}H", d); return dict(preset=v[0], mono=v[1], level=v[2], p=[v[4 + i * P:4 + (i + 1) * P] for i in range(8)])
def shot(name): wait(30); shots.append((name, bytes(b.u.mem_read(OLED + 1, 128 * 8))))
def cur(): s = state(); return s["p"][s["preset"]]
from cllib import P as ID
# start at the application, as the bootloader does
app = struct.unpack("<II", b.flash[0x10000:0x10008]); real_start = b.start
def start(): real_start(); b.u.reg_write(UC_ARM_REG_MSP, app[0]); b.u.reg_write(UC_ARM_REG_SP, app[0]); b.pc = app[1] | 1
b.start = start; b.ram = bytes(0x20000)
boot(); s = state(); check(s["preset"] == 0 and s["level"] == 40, "empty flash: starts with preset 1 at 0 dB")
import re; art = bytes(int(v, 16) for v in re.findall(r"0x(\w\w),", open(W + "/clean_factory/splash.h").read())); fb = lambda: bytes(b.u.mem_read(OLED + 1, 1024))
check(fb() == art, "boot screen shown"); shot("boot screen"); wait(2600); check(fb() != art, "boot screen gives way to the menu"); shot("main")
d0 = b.r32(DET); click(1); DIR = 1 if b.r32(DET) - d0 == 1 else -1; click(-1); check(b.r32(DET) == d0 and DIR, "encoder contacts: one click, one step, both ways"); press(BACK)      # top line again
press(KEY); check(state()["preset"] == 1, "KEY: next preset"); press(KEY, 700); byp = b.u.mem_read(S("g_bypass"), 1)[0]; shot("bypassed"); press(FOOT); check(byp == 1 and b.u.mem_read(S("g_bypass"), 1)[0] == 0, "KEY held: bypass; footswitch: back on")
press(FOOT, 700); check(state()["preset"] == 2, "footswitch held: next preset"); shot("preset 3")
turn(2); press(PUSH); shot("chorus page"); turn(0); press(PUSH); turn(1); shot("editing type"); p = cur(); check(p[ID["CHO_TYPE"]] == 1 and p[ID["CHO_RATE"]] == 100, "encoder: edits the chorus type, stock knobs loaded"); press(PUSH); press(PUSH, 700); check(cur()[ID["CHO_ON"]] == 1, "push held: section on")
turn(9); press(PUSH); turn(1); press(PUSH); turn(1); press(PUSH); ms0 = cur()[ID["DLY_MS"]]; turn(3); check(cur()[ID["DLY_MS"]] == ms0 + 15, "delay time edited", f"{ms0} -> {cur()[ID['DLY_MS']]} ms"); press(PUSH); shot("delay page")
def taps(n, gap):
    for _ in range(n): t = b.r32(MS); b.pins = {TAP: 0}; wait(60); b.pins = {}; wait(gap - (b.r32(MS) - t))
taps(4, 500); d = cur()[ID["DLY_MS"]]; check(abs(d - 375) < 6, "tap tempo: 120 bpm, dotted eighth", f"{d} ms, want 375")
turn(1); press(PUSH); turn(1); d = cur()[ID["DLY_MS"]]; press(PUSH); check(abs(d - 250) < 5, "change the note: 1/8 at the same tempo", f"{d} ms, want 250")
before = state(); wait(3600); boot(); check(state() == before, "settings survive a power cycle"); up = fb() == art; turn(1); check(up and fb() != art, "a control skips the boot screen"); turn(-1); turn(4); press(PUSH); shot("reverb page"); turn(5); press(PUSH); turn(1); press(PUSH); turn(1); press(PUSH); turn(-3); check(state()["level"] == 37, "output level"); press(PUSH); shot("output page")
PG, LN, ED = (lambda: b.r32(S("s_page"))), (lambda: b.r32(S("s_line"))), (lambda: b.u.mem_read(S("s_edit"), 1)[0])
turn(-9); press(BACK); check((PG(), LN()) == (0, 5), "BACK: section to main page, same line"); press(BACK); check((PG(), LN()) == (0, 0), "BACK on the main page: top line")
turn(2); press(OK); check(PG() == 2, "CONFIRM: opens the section"); press(OK); ed = ED(); s0 = state(); turn(2); moved = state() != s0; press(BACK); check(ed and moved and not ED() and state() == s0 and PG() == 2, "BACK while editing: undoes the edit, type and knobs")
press(OK); turn(1); s1 = state(); press(OK); press(BACK); check(s1 != s0 and state() == s1 and PG() == 0, "CONFIRM keeps the edit, then BACK leaves")
on = cur()[ID["CHO_ON"]]; press(OK, 700); check(cur()[ID["CHO_ON"]] != on, "CONFIRM held: section on / off")
press(BACK); press(OK); p0 = state()["preset"]; turn(3); press(BACK); check(state()["preset"] == p0, "BACK undoes a preset change")
press(OK); turn(1); press(FOOT, 700); p1 = state()["preset"]; press(BACK); check(state()["preset"] == p1 != p0, "BACK keeps a footswitch preset change")
# input test, then an encoder that moves half a cycle per click
b.pins = {KEY: 1}; wait(3300); b.pins = {}; wait(100); pg = PG(), LN(); byp0 = b.u.mem_read(S("g_bypass"), 1)[0]
d0 = b.r32(DET); click(3); b.pins = {**AB, (0, 2): 0}; wait(100); b.pins = {**AB, OK: 0}; wait(150); shot("input test"); b.pins = dict(AB); wait(100)
check(abs(b.r32(DET) - d0) == 3 and (PG(), LN()) == pg and not byp0, "KEY held 3 s: input test, menu and bypass untouched")
press(KEY); press(BACK); press(BACK); press(OK); check(ED() == 1, "KEY leaves the input test"); press(BACK)
for _ in range(4): click(DIR, 2, 3, 400)
d0 = b.r32(DET); [click(DIR, 2, 3, 60) for _ in range(6)]; check(b.r32(DET) - d0 == 6, "half-cycle encoder: recognised, one click, one step", f"{b.r32(DET) - d0} of 6")
if len(sys.argv) > 1:
    from PIL import Image, ImageDraw
    im = Image.new("L", (3 * 400, (len(shots) + 2) // 3 * 230), 40); dr = ImageDraw.Draw(im)
    for i, (n, fb) in enumerate(shots):
        o = Image.new("L", (128, 64)); o.putdata([255 * (fb[(y >> 3) * 128 + x] >> (y & 7) & 1) for y in range(64) for x in range(128)]); x, y = i % 3 * 400 + 8, i // 3 * 230 + 8; im.paste(o.resize((384, 192), 0), (x, y)); dr.text((x, y + 196), n, fill=255)
    im.save(sys.argv[1])
print(f"{fails} failure(s)"); sys.exit(fails)
