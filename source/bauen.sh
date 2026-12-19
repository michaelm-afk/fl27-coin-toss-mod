#!/bin/sh
# Baut muenzwurf-emu.exe aus quelle/ und drittanbieter/LakeSnes (MIT).
cd "$(dirname "$0")/../drittanbieter/LakeSnes" || exit 1
# LakeSnes (unveraendert von GitHub) bekommt einen kleinen Zusatz: festgehaltene Palettenfarben fuer die Trikots in ISS.
grep -q ppuHalte snes/ppu.c || patch --binary -p0 < ../../quelle/lakesnes-cgram-halten.patch || exit 1
gcc -O2 -municode -I snes -I ../../quelle -o ../../bau/muenzwurf-emu.exe ../../quelle/muenzwurf_emu.c \
  snes/spc.c snes/dsp.c snes/apu.c snes/cpu.c snes/dma.c snes/ppu.c snes/cart.c snes/input.c snes/statehandler.c snes/snes.c snes/snes_other.c \
  -lwinmm -lgdi32 -luser32 2>&1 | grep -E "error" ; test -f ../../bau/muenzwurf-emu.exe
