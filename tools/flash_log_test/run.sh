#!/bin/sh
# Tests bsp/flash_log.c on the PC.  The copy makes it pick up stub/board.h instead of the real one.
set -e
cd "$(dirname "$0")"; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
cp ../../firmware/STM32F405_WeAct/bsp/flash_log.[ch] stub/board.h test.c "$d"
gcc -O1 -Wall -Wextra -D_GNU_SOURCE "$d/test.c" -o "$d/t"; "$d/t"
