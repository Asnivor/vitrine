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

`tests/cbm1541_tests.cpp` (`[cbm1541]`), the drive on its own:
- the head (`CbmGcrHead`) on a D64 made in the test: every sector of tracks 1, 18, 25 and 35 found after its SYNC,
  its header and data block decoded from GCR with the right track, ID and checksums; a revolution takes 200 ms at
  each zone's bit rate; the stepper's phases, the stop at track 1 and the rattle of a bump; written bytes read back,
  and a write-protected disk keeps its bits;
- the whole drive with its DOS (the 1541-II's ROM and the first 1541's two halves, local: they SKIP without them),
  on a serial bus driven by hand at the C64 KERNAL's pace (`tests/support/cbm_drive_host.h`): it boots and reports
  `73,CBM DOS V2.6 1541`; ATN is answered on DATA at once by the hardware; `LOAD"$"` and `LOAD"HELLO"`; a U1 block
  read of a sector in each speed zone lands the head on the right half-track; a SAVE writes back (`to_d64`) and
  reads again; a write-protected disk answers `26, WRITE PROTECT ON`; a second disk with the same ID is seen as a
  new disk; the jumpers make it device 9; a state saved mid-LOAD carries on to the same bytes in another drive, and
  two drives driven alike stay identical.

`src/cores/c64/tests/c64_disk_tests.cpp` (and the C16, VIC-20 and C128 cores' tests) use it in a machine:
- a D64 made in the test (a BAM, a directory, one program) round-trips through GCR;
- with the ROMs, `LOAD "$",8` lists it and `LOAD "HELLO",8` loads and RUNs, on PAL and NTSC.

## Faults found by the tests (2026-12-22)

- **A disk change went unseen.** The DOS notices a new disk only by the write-protect sensor changing, which on the
  real drive happens as the disk's edge passes the light going in or out. Here the sensor read only the disk's own
  tab, so swapping one unprotected disk for another with the same ID left the DOS working from the first disk's BAM
  (a directory showed the old name; a SAVE would have allocated from the wrong BAM). `CbmGcrHead` now keeps the
  sensor dark for a quarter of a second after an insert or an eject (`write_protect_sensed`), as the 1551's model
  already did; the 1571 shares it. (State: the `Cbm1541` section is version 3, with the time left.)
- **The stepper turned from the last phase, not from the head.** Held against the stop at track 1 by the phases of
  a bump, the head was moved in as soon as the phases came back round, and could finish half a track out. It now
  turns from the phase of the half-track it is on: the phase beyond track 1 knocks, the opposite one does nothing,
  and the next pulls it in (the rattle a bump makes).

## Not yet

- The motor's spin-up and run-down: the bits come at full speed at once.
- Head settling time.
- The read clock's drift against a track recorded at another bit rate: a track is read at the selected
  rate over its stored bits, as VICE's GCR model does.
- A 1541's own sounds of a head knock in the frontend come through `DriveActivity` (the bump).
