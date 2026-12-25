<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# uPD765 (and the 8272, WD37C65)

NEC's floppy controller, as the Amstrad CPC and the Spectrum +3 have it
(`cores/amstradcpc/machine.h`, `cores/zxspectrum/hardware/disk_controllers.h`), and the Didaktik 80's
MDOS 2 board as its WD37C65B (`cores/zxspectrum/hardware/mgt_interfaces.*`). The controller is in
`upd765.{h,cpp}`; its tests are `../../tests/upd765_fdc_tests.cpp` and
`../../tests/upd765_command_set_tests.cpp`.

## Where it comes from

A C++ rewrite of CPCHawk's uPD765 (the user's own code). Its behaviour is checked against Kevin
Thacker's FDC test suites, as run on a real 6128, and against Arnold; the notes are carried into the
comments. The tests in `upd765_fdc_tests.cpp` derive from BizHawk's `Upd765FdcTests.cs` (MIT).
- The host maps ports to `read_status()` (the MSR), `read_data()` and `write_data()`, and calls
  `clock()` as the CPU runs.
- Drives are attached by pointer. Two unit numbers may name one drive (the CPC wires a single select
  line).
- The disk turns under the head: sectors are found in the track's cells, bytes are paced, and a byte
  not taken in time is Overrun.

## Density

The command's MF bit picks MFM or FM (2026-11-03): the track is decoded, written and formatted with
`mfm_format` or `fm_format`, and its bytes paced at 16 or 32 cells. Marks of the other density
aren't seen, so an FM command on an MFM track ends Missing Address Mark, as on the chip.

The data separator is the board's, not the chip's. `fm_reads = false` (2026-11-04) models one that
recovers MFM only, as on the CPC and the +3: an FM command then finds no address mark on any track,
FM-formatted or not, though an FM FORMAT still writes its track (Kevin Thacker's `fdc_gen` and
`fdc_read` on a 6128: "read id fm on fm" ends MA). Both machines set it; it defaults to true.

## DMA mode

