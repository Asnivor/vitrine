# Commodore 1541

The C64's disk drive, emulated as the computer it is: a 6502 at 1 MHz (`devices/cpu/m6502`) with 2K of RAM
and its 16K DOS ROM, two 6522 VIAs (`devices/io/via6522`), and the mechanism. It runs a cycle at a time in
lockstep with the machine it is plugged into (`cbm1541.{h,cpp}`).
The 1541-II is the same device with its own ROM (the C64's "Disk drive" setting offers both).

- **The serial (IEC) bus:** VIA1 port B, through the bus's inverters (open collector). The hardware's own
  answer to ATN (DATA pulled while ATN and the acknowledge differ) is a gate, as on the board. The device
  number comes from the jumpers on PB5 and PB6 (device 8).
- **The mechanism:** VIA2.
  - Port A: the byte read or written.
  - Port B: the stepper's two phases (half a track a step; past track 1 the head knocks the stop, as the
    DOS's bump does), the motor, the LED, write protect, the bit rate (speed zone), and SYNC.
  - CA1 and the 6502's SO pin: BYTE READY (onto SO only while CA2 enables it). CB2: read or write.
- **The head** reads the half-track under it at the bit rate VIA2 selects, 16 MHz / (4 x (16 - zone)):
  - each bit shifts through a 10-bit register;
  - ten 1s in a row is SYNC;
  - after a sync, every eighth bit completes a byte for port A, with BYTE READY.

  Writing, port A's byte goes out a bit at a time and the disk is marked written.

The mechanism and the read/write electronics are `gcr_head.*` (`CbmGcrHead`), which the 1571
(`../cbm1571`) shares, with its second head.

The disk is `floppy/media/gcr_disk.*`: 84 half-tracks of GCR bits. Its `changes` count goes up as each write
ends (the write gate closing), so the disk panel re-reads a disk the machine has written to.
- **D64:** laid out as the 1541's FORMAT writes it (syncs, headers with the BAM's disk ID, gaps, data blocks),
  with its error codes reproduced.
- **G64:** the tracks themselves.
- **Back to a D64:** a written disk's sectors can be read back as a D64 (`to_d64`).

## Where it comes from

Vitrine's own code, from:
- the 1541's schematics (Commodore's 1540/1541 service manual and schematic 1540050);
- the DOS's use of the hardware, as "Inside Commodore DOS" (Immers and Neufeld) and the ROM disassemblies
  describe it;
- the recording format as the D64 and G64 documentation (VICE's) give it.

No emulator's code is used. The ROMs are Commodore's: they stay local (`tests/data/local/firmware/c64`), as
the firmware ids `c64.1541ii` (the 1541-II's 16K) or `c64.1541.c000` and `c64.1541.e000` (the first 1541's
halves).

## Tests

`src/cores/c64/tests/c64_disk_tests.cpp`:
- a D64 made in the test (a BAM, a directory, one program) round-trips through GCR;
- with the ROMs, `LOAD "$",8` lists it and `LOAD "HELLO",8` loads and RUNs, on PAL and NTSC.

## Not yet

- The motor's spin-up and run-down: the bits come at full speed at once.
- Head settling time.
- The read clock's drift against a track recorded at another bit rate: a track is read at the selected
  rate over its stored bits, as VICE's GCR model does.
- A 1541's own sounds of a head knock in the frontend come through `DriveActivity` (the bump).
