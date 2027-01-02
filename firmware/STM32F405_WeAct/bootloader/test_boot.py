#!/usr/bin/env python3
"""Runs the bootloader and the pedal firmware, as shipped, on a virtual board.
Run it with  ./build.sh --test       needs: pip install unicorn, arm-none-eabi-nm on PATH
The shipped bootloader.bin is used for every boot.  Link-time optimisation hides the functions
needed to inject USB sectors, so that one step runs a build of the same source without it."""
import glob, os, struct, subprocess, sys
from virtual_board import *
HERE = os.path.dirname(os.path.abspath(__file__)); fails = 0
def check(ok, what, info=""):
    global fails; fails += not ok; print(f"{'PASS' if ok else 'FAIL'}  {what:66} {info}")
def nm(elf):
    return {l.split()[2]: int(l.split()[0], 16) for l in subprocess.check_output(["arm-none-eabi-nm", elf], text=True).splitlines() if len(l.split()) == 3}
boot = open(HERE + "/bootloader.bin", "rb").read()
NO_LTO = sys.argv[1]; bs = nm(NO_LTO + "/tinyuf2.elf")
lto = nm(os.environ["BOOT_ELF"]); TICK = lto["_timer_count"]
MAGIC = 0x2000FFFC
usb_on = lambda b: bool(b.io.get(0x50000038, 0) & (1 << 21))          # USB started, power sensing off

def boot_up(b, app_ticks=(), until=(), limit=60_000_000):
    b.start(); return b.run([TICK, *app_ticks], until, limit)

def drag(b, uf2_bytes):
    """drop a file: runs the real sector handler for every 512-byte block the PC would send"""
    shipped = bytes(b.flash[:0x10000]); b.dfu(open(NO_LTO + "/tinyuf2.bin", "rb").read())
    b.ram = bytes(0xFFFC) + struct.pack("<I", 0xF01669EF) + bytes(0x10000)        # the user double-tapped NR
    b.start(); r = b.run([bs["_timer_count"]], [bs["tud_task_ext"]]); assert isinstance(r, int), r
    buf, state = 0x20018000, 0x20019000
    b.u.mem_write(state, bytes(0x400)); ok = 0
    for i in range(0, len(uf2_bytes), 512):
        b.u.mem_write(buf, uf2_bytes[i:i + 512]); ok += b.call(bs["uf2_write_block"], 0, buf, state) == 512
    b.ram = bytes(0x20000); self_ok = b.flash[:0x10000]
    test_boot = open(NO_LTO + "/tinyuf2.bin", "rb").read(); intact = bytes(self_ok[:len(test_boot)]) == test_boot
    b.flash[:0x10000] = shipped
    return ok, intact

def uf2(image, at):
    n = -(-len(image) // 256); image = image.ljust(n * 256, b"\0")
    return b"".join(struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, at + i * 256, 256, i, n, 0x57755A57) + image[i * 256:i * 256 + 256] + b"\0" * 220 + struct.pack("<I", 0x0AB16F30) for i in range(n))

# 1. new board
b = Board(); b.dfu(boot); r = boot_up(b, limit=6_000_000)
check(r == "timeout" and usb_on(b), "new board, bootloader only: goes straight to the USB drive")

apps = {"blinky": "f405_blinky", "ifx_pedal": "zombiss_f405", "chorus_factory": "chorus_factory", "clean_factory": "clean_factory", "ninja_warrior": "ninja_warrior"}
saved = bytes(range(256)) * 4
for d, n in apps.items():
    base = f"{HERE}/../{d}/build/pedalflash/default/{n}"; sym = nm(base + ".elf"); raw = open(base + ".bin", "rb").read()
    b = Board(); b.dfu(boot); b.dfu(saved, 0x080E0000); b.dfu(os.urandom(200000), 0x08010000)          # old app and settings present
    ok, intact = drag(b, open(base + ".uf2", "rb").read()); n_blocks = os.path.getsize(base + ".uf2") // 512
    check(ok == n_blocks and bytes(b.flash[0x10000:0x10000 + len(raw)]) == raw, f"{d}: dragged .uf2 lands in flash, byte for byte", f"{n_blocks} blocks, {[l for l in b.log if 'erase' in l]}")
    check(bytes(b.flash[0xE0000:0xE0000 + 1024]) == saved and intact, f"{d}: saved settings and bootloader untouched")
    ms = [v for k, v in sym.items() if k.startswith("s_ms")]
    if d == "ninja_warrior":                                   # a cabinet file from ir-loader.html goes beside the firmware
        check(len(raw) < 0xB0000, f"{d}: firmware ends below the cabinets", f"{len(raw)} bytes")
        cab = os.urandom(96 + 4 * 8320); ok, intact = drag(b, uf2(cab, 0x080C0000))
        check(intact and bytes(b.flash[0xC0000:0xC0000 + len(cab)]) == cab and bytes(b.flash[0x10000:0x10000 + len(raw)]) == raw and bytes(b.flash[0xE0000:0xE0000 + 1024]) == saved,
              f"{d}: dragged cabinets land in flash, firmware and settings untouched", f"{ok} blocks")
    r = boot_up(b, ms, [sym["main"]])
    sp = b.u.reg_read(UC_ARM_REG_SP)
    check(r == sym["main"] & ~1 and 0x10000000 < sp <= 0x10010000 and b.io.get(0xE000ED08, 0) == 0x08010000, f"{d}: starts after one reset", f"stack {sp:#x}, vectors {b.io.get(0xE000ED08, 0):#x}")
    if d == "blinky":
        r = b.run(ms, [sym["gpio_toggle"]] if "gpio_toggle" in sym else [], 8_000_000); check(r != "reset", "blinky: reaches its main loop")
    elif "audio_start" in sym:
        b.run(ms, [sym["DMA1_Stream3_IRQHandler"]], 400_000_000 if d == "ifx_pedal" else 120_000_000)
        check(b.io.get(0x4000381C, 0) & 0x400 and b.io.get(0x40026058, 0) & 1, f"{d}: audio interface and its DMA are running")
    # double tap: second reset while the bootloader waits half a second
    b.start(); b.run([TICK], limit=2_000_000); armed = struct.unpack("<I", b.ram[0xFFFC:0x10000])[0] == 0xF01669EF
    r = boot_up(b, limit=6_000_000); check(armed and r == "timeout" and usb_on(b), f"{d}: double tap on NR opens the USB drive")
    # KEY or footswitch held at power-on
    for pin, nm_ in (((2, 13), "KEY"),) + ((((2, 3), "footswitch"),) if "factory" in d or "ninja" in d else ()):
        b.ram = bytes(0x20000); b.pins = {pin: int(nm_ == "KEY")}; r = boot_up(b, ms); r2 = boot_up(b, ms, limit=6_000_000); b.pins = {}
        check(r == "reset" and r2 == "timeout" and usb_on(b), f"{d}: {nm_} held at power-on opens the USB drive")

# wrong file: same chip family, linked over the bootloader
blk = b"".join(struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, 0x08000000 + i * 256, 256, i, 40, 0x57755A57) + b"\0" * 476 + struct.pack("<I", 0x0AB16F30) for i in range(40))
_, intact = drag(b, blk); check(intact, "a UF2 for another STM32F4 board cannot damage the bootloader")
# first install: bootloader and app in one DFU image (the last app of the loop above)
b = Board(); b.dfu(open(base + "-full.bin", "rb").read())
r = boot_up(b, ms, [sym["main"]]); check(r == sym["main"] & ~1, "first install over DFU (bootloader + firmware): starts")
print(f"{fails} failure(s)"); sys.exit(fails)
