<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fixes for AIHawk to backport

A running log of what Vitrine has found and fixed in behaviour that AIHawk shares, written to be
handed to whoever maintains AIHawk. Each entry names the AIHawk file it concerns, what is wrong there,
what Vitrine changed, and the evidence. Vitrine's commit is filled in once pushed.

**Last updated: 2026-12-25 02:40 +0000**

**For the reader:** entries are newest first, and each one is headed by when it was logged
(`YYYY-MM-DD HH:MM`, UK time, offset shown). Note the newest timestamp you have dealt with. When
you come back, take only the entries logged after it. An entry that is later amended (a commit
hash filled in, a correction) keeps its own timestamp and gets an "Amended <timestamp>" line, so
also look for amendments newer than your mark.

AIHawk paths are relative to `D:\Repos\AIHawk`. Vitrine's are relative to its repository.

---

## 2026-12-23 07:26 +0000: uPD765: a write that TC ends before a sector that isn't there

**What:** WRITE DATA with an EOT beyond the track's last sector, ended by TC after that last sector's last byte, reported ND:
the model looks all the sectors up first. The chip never gets to the missing sector, so the command ends normally. The PC AT's
BIOS writes 720 KB disks with EOT 18, and DOS gave "Sector not found writing drive A".

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `terminal_count`. Relevant to BizHawk only where a machine
wires TC (its CPC and +3 don't).

**Evidence:** `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`; the IBM PC core's clones copy files to 720 KB disks.

## 2026-12-23 00:42 +0000: uPD765: READ A TRACK by TC, and a later sector's error after TC

**What:** two results of a command that TC ends. READ A TRACK ended as an abnormal termination with EN, though TC came; it
should end with IC 00, no EN, and DE or ND kept. READ DATA reported the DE, DD or CM of a sector after the last one the host took,
because the model collects sectors ahead of the transfer.

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`. Relevant to BizHawk only where a machine wires TC (its
CPC and +3 don't).

**Evidence:** `src/devices/storage/floppy/tests/upd765_command_set_tests.cpp`; *Crossfire* and *BurgerTime* on the IBM PC core
pass their protection checks.

## 2026-12-22 12:55 +0000: uPD765: multi-track across the heads, and which results raise INT

**What was wrong:** three points of `src/BizHawk.Emulation.Cores/`'s uPD765 (the one the CPC, +3 and PCW share), from
which Vitrine's was written:
- a read or write with MT set ended at EOT on side 0. The chip goes on from sector 1 of side 1, and its result names
  the next sector by the data sheet's table (H flips, and C steps only after side 1);
- the results of Sense Drive Status, of Version and of an invalid command raised INT. The data sheet gives INT only to
  the result phase of the commands that move data or read an ID, to a finished seek and to a change of ready;
- a pending seek or ready interrupt held INT up through the next command, so the handler could take it for that
  command's result. The line now falls when a command starts and rises again when the chip is idle and it is unsensed.

**Evidence:** the X68000's IPL ROM. It polls for Sense Drive Status's result with the FDC interrupt enabled, and hung
at FF89E4 when the interrupt handler took the byte. Its disks are read a cylinder at a time with MT. The CPC and the +3
don't wire INT, so there only the MT change can show.

**Vitrine commit:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp` (`continue_on_second_side`,
`enter_result_prepared`, `begin_command`, `poll_ready`), tests in
`src/devices/storage/floppy/tests/x68000_format_tests.cpp`; the commit "Devices: uPD765: MT, the
8 MHz clock, the uPD72065, and INT only where the data sheet has it" (27ce38e).

---

## 2026-12-16 08:16 +0000: Z80AOpt: IM 0 with a driven data bus executes the byte

**What was wrong:** `src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/Z80A.cs` (the IM 0 case of the interrupt response)
sends any bus value other than &FF to `INTERRUPT_0` in `Interrupts.cs`, still the old stub: an acknowledge, then
`RD_INC, ALU, PCl, PCh`, which reads and skips the byte at PC and takes no interrupt. The &FF path (RST 38 at IM 1's
timing, commit 90d63375b) is right and is unchanged.

**Found with:** NEC's PC-80S31 disk unit, whose ROM waits in IM 0 with EI/HALT for each byte (02FE) while the board
puts a NOP on the bus: the stub skipped the IN after the HALT. In CPCHawk the Plus ASIC's vector reaches the same
path if a cartridge enables interrupts in IM 0.

**Fix:** keep the bus value (`Regs[DB]`) and decode it as the next instruction after a 6 T-state acknowledge (an M1
with two wait states, Zilog's "Mode 0"; MAME z80.cpp), through a new micro-op that calls `FetchInstruction` with
`opcode = Regs[DB]` and steps neither PC nor R (the acknowledge's refresh already stepped R). NOP: 6 T-states,
resumes after the HALT. RST p: 13 T-states, the unstepped PC pushed, MEMPTR = p. Vitrine:
`src/devices/cpu/z80/z80_interrupts.inl` (`INTERRUPT_0`), `z80.h` (`OP_DB`), `z80_execute.inl`, tests in
`src/devices/cpu/z80/tests/z80_interrupt_tests.cpp`. Commit: 0ace135.

---

## 2026-12-13 11:30 +0000: CSW v2: read the whole pulse stream, not one byte a pulse

**What was wrong:** BizHawk's `CswConverter` (and the TZX CSW block, 0x18) sizes the decoded buffer by the header's
pulse count. A pulse longer than 255 samples is five bytes in the RLE stream (a zero, then a 32-bit length), so a
recording with long pulses (silences, slow tapes) has more bytes than pulses: a Z-RLE file fails to inflate into the
short buffer, and an RLE one is cut off at the pulse count's length.

**Found with:** TOSEC's Acorn Atom CSWs (Z-RLE, 300-baud tapes with long silences), which would not open.

**Fix:** decode the whole stream (RLE: all of it; Z-RLE: inflate to its full size) and stop at the pulse count while
walking it. `src/devices/storage/tape/formats/tape_formats.cpp` (`csw_v2_pulses`).

**Test:** "CSW v2 reads every pulse when long pulses make the stream longer than the count" in
`src/devices/storage/tape/tests/tape_tests.cpp`, RLE and Z-RLE.

**Watch for:** the same pattern anywhere a CSW or TZX block 0x18 is decoded into a buffer of `pulses` bytes.

**Vitrine commit:** (this commit).

## 2026-11-04 19:33 +0000: uPD765: a FORMAT longer than the track keeps its first ID readable

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`, `FinalizeFormat` writes
`StandardMfmFormat.BuildStandardTrack(list)`, a track as long as its contents. One N = 7 sector (16K of
data) makes a track of about 2.6 revolutions with its ID intact, so READ ID reads it.

**Hardware:** the chip doesn't stop at the index hole during a data field: the write runs on round the
track over its own start, then gap bytes up to the next index. What is left is the last revolution
written, the ID overwritten. Kevin Thacker's suites rely on it for their "formatted unformatted" track
(`format_test_disk` formats track 8 with N 7, SC 1); on a 6128 READ ID there ends ST0 &40, ST1 &01 (MA).

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `wrap_format`): a
formatted track longer than 100,000 cells is extended with gap bytes to a whole number of revolutions and
the last revolution kept. Unit test: "uPD765 Format longer than a revolution wraps over its own start" in
`src/devices/storage/floppy/tests/upd765_fdc_tests.cpp` (one 16K sector: READ ID MA; nine 512-byte
sectors: all read back). fdc_read's two "read id (formatted unformatted)" tests now get the MA status
bytes; they still fail on the D765A's CHRN and a third round the +3 build never records
(`docs/fdc-suites.md`).

**Watch for:** formats that only just overflow (ten or eleven 512-byte sectors) now lose their first
sectors, as on a drive.

**Vitrine commit:** 56a0d6b.

---

## 2026-11-04 16:10 +0000: Floppy: a blank (all-unformatted) EDSK reads as no disc

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Converters/CpcDskConverter.cs` skips an Extended DSK's
unformatted tracks (a size of 0 in the table), so the flux disk's cylinder count comes only from formatted
ones; `src/BizHawk.Emulation.Cores/Floppy/FloppyDrive.cs:120`, `Ready => Disk != null && MotorOn &&
Disk.Cylinders > 0`. A blank image has no cylinders, so the drive is never ready and the disc can't be
formatted on the machine.

**Hardware:** a blank disc in a turning drive is ready; READ ID on it ends Missing Address Mark.

**Vitrine's change** (`src/devices/storage/floppy/media/flux_disk.{h,cpp}`, `formats/dsk/dsk_format.cpp`):
`FluxDisk::declare_geometry` records the image's declared tracks and sides without adding tracks, and the
DSK loader calls it, so a blank 40-track EDSK is a 40-cylinder disc with no tracks. Unit test: "A blank
EDSK (every track unformatted) is a 40-track disc, and a drive holding it is ready" in
`src/devices/storage/floppy/tests/floppy_tests.cpp`. Found running Kevin Thacker's FDC suites on a blank
test disc, as they expect.

**Watch for:** an image whose trailing tracks are unformatted now has its declared cylinder count, so seeks
there find unformatted tracks (MA) rather than no disc; written back, those tracks stay size 0.

**Vitrine commit:** af279e6.

---

## 2026-11-04 14:30 +0000: uPD765: SPECIFY's ND bit (DMA mode) is ignored

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`, `DoSpecify` decodes ND
(`_nonDma`) and saves it, but nothing reads it: a READ DATA in DMA mode transfers through the data
register as in non-DMA mode, with MSR bit 5 set.

**Hardware:** in DMA mode the uPD765A hands bytes over by DRQ/DACK, so the MSR never shows bit 5 (NDM,
"non-DMA mode execution") or RQM for a data byte. The CPC and the +3 have no DMA controller. Kevin
Thacker's `fdc_read` "read data (msr bit 5) (dma)" on a 6128 (/DACK through a resistor) reads the MSR as
&10 (busy only), moves no bytes, and ends ST0 &40, ST1 &20, ST2 &20 (Data Error in the data field), C H R
N unchanged. The suite's other table, for /DACK tied to +5 V, ends ST1 &10 (Overrun). The suites' readme
agrees (a CPC gives a read error in DMA mode, a CPC+ an overrun) and adds that on a CPC every read after
DMA mode has been on errors, even once it is off again, cause unknown; Vitrine doesn't model that.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.{h,cpp}`): `read_status` clears
EXM, RQM and DIO during execution in DMA mode, so nothing reaches the CPU and the command ends through the
usual byte-not-taken path; `overrun()` ends a read in DMA mode Data Error / Data Error in Data Field
instead of Overrun. Writes in DMA mode keep Overrun (nothing tests them). `non_dma_` now starts true: the
chip's power-on state isn't documented, both ROMs SPECIFY ND = 1, and a machine restored without the
ROM's SPECIFY would otherwise stop reading. Unit test: "uPD765 in DMA mode with /DACK held off moves no
bytes and ends Data Error" in `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`.

**Watch for:** the power-on default. If AIHawk's `_nonDma` starts false, as Vitrine's did, honouring ND
without changing the default would break any state that never saw a SPECIFY. Nothing on the ROMs uses
DMA mode, and on hardware a loader that did would fail the same way.

**Vitrine commit:** af279e6.

---

## 2026-11-04 13:35 +0000: uPD765: FORMAT with SC = 0 formats nothing, but the chip formats 256 sectors

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`, `DoFormat`: `if (sc == 0)` ends
the command at once with a normal result, asking for no ID bytes.

**Hardware:** SC is an 8-bit count that wraps, so 0 is 256 sectors: the chip asks for 1,024 ID bytes.
Kevin Thacker's `fdctest3` "format (all SC)" and "format (FM) (all SC)" count the bytes the FORMAT takes
for every SC, and the author's note on them, after running them on a 6128, is "TESTED (SC=0 -> 256, all
others SC -> SC)". As for any SC, every ID is asked for even when the track can't hold that many sectors.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `do_format`): SC 0 is
taken as 256, and the early return is gone. Unit test: "uPD765 Format with SC = 0 formats 256 sectors"
in `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`.

**Watch for:** nothing on the ROMs, which never format with SC 0. A protection that formats with SC 0
now takes its 1,024 bytes and writes the track as the chip does.

**Vitrine commit:** af279e6.

---

## 2026-11-04 09:30 +0000: uPD765: the CPC's and +3's data separators read MFM only, so FM commands find nothing

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`. Every command reads MFM
whatever its MF bit (the entry of 2026-11-03 22:25 below), so an FM READ ID or READ DATA on a CPC or +3
finds sectors.

**Hardware:** the uPD765A can read either density, but the bits reach it through the board's data
separator, and the CPC's and the +3's recover MFM only. On a 6128, Kevin Thacker's `fdc_read` "read id
fm on fm" (an FM FORMAT, then an FM READ ID) ends ST0 &40, ST1 &01 (Missing Address Mark), as do "mfm on
fm" and "fm on mfm": an FM command sees no address mark on any track, FM-formatted or not. The FM FORMAT
itself completes normally (the write path doesn't go through the separator).

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.{h,cpp}`): a wiring option,
`fm_reads` (true by default), which the CPC (`src/cores/amstradcpc/machine.cpp`) and the +3
(`src/cores/zxspectrum/hardware/disk_controllers.cpp`) set to false. With it off, the track decoders
return nothing for an FM command, so READ ID, READ DATA, SCAN and READ TRACK end MA; FORMAT still
writes FM. No state change (it's wiring, set at construction). Unit test: "uPD765 on an MFM-only data
separator finds nothing in FM" in `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`.

**For AIHawk:** the simplest fix is the same rule: on the CPC and +3, a read command with MF clear ends
MA without looking at the track. The result's CHRN on hardware is whatever the chip's registers last
held (the open "drifting CHRN" item); Vitrine gives zeros, so `fdc_read`'s four FM READ ID tests now
match the status bytes but still fail on the CHRN.

**Watch for:** nothing on the ROMs, which issue MFM commands only. A protection that reads FM sectors
on a CPC or +3 can't have worked on hardware, so none should rely on it.

**Vitrine commit:** `4ad82d8`. Amended 2026-11-04 11:05 +0000: commit filled in.

---

## 2026-11-04 04:30 +0000: uPD765: SPECIFY's times are in the 8 MHz units, but the CPC and +3 clock it at 4 MHz

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`, `DoSpecify`: `_srtMs = 16 -
(SRT)`, `_hltMs = HLT * 2`, `_hutMs = HUT * 16`. Those are the datasheet's figures for an 8 MHz clock.

**Hardware:** the CPC and the +3 clock the uPD765A at 4 MHz (16 MHz / 4; MAME's `amstrad.cpp` and
`specpls3.cpp` both), for 250 kbit/s MFM, which doubles every time: SRT 2-32 ms, HLT 4-508 ms, HUT
32-512 ms. Kevin Thacker's `fdc_seek` "specify (step rate time)" on a 6128 counts 300 Hz interrupts
during a 20-step seek for each SRT: &C5 at SRT 0 is 657 ms, which is 20 steps of 32 ms plus the EME-150's
15 ms settle, and the count falls about 12.5 (41.7 ms, 2 ms a step) per SRT unit until the drive's 12 ms
floor takes over. With 8 MHz units the steps were half as long.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `do_specify`): the
three times are doubled. `fdc_seek` "specify during seek" now passes too; "specify (step rate time)"
can't pass on a +3 (its table counts the CPC's 300 Hz interrupts), but its 50 Hz counts are now 31, 29,
27, 25... against the table's 32.8, 30.7, 28.7, 26.7 scaled to 50 Hz (16, 15, 14... before). Unit test:
"uPD765 SPECIFY's step rate is in 2 ms units, as the 4 MHz chip on a 6128 or +3 (fdc_seek)".

**Watch for:** seeks and head loads now take twice as long, so disk loads take a little longer; that
is the real machine's timing.

**Vitrine commit:** `ff7fdb9`. Amended 2026-11-04 05:50 +0000: commit filled in.

---

## 2026-11-04 01:40 +0000: uPD765: READ DATA ending on a deleted sector at EOT gives no End of Cylinder

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`, `DoReadData`:
`if (crcError || (markMismatch && !readDeleted)) break;` comes before the EOT check, so a READ DATA whose
last sector (R = EOT) is deleted ends with ST0 &00, ST1 &00, ST2 &40.

**Hardware:** Kevin Thacker's `fdc_write` "write data & write deleted data (change data mark)", whose
expected table was taken on a 6128: after WRITE DELETED DATA to R = EOT = &41, READ DATA of it gives
ST0 &40, ST1 &80 (EN), ST2 &40 (CM). The sector is read, and the command ends as it would at EOT.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `do_read_data`): the
control-mark stop sets EN when the sector is EOT (the abnormal-end code follows from EN). Mid-run (R
below EOT) it still stops without EN, as before; no hardware result says otherwise. Unit test: "uPD765
Read Deleted Data reads a deleted sector; Read Data flags its Control Mark" now checks ST1 &80 and ST0
&40. The `fdc_write` test passes; no other suite verdict changed.

**Vitrine commit:** `38b68c8`. Amended 2026-11-04 03:45 +0000: commit filled in.

---

## 2026-11-03 22:25 +0000: uPD765: the MF bit is ignored, so FM commands read and write MFM

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`. `_mf` is decoded from the
command byte and saved, but never used: every command decodes and builds tracks with
`StandardMfmFormat`. An FM FORMAT lays down MFM, an FM READ finds MFM sectors, and an MFM command
reads an FM track as if it were MFM-blank.

**Hardware (NEC datasheet):** MF selects the recording mode. In FM the chip looks for FM address marks
(clock &C7) at half the data rate, and doesn't see MFM's A1-sync marks; in MFM the reverse. A
command of the wrong density for the track finds no address mark (MA, or ND by the second index).
Kevin Thacker's `fdctest3` has FM groups ("read data (all dtl) (FM)", FM READ ID, FM FORMAT) that
expect this.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.cpp`): every place that
decoded or built a track now goes through `decode_locations`, `decode_all`, `track_sectors` and
`build_track`, which take `mf_` and use `mfm_format` or `fm_format` (the FM layer the BBC's
controllers already use: 32 cells a byte on the same tracks). READ TRACK reads with an
`FmTrackReader` in FM. The byte pacing (`byte_cycles_`) uses 32 cells a byte in FM, 16 in MFM. No
state change: `mf` was already saved. Unit test: "uPD765 FM: the MF bit picks the density; marks of
the other aren't seen" in `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`.

**Watch for:** nothing on the +3 or CPC ROMs, which only issue MFM commands (&46, &45, &4A, &4D...).
A protection that reads FM sectors now works; one that relied on an FM READ ID failing on an MFM
track behaves as on hardware. (But on the CPC and +3 no FM read finds anything: see the entry of
2026-11-04 09:30.)

**Vitrine commit:** `d5999fd`. Amended 2026-11-04 00:45 +0000: commit filled in. Amended 2026-11-04
09:30 +0000: the CPC and +3 read no FM at all (the newer entry).

---

## 2026-10-31 14:20 +0000: ZXHawk: locking 7FFD drops the shadow screen

**Where:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ZXSpectrum128K/ZX128.Memory.cs` (the
screen fetch: `if (SHADOWPaged && !PagingDisabled)`), and the same test in the +2A/+3's and the Pentagon's memory.

**The fault:** bit 5 of 7FFD only locks the latch against later writes; the ULA goes on taking the screen from the
latched bit 3. With `&& !PagingDisabled`, a write that selects the shadow screen and locks the paging in one go
(&2F) shows bank 5 instead of bank 7. Fuse keeps the shadow screen. Found with Paul Farrow's ZX81 emulator cartridge
for the Spectrum 128 (fruitcake.plus.com), which does exactly that and drew a blank screen.

**What Vitrine did** (`src/cores/zxspectrum/machine/models.cpp`): the screen fetch and the snow bank use
`shadow_paged` alone, on every model. Test: "ZX Spectrum: locking 7FFD keeps the shadow screen it selects".

For AIHawk: drop `&& !PagingDisabled` from the screen fetch on each model. Software that never locks with bit 3 set
(nearly all) is unaffected.

Vitrine commit: 80702a2.

## 2026-10-31 10:40 +0000: ZXHawk: the Pentagon starts in TR-DOS

**Where:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/Pentagon128K/`, the reset paths
(`HardReset`, `SoftReset`), where `TRDOSPaged` is left false.

**The fault:** on the Pentagon, /RESET sets the Beta interface's DOS flip-flop, so the machine starts with TR-DOS
paged in; TR-DOS sets itself up and goes on to the 128 ROM. Fuse starts its Pentagon this way ("bootstrap into the
TR-DOS ROM"). ZXHawk starts in the 128 ROM directly.

**What Vitrine did** (`src/cores/zxspectrum/machine/`): a model hook `dos_at_reset()` (true for the Pentagon) sets
`trdos_paged` at power-on, the Reset button and the reset line. The paging rule is unchanged (in at &3Dxx while the
48 BASIC ROM is selected, out on running above &3FFF). TR-DOS 6.04, 5.03 (two variants) and MiSTer's 5.04T build
all reach the 128 menu, about 20 frames later than before.

For AIHawk: set `TRDOSPaged = true` in the Pentagon's resets. Pentagon movies will desync (their start is about 20
frames longer).

Vitrine commit: cc183d8.

## 2026-10-29 22:18 +0000: AY-3-891x: a noise period of 0 runs twice as fast as 1

**Where:** `src/BizHawk.Emulation.Cores/Sound/AY391x.cs`, `WriteRegister`, register 6:
`_dividerN = val * 2;`.

**The fault:** the noise counter fires when `++_countN >= _dividerN`, so a period of 0 steps the noise LFSR
on every base tick: twice the rate of period 1. On the chip a noise period of 0 runs as 1. ayumi (Peter
Sovietov's model of the AY and YM from recordings, github.com/true-grue/ayumi) sets
`noise_period = (period == 0) | period`, as it does for the tone and envelope periods. (A tone or
envelope period of 0 already runs as 1 in BizHawk's counters, since `>= 0` and `>= 1` fire alike.)

**What Vitrine did** (`src/devices/sound/ay3891x/ay3891x.cpp`): `divider_n_ = std::max(val, 1) * 2;`, and
`divider_n_ = 2` at reset (register 6 starts at 0, and a write of an unchanged value is skipped, so only reset can
set it); a state with a divider of 0 loads as 2.
Test: "AY noise period 0 runs as period 1" (`src/devices/sound/tests/sound_tests.cpp`) checks the two give
identical output.

For AIHawk: `_dividerN = Math.Max(val, 1) * 2;`. Movies whose music uses noise period 0 will sound
different (half the noise rate), and their input sync is unaffected.

Vitrine commit: 50ee5b9.

## 2026-10-18 09:57 +0100: CPCHawk: the monitor's frame blend isn't in the savestate

**Where:** `src/BizHawk.Emulation.Cores/Computers/AmstradCPC/Hardware/Screen.cs`.
- With `BlendFrames` on, each frame's picture is mixed with the last.
- The last picture is kept in `_previousFrame`, and `_blendReady` says whether it is valid.
- Neither is in `SyncState`.

**The fault:** after a savestate load, the first frame is blended with whatever picture the screen
last made before the load, not the one before the saved frame.
- A movie or rewind replay therefore gives a different first picture from the original run. Every
  frame after it is right again.
- Vitrine's determinism check (save at N/2, run to N, reload, replay, compare every frame's video
  hash) failed at frame N/2 on the CPC because of it. The audio and the machine state were
  identical.

**What Vitrine did** (`src/devices/video/crt_monitor/crt_monitor.cpp`, `sync_state`):
- the visible picture on the tube goes into the state (RGB, the picture area only; it compresses
  well), with `blend_ready`;
- on load it is put back both as the tube's picture and as the blend's previous frame.

For AIHawk: sync `_blendReady`, and sync `_previousFrame` (the size of `_outputBuffer`, created on load
if null).

**Evidence:**
- `vitrine-cli verify-determinism --core amstradcpc --frames 200`: FAIL at frame 100 (video only)
  before, PASS after.
- The BBC core, whose interlaced fields also leave the other field's rows on the tube, fails and
  passes the same way.

**Vitrine commit:** 1a5d1c7

---

## 2026-10-18 08:55 +0100: ZXHawk: the ULA drawn in batches, exactly (performance)

Not a fault: a speed-up with identical output, and a fix to how AIHawk's event-driven display would be finished.

**Where:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ULA.cs`, `CycleClock`, which calls
`RenderScreen(CurrentFrameCycle)` on every call (every T-state step, about 65,000 a frame). Profiled in
Vitrine (gprof, Spectrum 128, 6,000 frames of Final Fight), `render_screen` was called exactly as often as the
Z80's step and took 29% of the time, nearly all of it the call and loop set-up for one T-state at a time.
AIHawk's `EventDrivenDisplay` mode already skips that call and catches up on screen writes
(`SpectrumBase.Memory.cs` `ScreenWriteCatchUp`, 48K/16K only, with a TODO for 128K).

**What Vitrine did** (`src/cores/zxspectrum/machine/ula.{h,cpp}`, `spectrum_base.{h,cpp}`): `cycle_clock` only
records the frame cycle it would have drawn to; `catch_up()` draws to that recorded point, not to the
current cycle, so the picture is the one drawing at every step makes, bit for bit. It is called:
- before every CPU memory write (not only screen addresses, so no model needs its own map: the 128K
  shadow screen, the +2A/+3 paging and the Pentagon and Scorpion are all covered);
- before every port write (border, 7FFD screen select, ULA+ register and palette, everything else);
- before snow takes effect (`refresh_cycle`, when it changes the snow state);
- at the frame-end interrupt, before the flash counter flips;
- and the recorded point resets with the frame (`start_frame`), so nothing is drawn from the last frame's.
Flash loading's writes go through the same write path. Inside `render_screen`, the border's colour is
looked up again only when the latched border changes, not every T-state.

**Evidence:** run and final video and audio digests, or saved states (Core.bin and the frame buffer) and
screenshots, bit-identical with the old code on all eight models with seeded input (16K, 48K, 128, +2,
+2A, +3, Pentagon, Scorpion); real loads of Starbike (48K), Colony (48K), Final Fight (128), Midnight
Resistance (+2A), All Hallows and UWOL with ULA+ (128), Batman the Movie (+3 disc) and a TR-DOS disc on
the Pentagon; and the snow test with I = &40 and &00. About 10-15% faster on a busy machine (best of
four: 470 to 528 fps, 673 to 728 fps; timings noisy). The Spectrum, floppy and integration suites pass.

Vitrine commit: 9df07e7

---

## 2026-10-18 08:55 +0100: Disk protection: Speedlock 1989 discs read as Long track

**Where:** `src/BizHawk.Emulation.Cores/Floppy/DiskProtection.cs`, `IsSpeedlock`, called with track 0's first
decoded sector only. Speedlock's 1989 discs (Chase HQ, CPC) carry the signature ("SPEEDLOCK DISC PROTECTION
SYSTEMS (C) 1989") in the loader's sector, C9 there, eighth on the track; the first sector is AMSDOS's
directory. The scan then falls through to the 8K sectors of tracks 1-10 and reports Long track. Vitrine now
looks for the signature in every sector of a nine-sector track 0 (`analysis/disk_protection.cpp`); the DSK
loader's weak-sector synthesis keeps testing the first sector only, as the older weak-sector discs need.
Test "Speedlock 1989: the signature in the loader's sector, not the first".

Vitrine commit: 9df07e7

---

## 2026-10-18 08:09 +0100: uPD765 and CT Raw: Chase HQ (CPC, Speedlock 1989 disc) did not load

The user's CT Raw dump of Chase HQ ("Chase_HQ_1 (CT-RAW) ENGLISH-FRENCH", CPCRulez lists its protection as
speedlock-disk-v1989) reset to BASIC on Vitrine and on AIHawk. Two faults, both shared.

