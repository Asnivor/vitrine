<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Kevin Thacker's FDC suites on the +3

Kevin Thacker's Arnold test distribution carries self-checking test suites for the uPD765. Each was
run on a real 6128 with a real 3" drive (NEC D765AC-2), and each comes as a CPC and a +3 disk:
`fdc_gen`, `fdc_read`, `fdc_seek`, `fdc_write`, `fdc_wp`, `fdc_time`, `fdctest3`. AIHawk ran the CPC
builds against its `Upd765Fdc.cs` (2026-10-09/11, `aihawk-docs/cores/fdc-hardware-tests.md`), the
controller Vitrine's uPD765 is ported from. Its notes say the +3 builds were not run. This is the
first run of them, on Vitrine's +3 (2026-10-15).

## Running them

They are local and hidden: the disks are not ours to commit, and a suite takes minutes.
- `tests/data/local/fdc_suites/<suite>/` holds each suite's `spec_fdctest.dsk` and `fdctest.asm`.
  Copy them from the distribution's `test/disc/<suite>/`.
- `tests/data/local/fdc_suites/font.bin` is the suite's 4x8 font (`test/lib/spec/font.bin`).
- Run `vitrine_tests "[fdcsuite]"` in a Release build. Environment variables:
  - `VITRINE_FDC_SUITE=<suite>` runs one suite.
  - `VITRINE_FDC_FRAMES` sets the frame budget.
  - `VITRINE_FDC_TRACE=1` logs jumps out of the program and the code it stalls in.
- Each suite writes `results/<suite>.txt` (every test's verdict and its differing got/expected
  pairs, the prompts answered, the final screen) and `results/<suite>.png`.

The harness is `src/cores/zxspectrum/tests/fdc_suite_tests.cpp`. It works like this:
- **Loading.** The disks' files were written by a CP/M tool, so +3 BASIC won't LOAD them. The harness
  enters +3 BASIC, reads `FDCTEST` off the disk itself into `&8000` (stripping its +3DOS header),
  patches it, and starts it.
- **Menus.** They're answered as a +3 is built: NEC D765AC-2, /DACK through a resistor, a two-drive
  interface, no multi-drive tests, drive 0, 40-track single-sided, slow ready. The screen is read
  with the suite's own font to tell which menu is showing.
- **Results.** Each one is taken from the suite itself:
  - the runner's `JP (HL)` (`jphl`) starts each test, with IX on its table entry and so its name;
  - `simple_results` gets the got/expected pairs (IX, BC).

## The Spectrum builds' own bugs

Nobody had run the +3 builds through, and they stop long before the end on any machine. The harness
deals with seven bugs, which real hardware would hit too:

| | Where | Bug | Patch |
|---|---|---|---|
| 1 | `lib/spec/writetext.asm` | `refresh_coords` pushes HL, DE, BC and calls `scc2`, a label inside `set_char_coords` past its pushes, so `scc2`'s RET goes to the caller's HL (a screen address) and runs whatever is there. Text crawls out a character every few thousand frames. | The call goes to `set_char_coords`, which pushes for itself and stores the same coordinates again. |
| 2 | `lib/spec/keyfn.asm` | `wait_key` returns the keyboard matrix ORed together, not a character, so `choose_num` (`CP '1'`) never accepts an answer. | `wait_key` is answered at its entry: the CPU returns from it with A holding the answer's character, chosen by what is on the screen. |
| 3 | `lib/spec/init.asm` | The IM 2 table is at `&FDFD-&FEFF`, inside the 8K data buffer (`&DF9A-&FF99`) that the suite clears before its tests. The next interrupt vectors to `&0000` and resets the machine. | The table moves to `&5C00` (I = `&5C`, the JP at `&5D5D`), over 48K BASIC's system variables, which nothing uses here. |
| 4 | the build's layout | `result_buffer` follows the program (`&FF9A` in `fdc_read`), under SP = `&0000`. A test with many results overwrites the stack. | Every `LD IX,result_buffer(+n)` points at `&5E00` instead: 8.5K to `&7FFF`. |
| 5 | `lib/test.asm` | `run_all_tests` ends each test with `JR run_tests`, not `JR run_all_tests`, so every test nests a call deeper. About 50 tests in, the stack is down in the data buffer and a read overwrites a return address. | The JR goes to `run_all_tests`. |
| 6 | `fdctest3` "format (all GPL)" | It calls `common_read_data`, which already ends `JP fdc_result_phase`, and then `fdc_result_phase` again. That waits for ever on an idle FDC (MSR `&80`). | The test is skipped. |
| 7 | `fdctest3`'s test table | It ends with `END_TESTS`, which is not the end macro (`DEFINE_END_TEST`), so the assembler made it a label and wrote no end marker. After the last test the runner takes the format tables that follow for a test, and jumps to `&0240`. | At `jphl`, an entry that isn't a printable name with an address in the program ends the run, as `run_all_tests`' `RET Z` would. |