SPECIFY's ND bit is honoured (2026-11-04). In DMA mode the MSR never shows bit 5 (NDM) or a byte for
the CPU during execution. The CPC and the +3 have no DMA controller, so a read in DMA mode moves no bytes
and ends ST0 &40, ST1 &20, ST2 &20 (Kevin Thacker's `fdc_read` on a 6128, /DACK through a resistor); a
write ends Overrun (untested). The chip starts in non-DMA mode, as both ROMs set it. Not modelled: the
suites' readme says that on a CPC every read after DMA mode has been on errors, even once it is off
again (the CPC+ overruns instead), cause unknown.

## Sense Interrupt and the interrupt line

SENSE INTERRUPT STATUS acknowledges the interrupt; it never raises one of its own (2026-12-13). The
result phase of every other command pulls the line, and reading the result's first byte drops it, but a
Sense Interrupt with nothing pending just reports IC = 10 (ST0 &80) and leaves the line low. This
matters to a host that wires the FDC's interrupt to INT and checks for it with Sense Interrupt, as the
Amstrad PCW9512's CP/M does: raising the line for the Sense Interrupt's own result interrupts the host
with the command it is using to find an interrupt, and its transfer routine then reads the result out
from under itself.

## FORMAT's sector count

SC 0 formats 256 sectors (2026-11-04): the count wraps, and the chip asks for 1,024 ID bytes (Kevin
Thacker's `fdctest3`, "format (all SC)", tested by the author on a 6128). As for any SC, every ID is
asked for even when the track can't hold them. Vitrine had ended the command at once.

## A FORMAT longer than the track

A FORMAT that doesn't fit one revolution wraps (2026-11-04). The chip doesn't look at the index hole while
it writes a data field, so the write runs on round the track over its own start; after the last sector's
gap it writes gap bytes up to the next index. The track left is the last revolution written (100,000
cells at 300 rpm), so the first IDs are overwritten. Kevin Thacker's suites make their unreadable
"formatted unformatted" track this way, one N = 7 (16K) sector, and READ ID on it ends Missing Address
Mark; Vitrine had kept the ID readable on a longer-than-real track. Disc images keep their own track
lengths; only FORMAT wraps.

**The gap (2026-12-24):** with `uses_format_gap` FORMAT leaves the gap that the command's GPL asks for, and a track
written to is laid out again within a revolution. Without it the gap is always 78 bytes: right for nine sectors of 512,
but sixteen of 256 then need 6,482 bytes of the 6,250 there are, and FORMAT writes over the first. The QX-10 sets it
(Epson's own diagnostic disk formats each track so, with GPL 36h, and then writes sector 1). The others are as they were.

## Control Mark with SK

A sector that SK skips sets CM in ST2 all the same (2026-12-24), as the data sheet's table for the SK bit says. Electronic Arts' loader
on the IBM PC (*Super Boulder Dash*) depends on it: it reads a deleted sector through the BIOS, which always sets SK. Sectors past the one that TC
stops in don't count. It had been left clear.

## A CRC error in the ID

READ DATA ends at a sector whose ID has a CRC error (2026-12-24): DE without DD, no data moved, its data mark not looked at. The data sheet says
so, and the same loader checks for exactly ST0 &40, ST1 &20, ST2 0. The data had been transferred.

## SPECIFY's times

In the 4 MHz chip's units (2026-11-04): SRT 2-32 ms, HLT 4-508 ms, HUT 32-512 ms, twice the datasheet's
8 MHz figures. The CPC and the +3 clock the chip at 4 MHz, and the WD37C65B board runs at the same
250 kbit/s. A 6128's `fdc_seek` results confirm it (docs/fdc-suites.md).

## Wiring options

- **`ready_tied` (2026-11-03):** the READY input tied high, as on the Didaktik 80's MDOS 2 board
  (MAME's `set_ready_line_connected(false)`). Seeks and Sense Drive Status see every fitted drive
  ready, with or without a disk or its motor, and no ready change interrupts. A read or write still
  needs the disk turning; without one it ends in Not Ready.
- **`ready_all_units` (2026-12-19):** READY high for all four unit numbers, fitted or not, as on a PC-style board
  (the Archimedes A5000's 82C710 and the ARM250 machines' 82C711). Leaving reset, the polling reports every unit
  ready, so four Sense Interrupts give C0 to C3; RISC OS 3.11's ADFS waits for them.
- **`data_rate_kbps` (2026-12-19):** the data rate the board's separator is set to (the 82C710's CCR: 500, 300, 250
  or 1000 kbit/s; 0, the default, means any). A track recorded at a rate more than a fifth away reads no address
  marks (MA), as a double-density disk does at 500 kbit/s; ADFS on the A5000 tells densities apart that way.
- **`drq()`:** the DMA request line during an execution phase, for a host that polls it (the A5000's FIQ).

## TC

`terminal_count()` (2026-12-13) is the TC input, for a machine that wires it (the Amstrad PCW's gate array; the CPC
and the +3 don't). Pulsed in a read or write's execution phase, the transfer stops after the bytes taken (a read
stopped in a sector or the gap after it finishes inside the chip) and the command ends as a normal termination:
IC 00, no EN, the next sector's R, or C + 1 and R 1 after EOT (the datasheet's table for MT = 0). Pulsed once a
transfer has ended but before its result is read, the same: this model ends a transfer a little sooner than the chip
would notice TC. A real error (DE, OR...) stands; ND doesn't when the missing sector comes after the ones taken, as
the chip never looks for it (the PC AT's BIOS reads with EOT 15 whatever the disk). The state section is version 3 (it holds the TC seen); version
2 states still load.

## DMA transfers for the Hector Disc II (2026-12-19)

SPECIFY's ND bit 0 puts the chip into DMA mode, as the Hector HRX's Disc II board uses it: the
chip asks for or offers each execution byte on the DRQ line (`FdcHost::on_fdc_data_request`) and
the host takes or supplies it with `dma_read()` / `dma_write()` (the Disc II's Z80 NMI handler
reads and writes its port &70). The MSR keeps showing no execution-phase byte for the CPU, as
before. In write and format commands a byte taken clears DRQ and the chip raises it again on its
next clock, giving the host an edge per byte. The state section is version 4 (it holds the DRQ
line and the one-cycle re-request flag); version 3 states still load. Non-DMA users are unchanged
and receive no DRQ callbacks. Tests: the Hector disk tests in `src/cores/hector/tests/`.

## For the IBM PC (2026-12-22)

- **`nested_ids`** (off unless a machine sets it): READ DATA and READ ID find an address mark inside another sector's
  data field, as the chip's search does; it looks at every mark that passes the head. *Championship Lode Runner* keeps
  sectors 9 to 16 there.
- **READ A TRACK ended by TC** ends normally (IC 00, no EN) and keeps DE and ND, as a normal end by TC does elsewhere.
- **READ DATA stopped by TC** no longer reports an error of a later sector that this model had already collected but whose bytes
  the host never took. *BurgerTime* has a damaged sector after the one it reads.
- **`waits_for_disk`** (off unless a machine sets it): on a PC READY is tied high, so with no disk, or the motor off, a
  command that reads or writes finds no index pulses and never ends. The BIOS gives up by its own clock and resets the
  chip ("drive not ready", 80h). The Tandy 1000 SX's BIOS takes the NR this model gave before for success.

## The 82077's commands (2026-12-24)

`i82077` (off unless a machine sets it) adds the commands that Intel's 82077 and the combined I/O chips after it have:
DUMPREG, PERPENDICULAR MODE, CONFIGURE and LOCK, with 90h as VERSION's answer. RISC OS 3.5's ADFS sends CONFIGURE first
of all; refused, it left a result byte unread and RISC OS jumped through zero as it started. The settings are kept and
given back by DUMPREG, and change nothing in this model: it has no FIFO, and implied seeks (CONFIGURE's EIS) aren't
done. A state holds them only for a machine that sets the option.

Without DMA the INT pin also rises for each byte of a transfer. `int_pending()` is only the interrupts that Sense Interrupt
or a result ends; a machine whose program waits for bytes by the pin (the Bondwell 12 and 14) reads `int_line()`, and one that counts its edges (the CoBra, whose CTC
does) sets `paced_writes` as well, so that the line falls between a write's bytes.

A seek to the cylinder where the head already is, or a recalibrate at track 0, takes a step's time and not the head's
settling time (2026-12-25): there is no movement to settle from. Ended at once, its interrupt came before the programs of the
M5's FD-5, the alphaTronic PC and the PC-6601 were ready for it.