**1. READ DELETED DATA stops at a normal sector.** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`,
the read loop (`if (crcError || markMismatch) break;`). The loader (PC &0100, "SPEEDLOCK DISC PROTECTION
SYSTEMS (C) 1989") sends `4C E0 00 00 C2 02 C7 2A FF`: READ DELETED DATA, SK = 0, sectors C2 to C7 of track 0,
where C2-C4 carry a normal data mark and C5-C7 a deleted one (all five revolutions of the dump agree). It
reads everything the chip transfers into &0181, copies &0B6D bytes of it to &9D3F and runs it, through three
layers of R-register decryption; the third executes &9F41, offset &202, which is C3's data. Stopping at C2 with
CM leaves the result bytes there, and the code runs into empty memory. So the chip reads on: Vitrine now has
READ DELETED DATA meeting a normal sector set CM and carry on to EOT (here: ST0 &40, ST1 &80, ST2 &40, R = C7,
3,072 bytes), and the decrypted stage then seeks and reads tracks 1-10 as it should. READ DATA meeting a deleted
sector still stops there, as your hardware findings say; nothing measured contradicts the other direction
(fdc_read's skip groups compare against the wrong table, as your notes say). MAME and Caprice32 stop in both
directions, so neither loads this dump either.
Vitrine: `src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `do_read_data`; test "uPD765 Read Deleted
Data reads on through normal sectors to EOT; Read Data stops at a deleted one".

