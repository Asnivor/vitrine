# WD1772 (and VLSI's VL1772)

The floppy controller of the MGT +D and DISCiPLE (`cores/zxspectrum/hardware/mgt_interfaces.*`).
The SAM Coupé has one per drive. The controller is in `wd1772.{h,cpp}`; its tests are
`../../tests/wd1772_tests.cpp`.

## Where it comes from

**Written for Vitrine from the datasheet:** WD177X-00, in Jean Louis-Guerin's corrected edition
(2015). It is not ported from another emulator. It runs against the turning disk:
- address marks are found in the track's cells;
- bytes reach the data register as they pass the head, one every 32 µs in MFM, raising DRQ;
- a byte not taken in time is Lost Data;
- writes go into the track's cells where the head is.

**One behaviour comes from Fuse's `wd_fdc.c`, not the datasheet:** a Force Interrupt turns the motor
on (the datasheet is silent). The +D's ROM depends on it: RUN sends &D0 and then waits for index
pulses.

**Force Interrupt with immediate interrupt (&D8), as a real BBC Master shows it** (b2's NOP1 test,
whose results were recorded on one):
- INTRQ rises 32 µs after the command is written (b2's figure: the chip's microcode takes the
  command), not at once;
- it then clears as any INTRQ does, on a status read or a command. The datasheet says only a &D0
  clears it, but a Master's DFS runs on after a &D8, which it couldn't if the NMI line stayed high.
The +D's tests are unchanged by both.

**A Type I command with nothing to do keeps BUSY a moment, where asked (2026-12-22):** `set_type1_commit_us` makes a
restore with the head at track 0 (or a seek to the track it is on), without verify, hold BUSY that many microseconds
instead of ending as it is written. The Commodore 1581's DOS writes a restore and then waits for BUSY to rise
(`BIT $6000 / BEQ` at $CBF5 in 318045-02), so a command ended at once hung it; the 1581 sets 32 us (b2's figure for
the microcode taking a command). Off by default, so the other machines are unchanged.

**A write stopped after its last byte, where asked (2026-12-24):** `set_force_keeps_whole_sector` lets a sector whose
last byte the CPU has given go onto the disk when a Force Interrupt then ends the command. The Osborne 1's ROM (1.4x, at
0DA9h) ends its writes of several sectors with a `D0` right after the last byte, and Osborne's own diagnostic disk
(X2.04, "WRITE/READ") found the last sector unwritten. How far a real chip gets isn't measured; that the maker's ROM and
test depend on it is the evidence. Off by default.

**High density (2026-12-23):** `set_high_density` clocks the chip at 16 MHz, as the Mega STE does with Atari's own version of
it: bytes every 16 us, step rates and delays halved. Once it has been called (on or off) the chip finds nothing on a track
recorded at the other speed. Machines that never call it read any track, as before.

**A drive taken away in the middle of a field (2026-12-28):** the chip counts bytes by its own clock, so a read goes on
to its end with a byte spoilt and a CRC error, and a search goes on when the drive is back. It used to halt for good if
the drive selected had no disk turning as a byte fell due. Atari's TOS does this to programs that read the disk
themselves without setting `$43E`: it looks at the other drive's write protection for 26 us every eighth frame.

**A search begun before the drive is up to speed (2026-11-01):** with the motor already on, a Type II or III
command with h = 1 skips the six-revolution spin-up and starts its search at once, though the drive may still be
coming up to speed. Its IDs are then read as soon as the disk is there. UNI-DOS's ROM sends a Read Address
straight after the Force Interrupt that starts the motor and gives up after about 1.2 seconds; the search had
waited for ever.