Patches 3 and 4 put the IM 2 table and the result buffer in contended memory (bank 5). That costs an
interrupt a few T-states, and only result-phase stores touch the buffer, so nothing the suites time is
affected.

A `DEFINE_MESSAGE` entry (a heading, address 0) would `JP (HL)` to `&0000`. The harness returns from
it instead.

**Skipped:**
- **Retired tests.** The disks' builds are older than the `.asm` files beside them, and still run
  tests that the author has since commented out (`;;DEFINE_TEST`). These are skipped, read from the
  `.asm`. They include "seek (command during seek)", which hangs, and "write data (overrun)", whose
  `18*512` result pairs (18K) run past `&FFFF` on a real +3 too.
- **Tests that don't fit a Spectrum.** Their results are larger than all free memory:
  - `fdctest3` "read track (MFM)": 8192 pairs, 16K.
  - "read data overrun (multi sector)" and "write data overrun (multi sector)": `8*2048` pairs, 32K.
  - "format (all GPL)", bug 6 above.

**Not runnable:**
- **`fdc_time`.** Its `spec_fdctest.dsk` is byte-identical to `fdc_write`'s, a stale copy in the
  distribution, so it has no +3 build.
- **`fdc_wp`** runs: at its "Please WRITE PROTECT disc" prompt the harness sets the disk's
  write-protect tab (`MediaBay::set_write_protected`, the Media screen's Protected/Writable button).

## What they found in Vitrine's uPD765

- **Drive polling.** `fdc_gen` "motor on (wait), sense int, motor off (wait), sense int" expects
  Sense Interrupt to report the drive's READY line changing: `&C0` when the motor comes up, `&C8`
  when it stops, each with the PCN. Without it, `get_ready_change` loops for ever and the suite hangs
  there. The uPD765 now polls its drives while idle, as the chip does (MAME models it; Fuse and the
  C# original don't). Details are in [aihawk-backport-log.md](aihawk-backport-log.md).
- **Knock-on.** Vitrine's own tape-to-disk multi-load routine took the first Sense Interrupt result
  that wasn't `&80` as the end of its seek. A ready change can come first, so it now waits for SE.
- **DTL.** READ DATA with N = 0 now transfers DTL bytes of each sector (the chip reads the rest for
  the CRC), as the datasheet says. Before, it transferred the whole sector. `fdctest3`'s "read data
  (all dtl) (N=0)" can't confirm this, because its expected table is built wrongly (below).

## Results

Run on 2026-10-15, release build, with the polling change:

| Suite | Pass | Fail | Skipped | Runs to the end | AIHawk, CPC build (newer) |
|---|---|---|---|---|---|
| `fdc_gen` | 24 | 1 | 8 | yes | 9 / 3 |
| `fdc_read` | 29 | 27 | 4 | yes | 18 / 39 |
| `fdc_seek` | 35 | 5 | 7 | yes | 49 / 4 |
| `fdc_write` | 7 | 5 | 1 | yes | 15 / 7 |
| `fdctest3` | 21 | 37 | 4 | yes | 18 / 2 |
| `fdc_time` | no +3 build | | | | 6 / 6 |
| `fdc_wp` | 10 | 0 | 0 | yes | 10 / 0 |

The two columns don't compare test for test. The +3 disks carry older builds, with different test
tables (fewer write tests, more seek tests). AIHawk counted the suites' on-screen verdicts, while
this counts `simple_results` calls.

## The failures, by kind

Open: the groups listed after the notes below. Three tests were fixed on 2026-11-04 (below).

**Rerun 2026-11-04** (release, e62b774), after ee70cf2 (FORMAT and WRITE DATA ask for their first byte when the
disc gets there), b482d58 (READY tied high, off by default) and d5999fd (the MF bit picks MFM or FM): the same
counts in every suite, and no test changed verdict. The earlier results are kept beside the new ones
(`results-2026-10-15/`). One group moved closer: `fdc_read`'s "read id mfm on fm" and "read id fm on mfm"
(and their "(2)" runs) now give the chip's ST0 and ST1 (abnormal end, Missing Address Mark), where before
the wrong density was read as if it matched. They still fail on the CHRN, which on the chip is whatever its
registers last held (&10 &1D &02 &05...), the same drifting CHRN as READ ID with the drive not ready below.

**Fixed 2026-11-04:** `fdc_write` "write data & write deleted data (change data mark)" now passes (8 pass, 4
fail). READ DATA meeting a deleted sector reads it and ends; when that sector is EOT the chip reports End of
Cylinder as usual (ST0 &40, ST1 &80, ST2 &40 CM), where Vitrine had stopped before its EOT check (ST0 and ST1
0). The other suites' verdicts are unchanged.

**Fixed 2026-11-04:** SPECIFY's step rate, head load and unload times are in the 4 MHz chip's units
(2 ms a step unit, twice the datasheet's 8 MHz figures): the CPC and the +3 clock it at 4 MHz. `fdc_seek`
"specify during seek" now passes (36 pass, 4 fail). "Specify (step rate time)" can't pass on a +3, as its
table counts the CPC's 300 Hz interrupts, but its counts now match the table scaled to 50 Hz within one
or two (31, 29, 27, 25 against 32.8, 30.7, 28.7, 26.7), where before they were half that.
**Fixed 2026-11-04 (status bytes):** the CPC's and the +3's data separators recover MFM only, so an FM
command finds no address mark even on an FM-formatted track (the chip's `fm_reads` wiring option, off on
both). `fdc_read`'s "read id fm on fm" (and "(2)") now gives the chip's ST0 &40, ST1 &01 too, as "mfm on fm"
and "fm on mfm" already did. All four still fail on the drifting CHRN, so the counts are unchanged
(fdc_read 29 pass, 27 fail).
**Rerun 2026-11-04 on a blank disc** (release), after the SC 0, DMA mode and blank-disc fixes: the harness now
inserts a blank 40-track disc, as the suites expect, instead of the program's own disc. `fdc_gen` 24 pass, 1
fail; `fdc_read` 30, 26 (the DMA test now passes); `fdc_seek` 36, 4; `fdc_write` 8, 4; `fdc_wp` 10, 0;
`fdctest3` 21, 37, 4 skipped. `fdctest3` takes more frames on the blank disc, as its long failure listings
page one screen at a time, so the harness gives it 250,000 frames. `fdc_time` (a copy of `fdc_write`'s disk,
above) gives 8, 4 and does not finish.
- **READ ID with the drive not ready** (`fdc_gen`'s one failure). Hardware reports MA with drifting
  CHRN (`&40`, `&01`), not NR (`&48`). This is AIHawk's open item too. The READ ID and READ DATA
  tests on FM and unformatted tracks, which failed before, are among the retired tests.
  Looked at again 2026-11-04: the test picks its table by chip, and the +3 disk uses the D765A's. Each
  of its three rounds turns the motor on, seeks to track 16, 17 or 18 and does a READ ID (the test
  disc's IDs there are 16,0,1,5; 17,1,2,4; 18,2,3,3), seeks to 28, turns the motor off and does the
  READ ID that is checked. The D765A (`d765a_res_read_id_nr`) ends ST0 &40, ST1 &01 (MA), CHRN
  `10 08 02 05`, `11 08 02 04`, `12 08 02 03`: C and N from the last ID read, H = 8 and R = 2 from
  nowhere the test sends. The 8272 and Z0765A (`u8272_res_read_id_nr`) end NR (ST0 &48) with C = 28
  (the track seeked to), H and N from the last ID and R = 1. Not modelled yet: why the D765A sees no
  ready problem (it may ignore READY for READ ID, or the disc is still turning just after the motor
  stops while nothing is read; the two differ for an empty drive, which Vitrine's tests pin as NR), and
  the constant H and R, are both unknown, and the test would still fail on the CHRN.
- **`fdc_read` "read id (formatted unformatted)" and "(2)"** (2026-11-04). `format_test_disk` makes
  track 8 unreadable by formatting one N = 7 (16K) sector, which on a drive wraps round over its own ID.
  Vitrine kept the ID readable (READ ID gave ST0 0, CHRN `08 00 00 00`); it now wraps a FORMAT longer than
  a revolution, and READ ID there ends ST0 &40, ST1 &01 (MA), as the table has. Both still fail, and
  can't pass on this disk: for the D765A both tests run the "(2)" routine (&9CC9), whose third round
  seeks to &11, reads C &12 and stores nothing, while the table has three rounds. Rounds 1 and 2 also
  differ on the CHRN after the failed READ ID. The author's note in the current `fdc_gen` source gives the
  D765A's as "C = previous C, H = track, R = 2, N = previous read N" (`10 08 02 05`, `11 08 02 04`), and
  the other chips' tables as C = track, H and N from the last command, R = 1. Not modelled: the same
  D765A table is used for "read id not ready", which seeks to &1C, so "H = track" isn't settled.
- **Ready-change reads and writes** (`fdc_read` "ready change between/during sectors", `fdc_write`
  "ready change between/during sector"). The got data is `1, &80` pairs where 7-byte results are
  expected. A suite fault (2026-11-04, from the +3 binaries): each round sends the command, takes 512
  (or &1F0 + n) bytes, then turns the motor off, waits about a second and sends SENSE INTERRUPT until
  the first result byte is &80 (`fdc_read` &B36B and &BD56, `fdc_write` &A20B and &ABF6), and stores
  only that last result. The send routine skips its byte while the chip is offering results, so the
  read's or write's own 7 bytes are swallowed by the loop on any chip, and every round records `1, &80`.
  The tables (7 bytes a round, `res_d_rc` and the like) are for the current `fdctest.asm`, which reads
  the result phase itself (`fdc_result_phase`, `get_results`). Not evidence of a fault.
- **`fdc_read` EOT, skip and R = EOT = &FF groups.** AIHawk found these compare against the previous
  test's table (`cm_eot` overwrites HL before `LD (results),HL`): the suite's fault. "Read data (R=EOT=ff)"
  is also a stale table (2026-11-04): the +3 disk expects ST1 &10 (Overrun), the current `fdctest.asm`'s
  `res_d_ff` has ST1 &80 (End of Cylinder), and Vitrine gives &80.
- **`fdc_read` "read data (sector not found)"**: the +3 disk's stale table (2026-11-04). It expects R &41,
  though the command asks for R &40 (No Data reports the command's R); the current `fdctest.asm` has
  moved the test to track 3 and expects R &40, as Vitrine gives on the +3 disk's track.
- **`fdc_read` "read deleted data"**: a suite fault in the +3 disk (2026-11-04). Its routine reads track
  &15, R 2 (Vitrine: 512 bytes, End of Cylinder, C &15, R 2), but passes `copy_results` the table at
  &8E74, which belongs to another test (C 0, R &41, and a leading MSR byte this routine never records);
  its own table, just after the routine at &91C4, is unused. The current `fdctest.asm`'s version is a
  different test again (track 1, R &41). Not evidence of a fault.
- **`fdc_read`'s eight skip/no-skip deleted-data variants** ("read data" and "read deleted data", (skip) and
  (no skip), odd sectors and group of sectors): no expected values in the +3 disk (2026-11-04). Each
  routine (&955D-&964C) reads 45 sectors of track &14 or &15 and jumps to `do_results` without calling
  `copy_results`, so they compare against whatever the test before left in the buffer. Not evidence of a
  fault.
- **`fdc_read` "read id"** (2026-11-04): its table has the MSR straight after READ ID as &30 (busy,
  execution); Vitrine gives &10 (busy while the head loads). But `fdc_gen`'s "read id" and `fdc_seek`'s
  "seek (try read id during seek)" and "seek (wait for end without sense int), then read id" expect &10
  (&11 with the seeking drive's bit) at the same point. Making READ ID show &30 at once (tried) fixed this
  one and broke those three, so it isn't the command: most likely the head was still loaded from the
  test before on the author's machine (head unload time), which is Vitrine's model. Settled 2026-11-04:
  the +3 builds of `fdc_read` and `fdc_gen` run the same code for "read id" (seek to &1C, READ ID, read
  the MSR at once; `fdc_read` &9ECD, `fdc_gen` &8F48, the same send routine) straight after the same
  test ("motor on (wait), sense int, motor off (wait), sense int"), and their tables differ only in that
  byte, &30 against &10. So it varied between the author's runs, not with the command. Vitrine keeps
  &10, which `fdc_gen` and both `fdc_seek` tests have. The current sources record no MSR in this test.
- **`fdc_read` "read data then sense int" and "read data (side 1) (ss)"**: no expected values in the +3
  disk's routines (no `copy_results`, nothing filled in), so they compare against the previous test's
  bytes. Not evidence of a fault.
- **`fdc_read` "read data (msr bit 5) (dma)": fixed 2026-11-04 (passes in the suite rerun
  above).** SPECIFY's ND bit was saved but did nothing. In DMA mode the MSR never shows bit 5 (NDM) or a
  byte for the CPU during execution, and on the CPC and the +3, which have no DMA controller, a read moves
  no bytes and ends ST0 &40, ST1 &20, ST2 &20 (Data Error in the data field), R unchanged: the suite's
  table for /DACK through a resistor, as on the 6128 (`res_d_dma`; with /DACK tied to +5 V it would be
  Overrun, `dack5v_res_d_dma`). The test's table on the +3 disk has a measured MSR byte (&10, busy only)
  first. Writes in DMA mode keep the Overrun ending (no test covers them). The chip now starts in non-DMA
  mode, as both ROMs set it, so a machine that never sent SPECIFY still reads. The suites' readme agrees
  (on a CPC a read in DMA mode is a read error, on a CPC+ an overrun) and adds that on a CPC every read
  after DMA mode has been on errors, even once it is off again, cause unknown, which is why the DMA tests
  come last. That lingering error isn't modelled.
- **`fdc_seek`'s two "seek drive n and drive n+2" tests**: the +3 disk's stale tables (2026-11-04; its
  step-rate tests are covered above). Units 0 and 2 are one drive on the CPC as on the +3 (only US0 is
  wired), so the CPC's results apply. The current `fdctest.asm` picks the table by chip, and its NEC
  D765A tables are exactly what Vitrine gives: "(n->10, n+2 -> 10)" PCNs 5 and 5, READ ID C = 5
  (`d765a_res_seek2_two_drives`); "(wait all seeks)" PCNs &18 and &0F, READ ID C = &13
  (`d765a_res_seek3_two_drives`, "25+5"). The +3 disk compares with the default tables (PCNs 10 and 10;
  &27 and 0), from before the per-chip ones. Not a fault.
- **`fdc_seek` "seek (seek then ready change after)"**: the +3 disk's stale table (2026-11-04). It seeks
  to track 3, stops the motor, takes the ready change, turns the motor on (waiting about 1.3 s and
  clearing the interrupts) and does a READ ID. The +3 disk expects MA (ST0 &40, ST1 &01) with CHRN
  `03 00 01 02`; the current `fdctest.asm`'s `res_seek_rc_after` has a normal READ ID, ST0 &00 and
  CHRN `03 00 41 02`, which is what Vitrine gives. The Sense Interrupt before it (&20, track 3)
  already passes. Not a fault.
- **`fdc_write` "wrong cylinder", "not ready".** The wrong-cylinder table is known stale (AIHawk).
  "Not ready" is the +3 disk's stale table (2026-11-04): its expected count is &0200 (512 bytes taken,
  then ST0 &48), but the current `fdctest.asm` has `res_d_nr: defw &0`, the rest byte for byte the same,
  so the author corrected it to no bytes taken after the +3 builds were made. Vitrine takes none, as
  the corrected table says. Not a fault. ("Change data mark" is fixed above.)
- **`fdctest3` FORMAT results.** Most of its format failures expect the result CHRN `14 04 01 02`
  where Vitrine gives zeros. AIHawk's open item: on hardware a FORMAT returns the same CHRN each time,
  and where it comes from isn't understood well enough to model. Looked at again 2026-11-04, with the
  tables decoded (below). Only two tests carry real tables for it: "format (ss)" (two FORMATs, SC 1,
  N 2 then 3, IDs 20,0,&41,2 then 21,1,&42,3 on heads 0 and 1: both `14 04 01 02`, with a READ ID
  between them reporting the sector it found, 20,0,&41,2) and "format (not ready)" (ST0 &48, `14 04
  01 02`). So it isn't the last ID written. The author's comments in `fdctest.asm` add a hardware
  reading: above "format (512K * 11)", `07,48,00,00,14,04,0b,02,00`, a not-ready READ ID after
  formatting 11 sectors of N 2 at track 20, so R = &0B there. With "format (not ready)" (SC 1, nothing
  formatted, R = 1), that suggests R is loaded from SC and N from N when the command is given, and C is
  the track (20); H = 4 isn't a head any test sends, and is unexplained. But "format (ss)"'s second
  FORMAT (N 3) is tabled with N = 2, against it. Left open: two readings and a conflicting table aren't
  enough to model it. (The other tests expecting `14 04 01 02` have no table of their own: below.)
- **`fdctest3` "scan high or equal (cpu=pattern, sector=ff)"**: the +3 disk's stale table (2026-11-04).
  It expects ST2 &04 (Scan Not Satisfied); the current `fdctest.asm`'s `res_scan_hequal_fdd_ff` has ST2
  0 (a sector of &FF is high or equal to any pattern), and Vitrine gives 0. Not a fault. (The equal and
  low-or-equal versions keep ST2 &04 in both, and pass.)
- **`fdctest3` "scan equal (all STP)"**: a placeholder table (2026-11-04). The +3 binary writes a sector
  of &FF at R &41, then scans it with EOT &FF for every STP, the host sending zeros (the counting loop
  sends &00). Its table is one constant row, 513 bytes and Scan Hit, the same as the .asm's untested
  `res_scan_hequal_stp`. The suite's own passing "scan equal (cpu=pattern, sector=ff)" shows that a disk
  &FF doesn't match a host byte that isn't &FF, so zeros against &FF are Not Satisfied, as Vitrine
  reports. The current `fdctest.asm` has rewritten the test (track 19, a measured table), so it can't be
  compared either. Not evidence of a fault.
- **`fdctest3` tests with no expected values** (found 2026-11-04, in the +3 binary and the .asm alike):
  "write sector (using read data_register)", "read sector (using write data register)", "format
  512K*9 then 8KB", "format (512K * 11)" and "format (force data error)" never call `copy_results` or
  fill in the expected bytes, so they compare against whatever the previous test left in the buffer
  (here "format (not ready)"'s `07 48 00 00 14 04 01 02`). They can only pass by coincidence; their
  failures say nothing about Vitrine. "format id/read track (all N)" is the same (no expected values), though the author's
  comment over it records the hardware finding: every N can be used, the size capped at 32768 bytes
  for N >= 7.
- **The suite's expected tables (decoded 2026-11-04).** `copy_results`, in the suites' library (not in
  the distribution), was disassembled from memory (`VITRINE_FDC_DUMP=<file>` in the harness saves the
  Z80's 64K at the first results; it is at &BCB6 in `fdctest3`). It copies the table at HL into the
  expected half of the got/expected pairs at IX, one byte each, except after an `&fe`: `&fe,&00` ends
  the table; `&fe,&fe` and `&fe,&ff` are those bytes; `&fe,&01` ORs the drive (US1-0) into the byte
  before (ST0's unit bits), `&fe,&02` the drive and head bits (2-0); any other `&fe,n` ORs in the
  drive's bit (1, 2, 4, 8: ST3-style). So `7,&48,&fe,&01,0,0,&14,4,1,2` is seven result bytes: ST0
  &48 (with the unit), ST1 0, ST2 0, C &14, H 4, R 1, N 2. The `defw &0` some tables start with is
  two expected bytes (a transfer count of zero), not a header.
- **`fdctest3` "read data (all dtl)" / "(all gpl)".** These count the bytes a READ DATA transfers.
  - The N = 0 expected table is built wrongly by the suite: its loop steps IX by 128, or by the
    DTL, instead of 4.
  - The N = 1 and N = 2 tables expect 256 and 512 bytes from a sector formatted with a 512-byte data
    field and an ID of that N. A suite fault (2026-11-04, from a log of the bytes the +3 binary sends
    the FDC): `read_data_mfm_n_dtl` calls `set_mfm` before `read_data_n_dtl` pushes A as N, and
    `set_mfm` leaves the command's MFM bits (&40) in A. So every MFM "all dtl" test, N = 0, 1 and 2
    alike, formats an ID with N = &40 and reads with N = &40. The current `fdctest.asm` has the same
    order. The FM ones go through `set_fm` and send N = 0. The tables can't be hardware results of this
    code: one N for all three tests would give one count, not 256 and 512. Vitrine transfers 128
    bytes for N = &40. The "all gpl" tests, which keep their N, pass for N = 1 and 2 (256 and 512).
- **`fdctest3` SCAN "sector not found"** (equal, low or equal, high or equal): the +3 disk's stale
  tables (2026-11-04). Its table is `07 00 fe01 00 08 00 00 41 02` with BC = 8 (a scan hit on R &41),
  and leaves out the two-byte count its own code stores first, so every byte compares one pair out.
  The current `fdctest.asm` has `res_scan_eq_nf: defw &0` then `7,0,fe01,4,0,0,0,&42,2` with BC = 10
  (No Data on R &42), and Vitrine's eight compared bytes are that table's first eight exactly. Not a
  fault.
- **`fdctest3` "format (FM) (all SC)": SC 0 fixed 2026-11-04.** The author's note on the test reads
  "TESTED (SC=0 -> 256, all others SC -> SC)": SC 0 formats 256 sectors, taking 1,024 ID bytes, where
  Vitrine ended the command at once and took none. Its result CHRN is the open register question above,
  so the test still fails on those bytes. The FM *read* tests beside it are marked by the author
  "maybe fm can't be formatted and read by cpc?": untested guesses, which the MFM-only separator
  (above) answers.
- **`fdctest3` FM reads, READ TRACK and the overrun counts.** To look at, group by group. Compare each
  failing table with the current `fdctest.asm` first: the +3 builds are older, and three of their
  tables have now been found stale (above).

## Next

- Work through the failure groups above, each against the datasheet and the CPC results, and note
  which are the +3's wiring and which are the controller's.
- The same harness approach for the WD1772 (+D) once it exists.