**2. CT Raw's weak-bit inference pairs sync marks by count.** `src/BizHawk.Emulation.Cores/Floppy/Converters/
CtRawConverter.cs` (`if (anchors.Count != anchors0.Count) continue;` and the index pairing after it).
Track 9's revolution 0 has a stray A1 sync (followed by &60) before its ID, and revolution 4 one after its data;
the counts match, so every mark pairs with the wrong one, revolution 0's ID field is compared with revolution 4's
data mark, and the difference (well under a tenth of the track) is kept as a weak mask over the ID. The ID then
reads randomly and the track looks unformatted (READ ID: MA). Vitrine pairs each of revolution 0's marks with
the next mark in the other revolution whose sync and following byte read the same, within 2,048 cells of where
the previous pair puts it, and compares between pairs; strays are passed over. Track 9 then reads C1/6 (deleted,
CRC error, weak, as tracks 1-8), and track 5 gets the weak flag it had lost the same way.
Vitrine: `src/devices/storage/floppy/formats/ct_raw/ct_raw_format.cpp`, `infer_weak`.

**Evidence:** with both, Chase HQ loads to its attract mode ("ESC TO REDEFINE KEYS", "C 1989 OCEAN
SOFTWARE"). Vitrine's floppy, uPD765, disc and CPC suites pass (201 cases).

Vitrine commit: 607c895

---

## 2026-10-18 07:32 +0100: CPCHawk: the CRT monitor's quiet pixels, a fast path (performance)

Not a fault: a speed-up with identical output, likely to matter more in AIHawk's .NET than in Vitrine.

**Where:** `src/BizHawk.Emulation.Cores/Computers/AmstradCPC/Hardware/Screen.cs`, `VideoClock`, called
from `GateArray.cs` for each of the 320,000 16 MHz pixels a frame. Profiled in Vitrine (gprof, 1,500
frames), the monitor's per-pixel step was 42% of the core's time.

**What Vitrine did** (`src/devices/video/crt_monitor/crt_monitor.{h,cpp}`): the full per-pixel logic is
kept as the slow path. After each slow pixel it works out how many *quiet* pixels can follow, ones that
can change nothing but the beam's place:
- no HSYNC or VSYNC on this pixel, nor HSYNC on the pixel before (so no pulse ends);
- no VSYNC being held (`vsyncHeld`, the raw held count both 0) and no pulse being measured;
- not the green tube (its luminance conversion), and no light gun aimed;
- and, counting from the current phase, the run stops one pixel short of the first of: the half-line
  mark where the line's pulses are weighed (if not yet weighed), the end of the line period (with
  the hold slip when unlocked), the frame escape (`since_vsync` reaching the escape), the vertical
  free-run, and the next scanline (`timePosV` crossing a multiple of the line's pixels, where
  `gunPosV` changes).

A quiet pixel then only does `timePosV++`, `hPhase += 256`, `sinceVsync++`, the beam's column from the
phase (clamped), and the frame-buffer write (two rows), inline. Any sync edge anywhere in a line, a
CRTC's mid-line HSYNC or VSYNC included, ends the run, so those are always handled by the full path.
The run is cleared by reset, a state load, V-Hold, the tube and the light gun's aim.

**Evidence:** the CPC runs at about 205 fps headless against about 130 before (+55%). The run and final
video and audio digests are bit-identical with the old code over: 1,500 frames of BASIC with seeded
input; 3,000 frames of Shaker 27 (CRTC sync tricks) with seeded input; 3,000 frames of a commercial
disc; the GT65 green screen; and a Plus cartridge (Barbarian II). Vitrine's monitor and CRTC suites and
the CPC tests pass unchanged.

Vitrine commit: fdcd920

---

## 2026-10-17 23:10 +0100: CPCHawk: lag frames, the 464's FDC ports, the ASIC unlock in states

Three things found while porting CPCHawk to Vitrine.

**1. Every frame is a lag frame.** `CPCBase.InputRead` is cleared in `ExecuteFrame` and read for
`IsLagFrame`, but nothing ever sets it (`CPCBase.Input.cs`; grep for `InputRead = true` finds
nothing). Vitrine sets it when the keyboard line is read through the PSG's port A (register 14), in
the `PortAInput` callback (`ReadKeyboardLine`). Evidence: Vitrine's test "CPC: two cold runs agree,
and the keyboard is polled at BASIC" sees BASIC poll every frame.

**2. An IN from the FDC ports on a 464 throws.** `CPC464.ReadPort` handles the expansion decode as
the 6128 does and calls `UPDDiskDevice.ReadStatus`/`ReadData`, but the 464 (and the 464 Plus and
GX4000, built on it) has no disc controller: `UPDDiskDevice` is null. Any IN with A10 and A7 low and
A8 high (&FB7E, &FB7F) on those models raises a NullReferenceException. Vitrine lets the bus float
there (no device answers, &FF unless another device drives it).

**3. `GateArray.GateArrayUnlocked` is not saved.** It is set from `ASIC.Unlocked` on each
register-select write and gates RMR2. Loading a state taken on an unlocked Plus leaves it as it was
before the load, so RMR2 writes are ignored (or taken) wrongly until the next &BCxx write. Vitrine
saves it with the Gate Array.

**Vitrine commit:** `a7a86c1`. Amended 2026-10-18 00:05 +0100: commit filled in.

## 2026-10-17 21:50 +0100: AY-3-891x: the noise channel never sounds

**AIHawk:** `src/BizHawk.Emulation.Cores/Sound/AY391x.cs` (line 222 at the time of writing:
`_noiseSeed = 0x1FFFF;`, and the step in the render loop). The noise LFSR is Unreal Speccy's
complemented form, `ns = (ns * 2 + 1) ^ (((ns >> 16) ^ (ns >> 13)) & 1)`, which shifts in 1 XOR the
taps. In that form the all-ones state maps to itself: from &1FFFF the taps are 1 and 1, the new bit is
1, and the register stays &1FFFF for ever. Bit 16, the noise output, never changes, so every channel
with noise enabled plays only its tone (or a flat level): hi-hats, snares and explosions are missing.

**Hardware:** the AY's 17-bit LFSR runs whenever it is clocked; noise is heard on every machine.

**How it shows:** reported by the user on music in Vitrine's jukebox and in games. Simulated: from
&1FFFF the output bit changes 0 times in 200,000 steps; from &FFFF (Unreal Speccy's own start) about
100,000 times.

**Vitrine's change:** `src/devices/sound/ay3891x/ay3891x.cpp`. The register starts at &FFFF, as Unreal
Speccy starts it. The step masks it to 17 bits, so it no longer relies on signed int overflow. A
savestate holding the stuck value is given the start value on load, so its noise starts again. Unit
test: "AY noise channel makes noise" in `src/devices/sound/tests/sound_tests.cpp`.

**Watch for:** anything pinned to AY output (audio digests, golden runs) changes wherever a program
enables noise.

**Vitrine commit:** `321ecc9`. Amended 2026-10-17 22:35 +0100: commit filled in.

---

## 2026-10-16 16:56 +0100: WD1793: Write Track with no data never ends

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Wd1793Fdc.cs` (`StartWriteTrack`,
`Clock`). Write Track raises DRQ and waits in `State.WriteTransfer` for the host's first byte, with
no time limit. A host that never writes one waits for INTRQ forever.