**The WD2797 (2026-11-02):** `set_2797` makes it the Didaktik 40/80's WD2797, at 1 MHz. The
differences are from the WD279X datasheet, and Fuse's `wd_fdc.c` was read for how the Didaktik wires
it:
- the 1770's step rates, and 30 ms for e;
- no motor line: the interface runs the motors, and READY is tied high (status bit 7 reads 0);
- h loads the head (Type I's bit 5). A Type I with neither h nor v unloads it, as do 15 idle
  revolutions;
- the side comes from a Type II or III command's U bit (SSO), and a Type II compares the ID's side;
- Type II's L bit: 0 reads the length code as 256, 512, 1024, 128.

**The WD1793 (2026-12-11):** `set_1793` makes it the FD1793 of the Oric's Microdisc (MAME clocks it at
8 MHz / 8) and the WD1793 of Tandy's Disk BASIC cartridge (RS-DOS, the Dragon core's Color Computer), from the
WD179X datasheet: the 2797's head load, timing and READY, but
- no SSO: the interface picks the side;
- a Type II compares the ID's side only with C (bit 1) set, against S (bit 3);
- the IBM sector lengths (128, 256, 512, 1024) only.
The Didaktik's and DragonDOS's 2797 are unchanged.

The MSX, MZ-2500, FM-7, Colour Genie, Lynx, Microbee, MTX, SVI and Beta 128 moved here from `Wd1793` on 2026-12-27, for
reads at the disk's own speed. `wd1793_states.h` reads the states they saved before: it takes the track and sector
registers from the old section, and the core selects its drive, side and density again.

**The FD1771 (2026-12-13):** `set_1771` makes it the FD1771 of the TRS-80 Model I's Expansion Interface,
from the WD177X datasheet and MAME's `wd_fdc.cpp`:
- FM (single density) only: every Type II and III command selects FM, whatever the interface's density bit;
- the 1770's step rates (6, 12, 20, 30 ms);
- all four data marks (&FB, &FA, &F9, &F8), read in status bits 6 and 5 and written by command bits 1 and 0, as Tim
  Mann's notes on the TRS-80's disk images have them (the data sheet has the two status bits otherwise). TRSDOS marks
  its directory with &FA and won't take another;
- no SSO: Type II and III bit 3 picks no side (the interface's &37E0 latch does). In Type II it is the data sheet's
  `b`: set, the ID's length code is IBM's; clear, it is a number of 16-byte groups, 0 being 256 of them. The Z80NE's
  SONE checks such a sector of 16 bytes before it starts;
- the 2797's head-load and READY behaviour, because the interface's latch, not the chip, runs the drive
  motors. When the selected drive has no disk the interface reads the status as &FF, which is how the
  Level II ROM's cold start tells "no disk, start BASIC" from "boot the disk in drive 0" (its code at
  &0696).
The tests are `../../tests/wd1771_tests.cpp`.

**The WD1791/MB8876 and an inverted bus (2026-12-14):** `set_1791` makes it the Fujitsu MB8876 of the
MZ-1E05 (a WD1791): the 1793's IBM sector lengths, the 1770 step rates, external motors and head load,
and the selected drive's READY line in status bit 7 (1 = not ready: no disk, motor off or still spinning
up; the MZ-1E05 boot ROM polls it at &F12C). `set_inverted_bus` complements every register read and write
as it crosses the interface, as the MZ-1E05's inverted controller data bus does. Both are off by default,
so the 1770/1772/2797/1771 users are unchanged. The tests are in `../../tests/wd1772_tests.cpp`.

**The drive's READY (2026-12-24):** `set_drive_ready` gives any part the selected drive's READY line, as the Olivetti M20
wires its FD1797: status bit 7 is 1 while the drive isn't ready, and a Type II or III command then ends at once with
INTRQ, as Western Digital's data sheet says. `set_1791` alone keeps its older behaviour, where the command waits.

## Not modelled

- FM (single density): no marks are found, so commands end in Record Not Found.
- Write precompensation.
- The delay of 16-32 µs before a register written can be read back.

The interface around the chip chooses the drive and side.

**Read Address's end (2026-10-19):** BUSY stays set for a byte's time after the sixth byte reaches the data register (the CRC is checked then), as Read Data's does. The 1581's DOS reads an ID with a loop that leaves as soon as BUSY drops; ending the command with the last DRQ lost the sixth byte.
