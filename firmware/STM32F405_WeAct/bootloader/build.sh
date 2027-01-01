#!/bin/bash
# Rebuild bootloader.bin: Adafruit TinyUF2 0.36.0 + weact_stm32f405/ + address-guard.patch.
# Needs git, cmake, ninja, python3 and arm-none-eabi-gcc on PATH.
#   ./build.sh [--test] [work_dir]      --test: then boot it on a virtual board (pip install unicorn)
set -e
TEST=; [ "$1" = --test ] && { TEST=1; shift; }
HERE=$(cd "$(dirname "$0")" && pwd); W=${1:-$(mktemp -d)}
COMMIT=9517e55c561416a9fa20c25edd2cbfe7fd718555     # tag 0.36.0
[ -d "$W/tinyuf2" ] || git clone -q https://github.com/adafruit/tinyuf2.git "$W/tinyuf2"
cd "$W/tinyuf2"
git checkout -q -f $COMMIT
git submodule update -q --init --depth 1 lib/tinyusb lib/uf2
python3 tools/get_deps.py stm32f4
git apply "$HERE/address-guard.patch"
rm -rf ports/stm32f4/boards/weact_stm32f405 "$W/build"
cp -r "$HERE/weact_stm32f405" ports/stm32f4/boards/
cmake -S ports/stm32f4 -B "$W/build" -G Ninja -DBOARD=weact_stm32f405 -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build "$W/build" --target tinyuf2
cp "$W/build/tinyuf2.bin" "$HERE/bootloader.bin"
echo "wrote $HERE/bootloader.bin"
if [ -n "$TEST" ]; then       # second build without link-time optimisation: see test_boot.py
  sed -i 's/CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE/CMAKE_INTERPROCEDURAL_OPTIMIZATION FALSE/' ports/stm32f4/family.cmake
  rm -rf "$W/build_nolto"
  cmake -S ports/stm32f4 -B "$W/build_nolto" -G Ninja -DBOARD=weact_stm32f405 -DCMAKE_BUILD_TYPE=MinSizeRel >/dev/null
  cmake --build "$W/build_nolto" --target tinyuf2 >/dev/null
  BOOT_ELF="$W/build/tinyuf2.elf" python3 "$HERE/test_boot.py" "$W/build_nolto"
fi