**Hardware:** the WD179x datasheet (Write Track): after DRQ is raised, if the data register has not
been loaded by the time the index pulse is encountered, the command ends there, Not Busy, with Lost
Data (status bit 2) set and INTRQ raised. Nothing is written.

**How it shows:** the Scorpion ZS-256's TR-DOS 5.03 issues &FC (a Write Track) on RUN with a disk
in: B still holds the RUN token &F7 when it builds a command. It then waits for INTRQ and hangs.
Under the datasheet's rule it gets Lost Data a revolution later and carries on to the A> prompt, as
on the machine. The Pentagon's TR-DOS doesn't take that path, so AIHawk's Pentagon isn't affected.

**Vitrine:** `src/devices/storage/floppy/controllers/wd1793/wd1793.cpp`. `start_write_track` sets a
timer of one revolution (`cpu_hz_ / 5`, 300 rpm). In `clock()`, `State::WriteTransfer` ends a
Write Track whose buffer is still empty when the timer runs out, with `ST2_LOSTDATA` and INTRQ.
A Write Track that has had its first byte goes on as before.

**Evidence:** the new test "WD1793: Write Track with no data ends at the index pulse with Lost Data"
(`src/devices/storage/floppy/tests/wd1793_tests.cpp`) checks INTRQ, Lost Data, the timing (between a
half and one revolution) and an untouched track.

