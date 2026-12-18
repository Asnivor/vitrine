<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# ADAMnet bus and Digital Data Pack image

The Coleco Adam's serial network: the master 6801 that runs the Z80's OS3/OS3 DMA, and the 6801-based devices on
the open-collector serial line (keyboard, Digital Data Pack drive, the two WD2793 floppy controllers, printer).
The bus itself is `AdamNet` in `adamnet.h`; `DdpImage` in `ddp_image.h` turns a `.ddp` file into the phase-encoded
head signal its 6801 reads.

## Origin

The device protocols, the master's DMA bridge, the keyboard matrix, the DDP waveform and the floppy controller's
port wiring follow MAME's `src/mame/coleco/adam.cpp` and `src/devices/bus/adamnet/*` (Curt Coder) and
`src/lib/formats/adam_cas.cpp` (Curt Coder), BSD-3-Clause; each file's header keeps the MAME notice, the
`Derived from` line and the `Modifications` line. The shared MC6801 core's cycle-timestamped serial line and OS3/IS3
hooks (`src/devices/cpu/m6801`) were extended backwards-compatibly for the master 6801's DMA.

## What is here

- `AdamNet` owns the six 6801/6803s and runs them cycle-accurately against the Z80's clock: each CPU has a
  timestamped TX event ring, the receiver samples are queued at the SCI's real tick times and flushed against the
  bus level at those times, and the bus is a wired-AND of every transmitter (a low level wins). The Z80 talks to
  the master 6801 through its DMA ports: P1/P4 form the 16-bit address, P2 bit 0 is `_DMA`, bit 2 `_BWR`, P3 is the
  data byte; OS3 is the Z80 bus strobe and IS3 the master's completion latch.
- Devices: keyboard (13×8 matrix on the 6801's P1/P3/P4, the keyboard firmware runs unmodified), Digital Data Pack
  (two drives, phase-encoded read and motion sense; writes are not modelled), two floppy drives (6801/6803 + WD2793
  + the core's `FloppyDrive`/`FluxDisk`, 160K/320K/720K/1.44M geometries from `adam_dsk.cpp`), printer (the real
  6801 firmware, mechanics stubbed).
- `DdpImage` rebuilds the 262144-byte `.ddp` layout as two tracks of 131 blocks (128 data blocks and three at
  128–130) with the HE headers, 16-bit checksums and 922-byte sync run, then phase-encodes the bytes as bit cells
  of 2240 ticks (1/3 µs; 70 µs at 20 ips) with a mid-cell transition 992 ticks into every 1.

## Tests

`tests/adamnet_tests.cpp` checks the DDP waveform's block layout, headers, checksums, sync run, track mapping and
length. The bus and devices are exercised end to end by the Adam core tests (`[adam]` in
`src/cores/adam/tests/adam_tests.cpp`): SmartWRITER, the keyboard, SmartBASIC from a `.ddp` and a `.dsk`, and the
disk write-back.
