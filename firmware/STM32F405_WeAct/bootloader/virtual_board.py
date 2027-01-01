"""A tiny virtual STM32F405 board: runs real firmware images on an emulated Cortex-M4.

Models only what booting needs: memory, flash programming and erasing, clock ready
flags, a 1 ms tick, GPIO inputs and system reset.  USB transfers are not modelled."""
import struct
from unicorn import *
from unicorn.arm_const import *

FLASH, SRAM, CCM = 0x08000000, 0x20000000, 0x10000000
SECTORS = [16384] * 4 + [65536] + [131072] * 7

class Reset(Exception): pass

class Board:
    def __init__(self):
        self.flash = bytearray(b"\xff" * 0x100000); self.ram = bytes(0x20000); self.ccm = bytes(0x10000)
        self.pins = {}                       # (port, bit) -> level; default 1, but KEY (PC13) is 0 until pressed
        self.log = []
    def dfu(self, image, at=FLASH):          # what the ROM bootloader does
        self.flash[at - FLASH:at - FLASH + len(image)] = image

    def start(self):
        """new CPU, as after reset; RAM keeps its contents (power stays on)"""
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS); u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
        for a, n in ((FLASH, 0x100000), (SRAM, 0x20000), (CCM, 0x10000), (0x1FFF0000, 0x10000)): u.mem_map(a, n)
        u.mem_write(FLASH, bytes(self.flash)); u.mem_write(SRAM, self.ram); u.mem_write(CCM, self.ccm)
        # Peripherals are device memory.  (Unicorn 2.1.4 skips an instruction when a memory-READ hook
        # fires on a conditional load, so read hooks must not be used here.)
        self.io = {0xE000ED00: 0x410FC241, 0x40023C10: 0x80000000}          # CPU id; flash powers up locked
        for a, n in ((0x40000000, 0x80000), (0x42000000, 0x1000000), (0x50000000, 0x40000), (0xE0000000, 0x100000)):
            u.mmio_map(a, n, lambda uc, o, n, d: self._rd(d + o, n), a, lambda uc, o, n, v, d: self._wr(d + o, n, v), a)
        u.hook_add(UC_HOOK_MEM_WRITE, self._prog, begin=FLASH, end=FLASH + 0xFFFFF)
        u.reg_write(UC_ARM_REG_C1_C0_2, 0xF << 20); u.reg_write(UC_ARM_REG_FPEXC, 1 << 30)
        sp, pc = struct.unpack("<II", self.flash[:8]); u.reg_write(UC_ARM_REG_MSP, sp); u.reg_write(UC_ARM_REG_SP, sp); self.pc = pc | 1
        self.reset = False; self.cyc = 0

    def _w32(self, a, v): self.u.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
    def r32(self, a): return struct.unpack("<I", self.u.mem_read(a, 4))[0]
    def _rd(self, addr, n):
        a, io = addr & ~3, self.io; v = io.get(a, 0)
        if a == 0x40023800: v = v & ~0x0A020002 | (v & 0x05010001) << 1      # RCC_CR: every oscillator is ready at once
        elif a == 0x40023808: v = v & ~12 | (v & 3) << 2                     # clock switch follows at once
        elif a == 0x40005414: v = 0x87                                       # I2C1: the display acknowledges everything
        elif a == 0x40007004: v = 0xC000
        elif a == 0x40023C0C: v = 0                                          # flash never busy
        elif a == 0x50000010: v = 0x80000000                                 # USB core: idle, no reset pending
        elif a == 0x50000040: v = 0x1200                                     # USB core id of the F405
        elif 0x40020000 <= a < 0x40020C00 and a & 0x3FF == 0x10:
            v = sum(self.pins.get(((a - 0x40020000) >> 10, b), int(((a - 0x40020000) >> 10, b) != (2, 13))) << b for b in range(16))
        elif a == 0xE0001004: self.cyc += 2000; v = self.cyc & 0xFFFFFFFF    # cycle counter
        return v >> 8 * (addr & 3) & (1 << 8 * n) - 1
    def _wr(self, addr, n, v):
        a, sh, m = addr & ~3, 8 * (addr & 3), (1 << 8 * n) - 1
        if 0x42000000 <= a < 0x43000000:                                     # bit-band: one word per peripheral bit
            o = a - 0x42000000; w, b = 0x40000000 + (o >> 5 & ~3), o >> 2 & 31
            return self._wr(w, 4, self.io.get(w, 0) & ~(1 << b) | (v & 1) << b)
        v = self.io.get(a, 0) & ~(m << sh) | (v & m) << sh; self.io[a] = v
        if a == 0xE000ED0C and v & 0xFFFF0004 == 0x05FA0004: self.reset = True; self.u.emu_stop()
        elif a == 0x40023C04 and v == 0xCDEF89AB: self.io[0x40023C10] = 0
        elif a == 0x40023C10 and v & 0x80010002 == 0x10002:                  # erase sector, start
            s = v >> 3 & 15; o = sum(SECTORS[:s]); self.flash[o:o + SECTORS[s]] = b"\xff" * SECTORS[s]
            self.u.mem_write(FLASH + o, bytes(self.flash[o:o + SECTORS[s]])); self.log.append(f"erase {s}")
            self.io[a] = v & ~0x10000                                        # the start bit clears itself
        elif 0x40020000 <= a < 0x40020C00 and a & 0x3FF == 0x18: self.io[a - 4] = (self.io.get(a - 4, 0) | v & 0xFFFF) & ~(v >> 16)
    def _prog(self, u, t, a, n, v, d):                           # programming can only clear bits
        o = a - FLASH; v &= (1 << 8 * n) - 1
        assert self.io[0x40023C10] & 0x80000001 == 1, f"write to locked flash at {a:#x}"
        new = int.from_bytes(self.flash[o:o + n], "little") & v; self.flash[o:o + n] = new.to_bytes(n, "little")

    def run(self, tick_var, until=(), limit=60_000_000, chunk=20_000):
        """run until a PC in `until`, a system reset, or the instruction limit.
        tick_var: RAM address(es) of the firmware's millisecond counter(s)"""
        u, hit = self.u, []
        hooks = [u.hook_add(UC_HOOK_CODE, lambda uc, a, s, d: (hit.append(a), uc.emu_stop()), begin=p & ~1, end=p & ~1) for p in until]
        done = 0
        while not hit and not self.reset and done < limit:
            u.emu_start(self.pc, 0xFFFFFFFE, count=chunk); self.pc = u.reg_read(UC_ARM_REG_PC) | 1; done += chunk
            if self.io.get(0xE000E010, 0) & 1:
                for v in tick_var: self._w32(v, self.r32(v) + 1)
        for h in hooks: u.hook_del(h)
        self.ram = bytes(u.mem_read(SRAM, 0x20000)); self.ccm = bytes(u.mem_read(CCM, 0x10000))
        return hit[0] if hit else "reset" if self.reset else "timeout"
    def call(self, fn, *args, sp=None):
        """call a C function in the stopped firmware and return r0"""
        u = self.u; keep = [u.reg_read(r) for r in range(UC_ARM_REG_R0, UC_ARM_REG_R0 + 13)], u.reg_read(UC_ARM_REG_SP), u.reg_read(UC_ARM_REG_LR)
        s = u.reg_read(UC_ARM_REG_SP) - 64 & ~7
        for i, v in enumerate(args[:4]): u.reg_write(UC_ARM_REG_R0 + i, v)
        for i, v in enumerate(args[4:]): self._w32(s + 4 * i, v)
        u.reg_write(UC_ARM_REG_SP, s); u.reg_write(UC_ARM_REG_LR, 0x1FFF0001)
        u.emu_start(fn | 1, 0x1FFF0000); r = u.reg_read(UC_ARM_REG_R0)
        for i, v in enumerate(keep[0]): u.reg_write(UC_ARM_REG_R0 + i, v)
        u.reg_write(UC_ARM_REG_SP, keep[1]); u.reg_write(UC_ARM_REG_LR, keep[2]); return r