**Vitrine commit:** ff73c31

---

## 2026-10-16 14:22 +0100: ZX Spectrum: Issue 2 board without the spider mod (I/O contention)

**AIHawk:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/CPUMonitor.cs`
(`IsIOCycleContended`). The 16K/48K I/O contention uses the measured A0 rule: an odd port is
contended only by address (high byte &40-&7F), never by the ULA. That is right for Issue 3 and later
boards. It is not right for an Issue 2 board without the "spider" mod, where the ULA contends every
I/O access. There is no option for that board. (Nothing is wrong in AIHawk's default.)

**Hardware:**
- **The chip:** the 6C001's clock-stopping gate for I/O (nor61 on Ferranti's drawing 017) takes /IORQ,
  the display window, the IORQ' latch, the CPU clock and counter bits D and E. It has **no A0 input**:
  A0 only reaches the port decodes.
- **The board:** Issue 3 boards add A0 with TR6, a ZTX313 emitter follower (collector +5 V, emitter on the
  ULA's /IORQ pin 33 beyond R27, base to the Z80's A0). It holds the ULA's /IORQ high for odd ports. Issue 2
  boards received it as the spider mod; one without it contends odd ports exactly as even ones.
- **Evidence:** `docs/ferranti-ula.md` §3.4, the Issue 3 schematic (Ferranti archive 074), and
  spectrumforeveryone.com's "ZX Spectrum ULA Types".

**Vitrine's change:**
- **The option:** a third value for the 16K/48K `board_issue` sync setting, `Issue2NoMod` ("Issue 2,
  no spider mod"). It also has the Issue 2 EAR read-back, and the default is unchanged (`Issue3`).
- **The contention:** in `src/cores/zxspectrum/machine/spectrum_base.cpp`, `io_cycle_contended` treats
  the port's low bit as clear when the option is on, so an odd port gets the even-port patterns (C:1, C:3 at
  &40-&7F, otherwise N:1, C:3).
- **The config:** `MachineConfig::no_spider_mod` in `spectrum_base.h`, set in `zx_spectrum.cpp`.
- **The test:** `src/cores/zxspectrum/tests/io_contention_tests.cpp` counts IN A,(C) per frame. An odd port
  matches an even one only with the option.
- **For AIHawk:** add the board choice to the 48K sync settings, and in `IsIOCycleContended` set
  `lowBitSet = false` for it.

**Vitrine commit:** 8fc43b3

---

## 2026-10-16 07:33 +0100: ZX Spectrum: ULA snow

**AIHawk:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/ULA.cs` (and the per-model
Screen classes) and `Machine/CPUMonitor.cs`. A refresh cycle never affects what the ULA fetches,
so a program that sets I to &40-&7F (or &C0-&FF on the 128 with a contended bank paged) shows a clean
picture. On a real 16K, 48K, 128K or grey +2 it shows snow. Checked with the zxdesign.info test
(DI; LD A,&40; LD I,A; EI): Vitrine (ported from AIHawk) drew it pixel for pixel the same as with I = 0.

**Hardware:** the ULA's /RAS output is NOR(RASEXT, RASINT), where RASEXT = MREQ.A14./A15. This is traced
from Ferranti's 6C001 drawing; see `docs/ferranti-ula.md` §3.9. The refresh half of an M1 (T3-T4)
therefore forces /RAS low when I is in contended memory. The ULA fetches bitmap 1, attribute 1,
bitmap 2 and attribute 2 at T-states 2-5 of each 8-T-state contention group:
- T4 on the bitmap-1 fetch: pair 1 is read from `(address & &FF80) | R`, and pair 2 repeats pair 1.
- T4 on the bitmap-2 fetch: pair 2 repeats pair 1.

This follows Weiv's and MartianGirl's measurements, as implemented in ESPectrum, and Chris
Smith's analysis. R is the refresh address: the value before this M1 steps it.

**Vitrine's change**, which leaves the shared Z80 unchanged:
- **Finding the refresh:** in `src/cores/zxspectrum/machine/spectrum_base.{h,cpp}`, the CPU link's `FetchMemory` (T3 of every M1) and `OnExecFetch` find each M1's refresh. The Z80's `FetchCount` tells a prefixed opcode's M1 (R already stepped) from a DDCB read (no M1), and a halted NOP's M1 is found in `execute_cycle`.
- **The effect:** `Ula::refresh_cycle` works out the fetch phase from the contention table, and the renderer substitutes the bytes (`ula.{h,cpp}`; ULA state section version 3).
- **Setting:** a display setting, `ula_snow`, on by default.
- **Test:** "ULA snow: I in contended memory corrupts the picture on the 48K and 128K only", in `src/cores/zxspectrum/tests/snow_tests.cpp`.

**Vitrine commit:** `a130ec4` (ZXSpectrum: ULA snow).

## 2026-10-15 22:07 +0100: ZX Spectrum: an Issue 2 board reads MIC back on the EAR bit

**AIHawk:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Datacorder/DatacorderDevice.cs`,
`WritePort`. With no tape playing, the EAR level becomes bit 4 of the OUT (the speaker) on every
model. That is the Issue 3 behaviour; there is no Issue 2 board.

**Hardware:** MIC, speaker and EAR share one ULA pin. Ferranti's own measurements of the ULA
(released in the 2026 Ferranti archive; see `docs/ferranti-ula.md` §3.7) put the pin at about 0.74 V
with MIC alone and above 3.7 V with the speaker bit, and the EAR comparator reads 1 at 1 V and 0 at
0.5 V. The MIC-only level sits at the threshold: an Issue 2 board's resistors make it read 1, an
Issue 3 board's 0. The Spectrum FAQ's measured table agrees (MIC alone: 0.73 V Issue 2, reads 1;
0.66 V Issue 3, reads 0). The 128K and later are Issue 3 in this respect.

**Vitrine's change** (`src/cores/zxspectrum/hardware/datacorder.cpp`, `write_port`): a new sync
setting, `board_issue` (Issue 3, the default, or Issue 2), applying to the 16K and 48K. On Issue 2,
bit 3 or bit 4 sets the EAR level; otherwise bit 4 alone, as before. Existing movies, with no value
for the setting, get Issue 3 and play as before. Test: "EAR reads back the ULA's output: MIC alone
counts on an Issue 2 board only" in `src/cores/zxspectrum/tests/ear_feedback_tests.cpp`.

**Vitrine commit:** `39e842e` (ZXSpectrum: an Issue 2 board reads MIC back on the EAR bit).

## 2026-10-15 15:14 +0100: uPD765: READ DATA with N = 0 transfers DTL bytes

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`. READ DATA ignores DTL (the
eighth parameter) and always transfers the whole sector.

