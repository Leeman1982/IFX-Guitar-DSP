#!/usr/bin/env python3
"""Rebuild every firmware and refresh the files in this folder.   python3 update.py"""
import shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent; W = HERE.parent
PF = W.parents[1] / "tools/pedalflash/pedalflash.py"
for folder, elf, name in (("ninja_warrior", "ninja_warrior", "ninja-warrior"), ("clean_factory", "clean_factory", "80s-clean-factory"), ("chorus_factory", "chorus_factory", "chorus-factory"), ("ifx_pedal", "zombiss_f405", "zombiss-multi-effect"),
                          ("blinky", "f405_blinky", "blinky-test")):
    subprocess.check_call([sys.executable, str(PF), "build", str(W / folder)], stdout=subprocess.DEVNULL)
    shutil.copyfile(W / folder / "build/pedalflash/default" / f"{elf}.uf2", HERE / f"{name}.uf2"); print("updated", name + ".uf2")

boot = (W / "bootloader/bootloader.bin").read_bytes()
(HERE / "INSTALL-ONCE.bin").write_bytes(boot)
def rec(addr, kind, data):
    b = bytes([len(data), addr >> 8, addr & 255, kind]) + data
    return ":" + (b + bytes([-sum(b) & 255])).hex().upper() + "\n"
(HERE / "INSTALL-ONCE.hex").write_text(rec(0, 4, b"\x08\x00") + "".join(rec(i, 0, boot[i:i + 16]) for i in range(0, len(boot), 16)) + rec(0, 1, b""))
print("updated INSTALL-ONCE.bin and .hex")
