<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RX01 (DX)

DEC's RX11 controller with its RX01, two 8-inch drives of 256K, as the DVK-2's boards behave (`src/cores/dvk`). 77 tracks, one
side, 26 sectors of 128 bytes. RT-11 calls its disks DX.

## Where it comes from

Written for Vitrine from the registers and times in DEC's RX01 documents, and from what the MC1201.01's ROM (К1801РЕ2-000) and
RT-11's DX.SYS do with them. No code was taken.

## How it works

| Register | |
|---|---|
| 177170 | bit 0 go, 1 to 3 the command, 4 the drive, 5 done, 6 interrupt, 7 data wanted or ready, 14 initialise, 15 error |
| 177172 | the bytes of the buffer, a sector and a track; when a command is done, the status |

The commands: 0 fills the buffer and 1 empties it, a byte at a time; 2 writes it to a sector and 3 reads one into it; 5 gives
the status, 6 writes a sector marked as deleted, 7 gives the code of the last error. The interrupt's vector is 264.

## Not exact

- **Initialising takes no time.** The real one sends the heads home and reads a sector, which can take over a second.
- The time for a byte of the buffer (18 microseconds) is an estimate. Steps take 6 ms and the head 25 ms to settle, as DEC says.
- The disk is laid out in double density on the emulated track, where the real one is single: nothing but the disk
  information's layout page shows it.
- A write-protected image gives an error. The real drives don't look for a notch.

## Tests

`tests/rx01_tests.cpp` (`[rx01]`): a sector written and read back, the status after initialising, errors and the interrupt.