**Hardware (NEC datasheet):** when N = 0, DTL is the data length. The FDC transfers the first DTL
bytes of each 128-byte sector, and reads the rest internally for the CRC check without transferring
it. With N other than 0, DTL is ignored (programs pass `&FF`).

**Vitrine's change** (`upd765.cpp`, `do_read_data`): with N = 0 and DTL below the sector's length,
only DTL bytes of each sector go into the execution buffer. The sector's place on the track still
paces the next one. Unit test: "uPD765 Read Data with N = 0 transfers DTL bytes of the sector" in
`upd765_fdc_tests.cpp`.

**Not done yet:** WRITE DATA with N = 0 (the datasheet's matching rule), and the CRC tail's timing
after a short transfer, which now starts after the DTL bytes rather than the full sector.
`fdctest3`'s "read data (all dtl) (N=0)" can't confirm either, because its expected table is built
wrongly (its setup loop steps IX by 128 instead of 4).

**Vitrine commit:** `c5ac395` (uPD765: drive polling and ready-change interrupts; DTL; controller tests). Amended 2026-10-15 15:26 +0100: commit filled in.

---

## 2026-10-15 12:50 +0100: Kevin Thacker's +3 FDC suite builds can be run, with seven patches

Amended 2026-10-15 13:53 +0100: a sixth suite bug, and the tests that cannot run on a +3 (the end of
this entry).
Amended 2026-10-15 14:42 +0100: a seventh suite bug, `fdctest3`'s missing table end (the end of this entry).
Amended 2026-10-15 15:26 +0100: the title said "five patches"; there are seven.

**AIHawk:** `aihawk-docs/cores/fdc-hardware-tests.md` says "The `spec_fdctest.dsk` builds on the +3
are not run". They can be run. Five bugs in the suites' Spectrum library and runner have to be
patched in memory first (real hardware would hit them too). Vitrine's harness is
`src/cores/zxspectrum/tests/fdc_suite_tests.cpp` (hidden tag `[fdcsuite]`):
1. `lib/spec/writetext.asm`: `refresh_coords` calls `scc2`, a label inside `set_char_coords` that
   comes after its pushes, so `scc2`'s RET goes to the caller's HL, a screen address. The harness
   sends the call to `set_char_coords` instead.
2. `lib/spec/keyfn.asm`: `wait_key` returns the matrix ORed together, not a character, so no menu
   can be answered. The harness answers at `wait_key`'s entry: it returns with A set.
3. `lib/spec/init.asm`: the IM 2 table at `&FDFD-&FEFF` is cleared by the suite's own buffer clear
   (`&DF9A-&FF99`), so the next interrupt resets the machine. The harness moves the table to `&5C00`
   (I = `&5C`, JP at `&5D5D`).
4. `result_buffer` is placed straight after the program (`&FF9A` in `fdc_read`), under SP = `&0000`,
   so large result sets overwrite the stack. The harness moves it to `&5E00`.
5. `lib/test.asm`: `run_all_tests` ends each test with `JR run_tests`, so every test nests one call
   deeper. About 50 tests in, the stack has sunk into the data buffer. The harness sends the JR to
   `run_all_tests`.

The disk builds are older than the `.asm` files beside them, so test names have to come from the
running table (IX at `jphl`), not the source. Tests the source has since commented out (for example
"write data (overrun)", which compares 18K of results, and "seek (command during seek)") are skipped.
`fdc_time/spec_fdctest.dsk` is byte-identical to `fdc_write`'s, so `fdc_time` has no +3 build.

A sixth bug, which hangs on any machine, CPC included: `fdctest3` "format (all GPL)" calls
`common_read_data` (which already ends `JP fdc_result_phase`) and then `fdc_result_phase` again. The
second call waits for a result phase that never comes, because the FDC is idle with MSR `&80`. If
AIHawk's CPC runs of `fdctest3` reach that test, it is the suite hanging, not the FDC.

Tests that cannot run on a +3 at all, because their got/expected results do not fit in 64K, are also
skipped:
- `fdctest3` "read track (MFM)": 8192 pairs, 16K.
- `fdctest3` "read data overrun (multi sector)" and "write data overrun (multi sector)":
  `8*2048` pairs, 32K.
- `fdc_write` "write data (overrun)", already retired: `18*512` pairs, 18K.

A seventh bug, also on any machine: `fdctest3` ends its test table with `END_TESTS`, which is not the
end macro (`testdef.asm` defines `DEFINE_END_TEST`). The assembler took it as a label, so there is no
end marker, and after "format overrun" the runner treats the format tables that follow
(`norm_11_fd`: `14 00 40 02 ...`) as a test and jumps to `&0240`. Check whether the CPC build of
`fdctest3` has the same table. If it does, its run ends in a crash after the last test, not at
"Done".

**Vitrine commit:** `c05154b` (the harness, `docs/fdc-suites.md`). Amended 2026-10-15 15:26 +0100: commit filled in.

---

## 2026-10-15 12:40 +0100: uPD765: drive polling, ready-change interrupts

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Upd765Fdc.cs`. Sense Interrupt reports
only seek and recalibrate ends; the chip never reports a drive's READY line changing.

**Hardware:** the uPD765 polls its four units while idle. A change on a unit's READY line raises
INT, and Sense Interrupt reports it with IC = 11: ST0 `&C0 | unit` when the drive became ready, and
`&C8 | unit` (NR) when it went not ready, followed by that unit's PCN. The lines start not ready, so a
drive that is ready at reset is reported too. MAME's `upd765.cpp` models this, with the ready line
wired on both the CPC and the +3. Fuse does not.

**Evidence:** Kevin Thacker's `fdc_gen`, "motor on (wait), sense int, motor off (wait), sense int",
expects `&C0` then `&C8`, each with the PCN (`res_sense_intr_motor`). Without polling,
`get_ready_change` loops forever on Sense Interrupt, so the suite hangs at that test. With polling it
passes, and on the +3 builds `fdc_gen` runs to the end: 24 pass / 9 fail.

**Vitrine's change** (`src/devices/storage/floppy/controllers/upd765/upd765.{h,cpp}`):
- `polled_ready_[4]` and `ready_int_pending_[4]`, cleared on reset.
- `poll_ready()` runs from `clock()` only while the phase is Idle. It records any change per unit,
  and keeps INT raised while a change is unreported.
- `do_sense_interrupt()`: a pending seek end is reported first, as before. Otherwise a pending ready
  change is reported (ST0 `&C0`/`&C8 | unit`, then PCN). Otherwise `&80`.
- States: section version 2 syncs both arrays. An older state takes the lines as they stand, with
  nothing pending.
- Unit test: "uPD765 polls the drives: a ready change raises an interrupt that Sense Interrupt
  reports" in `src/devices/storage/floppy/tests/upd765_fdc_tests.cpp`. The ported `Rig` takes the
  reset-time `&C0` itself, so the other ported tests start with nothing pending.

**Order chosen:** seek ends before ready changes. Real silicon reports whichever unit its poll
reaches first. Seek-first keeps software that issues one Sense Interrupt after a seek working.

**Watch for:** code that takes the first Sense Interrupt result that isn't `&80` as the end of a
seek. A ready change (the motor coming up, a disk going in) can now come first. Vitrine's own
tape-to-disk multi-load routine did this and was fixed to wait for SE (bit 5) and read the PCN in
either case. The +3 ROM and the TOSEC discs tested behave as before. Check any AIHawk code that
drives the FDC directly the same way.

**Vitrine commit:** `c5ac395`, with the multi-load seek fix in `3cb0926`. Amended 2026-10-15 15:26 +0100: commit filled in.

---

## 2026-12-14 19:15 +0000: WD1793: Force Interrupt during a command keeps that command's status

**AIHawk:** `src/BizHawk.Emulation.Cores/Floppy/Controllers/Wd1793Fdc.cs` (`ForceInterrupt`). It always sets
`_typeIStatus = true`, so the status register switches to Type I status (index, track 0, head loaded) even when the
Force Interrupt ends a running command.

**Hardware:** the WD179x datasheet (Force Interrupt): issued while no command is running, the status register
reflects Type I status; issued while a command is running, that command is terminated and BUSY is cleared, but the
status of the terminated command (its DRQ, Lost Data, CRC and Record Not Found bits) stays readable.

**How it shows:** the Microbee's BIOS ends a Read Address with a Force Interrupt and then reads the command's status;
switching to Type I status gives it the wrong bits. The opposite, never switching, breaks the Colour Genie's CGDOS,
which issues a Force Interrupt on an idle controller and then reads the Type I bits ("DISK: 24 Error" on every file
read).

**Vitrine:** `src/devices/storage/floppy/controllers/wd1793/wd1793.cpp`. `force_interrupt` sets `type1_status_`
only if BUSY was clear when the command arrived.

**Evidence:** the Colour Genie's tests "EG2013 lists a .cgd disk and runs a game from it (local)" and "... a .td0
disk ..." and the Microbee's CP/M tests pass together; every WD1793 user's tests pass (152 cases).

**Vitrine commit:** `b6e5c24`.

## 2026-12-21 06:00 +0000: CSW: samples to T-states exactly

**BizHawk:** `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/CSW/CswConverter.cs`, line 206:
`var rate = (69888 * 50) / sampleRate;` then `samples * rate` per pulse. At 44,100 Hz the integer division gives 79
T-states a sample where 3,494,400 / 44,100 is 79.24 (and the Spectrum's clock is 3.5 MHz, 79.37), so every CSW plays
0.3% to 0.46% fast; at other rates the error grows (9% at 352,800 Hz).

**How it shows:** a loader with tight timing reads a CSW recording of the machine's own SAVE with a bit out of place
(Vitrine's MSX read `10 PRINT 42` back as `10 PRINT 84`), and a core that compensated for it (Vitrine's PV-2000 had a
separate read tick) plays a WAV and a CSW of the same signal at different speeds.

**Vitrine:** `src/devices/storage/tape/formats/csw/csw_format.cpp`. Keep the running total of samples and emit each
period as `total * 3,500,000 / sampleRate` minus what was emitted: exact, with no drift. (`write_csw` now writes CSW
2.00 at 352,800 Hz the same way.)

**Evidence:** the MSX, PV-2000, TRS-80, VTech and Aquarius SAVE-then-LOAD tests pass; the tape unit tests (98 cases).

**Vitrine commit:** `1edd80f`.

## 2026-12-21 18:00 +0000: HFE: runs with no flux read as weak bits; flux tracks keep their timing

**What:** two things a fixed-rate cell stream loses. (1) MFM never leaves more than three cells without a flux
transition; a longer run in an HFE is a stretch a drive reads as noise (an unwritten patch, or a protection's weak
sector). Read as stored, it gives the same bytes on every read. (2) A flux capture (SCP, KryoFlux) records how long
each sector took; decoding it to cells at one rate throws that away, and a protection that times a read of a sector
written slow (XZR on the Sharp X1: about 3% slow, measured by counting status polls) cannot pass.

**Vitrine:** `src/devices/storage/floppy/formats/hfe/hfe_format.cpp` (`weak_runs`: cells of a run longer than five
are marked weak (three until 2026-12-22: an odd run of four in a sound sector, as a broken sync or a splice
leaves, must read the same every time); an all-zero track stays unformatted); `formats/flux/flux_tools.cpp` (`flux_to_cells` gives a timing
table, the time at every 64th cell) kept on `MfmTrack`; `controllers/wd1793` `paced_reads` delivers a sector's bytes
at that timing. Relevant to BizHawk's flux formats (the HFE and SCP readers in the CPC and Spectrum cores) if a
title needs either.

**Evidence:** five local HFE images (a flux-sourced Spectrum one among them) have no good sector containing such a
run; XZR passes both checks from its SCP.

**Vitrine commit:** 6f98710.

## 2026-12-22 08:00 +0000: TZX: a CSW recording block (ID 18) ran 0.3% slow

**What:** the block's pulses were converted with a whole-number T-states-per-sample ratio, `(69888 * 50) /
sampleRate`, then multiplied by each pulse's sample count. At 44,100 Hz the ratio is 79.24, truncated to 79, so every
pulse (and the whole recording) came out about 0.3% short; at 22,050 Hz, 158.48 became 158. A loader timing its
edges reads a slightly fast tape.

**Vitrine:** `src/devices/storage/tape/formats/tzx/tzx_format.cpp` (`block18`): each pulse is
`samples * 3,494,400 / sampleRate` in 64-bit arithmetic. BizHawk's TZX converter (ZXHawk's `TzxConverter`, ID 18)
has the same truncation.

**Evidence:** `src/devices/storage/tape/tests/tzx_tests.cpp` ("18 CSW RLE data becomes pulses"); the TZX, CSW and
tape unit tests pass.

**Vitrine commit:** 6a5df3b.

## 2026-12-22 10:00 +0000: 1541: a disk change is seen through the write-protect sensor; the stepper turns from the head

**What:** (1) The 1541's DOS notices a new disk only by the write-protect sensor changing (the disk's edge passes its
light as it goes in or out). A sensor that only reflected the tab missed a swap between two disks with the same ID,
and the DOS kept the first disk's BAM and directory. (2) The stepper turned by the difference between the new phase and
the last one, not from the head's own position: a head held at the stop by a bump moved as soon as the phases came
round, and could end half a track out.

**Vitrine:** `src/devices/storage/drives/cbm1541/gcr_head.{h,cpp}` (`write_protect_sensed`: the sensor is dark for
0.25 s after an insert or eject; `step` turns from `half_track & 3`), used by the 1541 and 1571. Also the 1571's
BYTE READY latch clears when VIA1's port A is read (its 2 MHz write loop never reads VIA2's), and the WD1772 gains an
opt-in commit time for a Type I command with nothing to do (the 1581's DOS waits for BUSY after a restore).
Relevant to BizHawk's C64 core (`Drive1541`) if it shows the same: swap two disks with the same ID and list the
directory.

**Evidence:** `src/devices/storage/drives/cbm1541/tests/cbm1541_tests.cpp` (a disk swap is noticed; the stepper and
the stop), and the 1571 and 1581 tests; the C64, C128, C16 and VIC-20 disk tests pass.

**Vitrine commit:** c2a0de8.

## 2026-12-22 10:30 +0000: JMD writer: packet lengths no reader can follow

**What:** `src/BizHawk.Client.EmuHawk/AVOut/JMDWriter.cs`, `JmdFile.WriteVar`: a packet's length is seven bits a byte,
the highest first, with bit 7 set on every byte but the last. The loop sets it on `i is 0`, the lowest seven bits,
which are written last; the others lack it. A length of 4 (every audio packet) is written `84`, so a reader goes on
into the data. The test should be `i > 0`, and a length of 0 stays `00`. Also, `ScratchSpace` is `[ThreadStatic]` but
filled by a static constructor, so it is null on the worker thread that writes the packets.

**Vitrine:** `src/host/avdump/jmd_writer.cpp` (`put_length`).

**Evidence:** `tests/unit/host/dump_writers_tests.cpp` reads a JMD file back packet by packet. BizHawk's own file was not
made to compare: this is from reading its source.

**Vitrine commit:** this one ("Video dumps: every writer, format and setting of BizHawk's").

## 2026-12-22 21:30 +0000: a disk's weak sectors survive being written

**What:** turning a track back into sectors (`to_track_sectors`) forgot which bytes were weak. Two results: saving a
disk as an Extended DSK froze a protection's weak sector, though the writer has code for storing copies; and a sector
write by the WD1793 or uPD765, which rebuilds the track, froze every weak sector beside the one written.

**Vitrine:** `src/devices/storage/floppy/media/mfm_format.cpp` (a track with weak cells is read three times, and a
sector that differs keeps the three as `weak_copies`); `controllers/wd1793` clears the copies of the sector it writes
and holds the rest in its state (section version 3); `controllers/upd765` rebuilds its list after a state load without
drawing from the saved random source.

**Evidence:** `[wd1793]` "writing one sector leaves the track's weak sector weak"; `[media]` "what a format can't hold
is said"; Speedlock and ST images convert to an Extended DSK with their weak sectors.

## 2026-12-23 07:45 +0000: a sector's ID inside another sector's data

**What:** after reading a sector's data the MFM decoder went on from the end of the data. Some protections put real
sectors' IDs inside the data of a decoy, and those were never found. A controller searching for an ID looks at every
address mark that passes, so the search has to go on from just after the data mark. The FM decoder already did.

**Vitrine:** `src/devices/storage/floppy/media/mfm_format.cpp` (`decode_sector_locations`).

**Evidence:** `[floppy]` "A sector whose ID lies in another's data is found"; the FM Towns original of Cameltry, whose
sector 1 of cylinder 1 lies inside sector F7h.

## 2026-12-23 21:55 +0000: the A3000 and A4000 clock starts as its battery keeps it

vAmiga powers the RP5C01 on in 12-hour mode with the leap-year counter at 0, which Kickstart takes for a clock that has
lost its battery, and it sets the date back to 1978. The mode and leap-year registers now start as the battery keeps them,
the day of the week is the day of the week, and the 12/24-hour bit is read from the alarm bank, where it is.

**Vitrine:** `src/cores/amiga/vamiga/Components/RTC/RTC.cpp` (`vitrineBatteryKept`), set in `src/cores/amiga/machine.cpp`.

**Evidence:** `[amiga3000]` "Amiga 3000 and 4000: Kickstart leaves the battery-backed clock as it was set".

## 2026-12-23 21:55 +0000: an extended DSK sector with no address mark and nothing stored has no data field

An extended DSK sector whose ST1 has MA set and whose stored length is 0 was given 512 bytes of zeros and a good data
mark. It now has an ID with no data field, so a read finds no data mark, as the disk's own controller did.

**Vitrine:** `src/devices/storage/floppy/formats/dsk/dsk_format.cpp`.

**Evidence:** the media tool's `[media]` tests of a DSK's sectors.

## 2026-12-24 06:08 +0000: the uPD765 sets CM for a sector that SK skips

READ DATA with SK = 1 passed a deleted sector over without setting CM in ST2. The data sheet's table has CM set there too. Sectors past the
one that TC stops in don't count, and MT still goes on to the second side.

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`.

**Evidence:** *Super Boulder Dash* (Electronic Arts, IBM PC) reads a random deleted sector through the BIOS, which sets SK, and looks for CM.
`[upd765]` "uPD765 Read Data with SK skips a deleted sector and still sets Control Mark".

## 2026-12-24 06:27 +0000: the uPD765 ends READ DATA at an ID with a CRC error

A sector whose ID has a CRC error had its data transferred, and its data field's error and mark reported too. The data sheet has the command
end there: DE without DD, no data.

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`.

**Evidence:** Electronic Arts' loader (*Super Boulder Dash*, *One-on-One*, IBM PC) wants ST0 40h, ST1 20h, ST2 0 of such sectors.
`[upd765]` "uPD765 Read Data of a sector whose ID has a CRC error ends there with Data Error alone".

## 2026-12-24 21:15 +0000: the WD1793's steps and its track register

The Step, Step In and Step Out commands set the track register to the head's place whether or not the command asked for it (bit 4).
By the data sheet they leave it alone without the bit and add or take one with it; and going out with the head at track 0 already, the
chip makes the register 0.

**Vitrine:** `src/devices/storage/floppy/controllers/wd1793/wd1793.cpp`.

**Evidence:** Luxor's disk controller (ABC 800 with the ABC 832) writes 6 to the register and steps out until it reads 0: it did so for
ever. `[wd1793]` "WD1793: a step changes the track register only when told to, and a step out at track 0 makes it 0".

## 2026-12-24 22:10 +0000: the 6800's CLI and TAP let one more instruction pass

Clearing the interrupt mask with CLI or TAP takes effect after the next instruction, so `TAP`, `SEI` never lets an interrupt in. The
processor accepted it straight after the TAP. AIHawk's MC6800 (`CPUs/MC6800/MC6800.cs`, the CLI and TAP cases) should be checked for the
same.

**Vitrine:** `src/devices/cpu/m6801/m6801.h` (MC6800, MC6801, MC6803, HD6301 and MB8861).

**Evidence:** the HX-20's ROM puts the mask back into an interrupted program with `PULA, TAP, SEI, TPA, PSHA, RTI`. Its power switch
interrupts for as long as it is off, and with BASIC running the machine never got past that and never switched off. `[m6801]` "M6801: TAP
and CLI let one more instruction pass before an interrupt" and `[hx20]` "HX-20: the switch, the reset button and the battery".

## 2026-12-25 02:40 +0000: uPD765: a seek that doesn't move the head has nothing to settle

A SEEK to the cylinder where the head already is, or a RECALIBRATE at track 0, waited for the drive's settling time (15 ms) before
its interrupt, as if the head had moved. It ends after a step's time now. (At once is too soon: the M5's FD-5, the alphaTronic PC
and the PC-6601 aren't ready for the interrupt yet, and find no disk.)

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `clock_seeks`.

**Evidence:** the Bondwell 12's BIOS seeks before every sector and its disks' interleave leaves about 11 ms between two: with the
wait each sector took a turn of the disk. `[upd765]` "uPD765: a seek that moves nothing takes a step's
time and doesn't settle".

## 2026-12-25 09:17 +0000: the uPD765 says MA, not ND, for a track of the other density

READ DATA and WRITE DATA on a track with no ID address mark that the command's density can read (an FM command on an MFM track, or the
other way about) ended with ND, "no data". The chip never sees a mark, so it is MA, "cannot detect the ID address mark within
two turns" (NEC's data sheet, ST1 bit 0). A track with marks but not the sector stays ND.

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`, `not_found`.

**Evidence:** TI's HX5102 disk drive tries FM first, and goes to MFM only when it gets MA; with ND it tried FM for ever. `[upd765]`
"uPD765: a track of the other density has no address mark (MA); one without the sector has no data (ND)".

## 2026-12-25 17:00 +0000: PET: the IEEE-488 receivers hear the computer's own drivers

PIA 2's port A (the data) and the EOI input on PIA 1's CA1 side read only what other devices put on the bus. The receivers are on the
same lines as the computer's own drivers, so it reads its own byte and its own EOI back.

**Vitrine:** `src/cores/pet/pet.cpp`, `bus_lines` and where it feeds the PIAs.

**Evidence:** Commodore's "DIAGNOSTIC 8296 V2.0" says `BAD DIO1`, then `EOI BAD`, without them, and OK with both. The test ROM in
`tests/roms/pet` checks the data lines on every model.

## 2026-12-26 09:00 +0000: WD1793: a step out against track 0 doesn't turn the remembered direction

**What:** a Step-out (`6xh`, `7xh`) with the head already on track 0 left the chip's remembered direction pointing
inwards, so a plain Step (`2xh`, `3xh`) after it moved the head in. The chip keeps the direction of the last step command
it was given, whether the head could move or not.

**Vitrine:** `src/devices/storage/floppy/controllers/wd1793/wd1793.cpp`, where a Type I command starts.

**Evidence:** the DEC Rainbow's ROM steps out past track 0 and then steps "the same way" in its drive test, which failed
before. `wd1793_tests.cpp` has the case.

## 2026-12-27 09:40 +0000: flux images: high density, worn disks, and dumps that begin with the index

**What:** four faults in the flux loaders.
- The data separator always started from a 2 us cell and stays within 15 % of it, so an SCP, KryoFlux or HxC stream dump of a
  1.2 or 1.44 MB or 8-inch disk came out as garbage. The nominal cell (2, 1.2 or 1 us) is found from the intervals first.
- Each interval was rounded to cells by itself. A late transition makes one interval long and the next short; part of the error is
  carried to the next one now.
- A KryoFlux stream was recognised only when its first block was type 1 or 4. It can be the index's (type 2), and then the track
  was dropped.
- A written HFE said high density (500 kbit/s) in its header whatever the disk was.

**Vitrine:** `src/devices/storage/floppy/formats/`: `flux/flux_tools.cpp` (`nominal_cell_time`, the separator),
`kryoflux/kryoflux_format.cpp` (`is_kryoflux_stream`), `hfe/hfe_format.cpp` (`hfe_from_flux`). HFE version 3 is read there as well.

**Evidence:** real dumps (`docs/flux-formats.md`): Jane for the X68000 (SCP) went from 43 bad sectors to none, and Frontier for the PC
(raw) from 720 sectors to 1,440. `[flux]` has the synthetic cases.

## 2026-12-30 07:42 +0000: uPD765: a write's interrupt comes after its CRC

**What:** the result phase and the interrupt of WRITE DATA came with its last byte, or at once with TC when TC stopped it before
EOT. The chip still writes the CRC then, so they come about 154 us later, as they did for a read already. TC given in that time
ends the command normally.

**Vitrine:** `src/devices/storage/floppy/controllers/upd765/upd765.cpp`: `finalize_write`, `terminal_count`, `begin_post`.

**Evidence:** the P2000M's Disk BASIC gives TC and then returns from its transfer routine; its interrupt handler drops the wait
loop's return address, so an interrupt before the return left it waiting, and `SAVE` failed with "Disk I/O error".

## 2026-12-30 07:55 +0000: WAV tapes: edges between the samples

**What:** an edge was put on the first sample past it, so a pulse's length was right to a whole sample only: 45 us at 22 kHz, where
many machines' short pulse is 200 us. The edge is placed between the two samples now, by where the line between them crosses.

**Vitrine:** `src/devices/storage/tape/formats/wav/wav_format.cpp`, the loop that makes the periods.

**Evidence:** Tool 80 for the Tesla Ondra (22 kHz) lost its first block and never started; it loads now. `tape_tests.cpp` has a
tone whose half waves are 4.7 samples long.
