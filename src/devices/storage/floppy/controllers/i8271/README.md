<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8271 floppy disc controller

The BBC Micro Model B's original disc controller (with Acorn DFS 0.90 or 1.20), at &FE80-&FE87.

**Ported from:** beebjit by Chris Evans (github.com/scarybeasts/beebjit), `intel_fdc.c`, GPL-3.0.
beebjit's model comes from decapping the chip and reverse engineering its microcode, so it runs as the
chip's ROM does:
- the 32 internal registers, with parameters, counters and drive registers where the ROM keeps them;
- the command, parameter and result handshakes; SPECIFY, READ/WRITE SPECIAL REGISTER, READ DRIVE STATUS;
- seeks against the step rate and the bad-track registers, then the head load and settle;
- a bit processor fed the disc's FM flux 2 µs at a time (32 cells per 64 µs), which syncs on the
  1010... of the &00 bytes and finds the marks by their missing clocks;
- an NMI for each byte (the BBC has no DMA: DMA mode ends with "late DMA", as on the machine);
- READ, READ ID, VERIFY, WRITE (deleted data too) and FORMAT, writing the flux as it passes.

## The flux adapter (Vitrine's)

beebjit's disc layer hands over 32 pulses every 64 µs; here `clock()` reads the cells the head has passed
on the selected drive's track (the `FluxDisk` cells, 2 µs each, laid out as `fm_format.h` writes them).
Writes go into a working copy of the track, put back on the disc when the write gate closes or the head
moves. Timers count CPU cycles.

The drive outputs map as on the BBC: SELECT0/1 pick the drive, SIDE the head, LOAD HEAD runs the motor.

## Tests

The BBC core's boot tests load a DFS disc through it (`src/cores/bbcmicro/tests/`).
