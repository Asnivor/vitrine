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
- **READ ID with the drive not ready** (`fdc_gen`'s one failure). Hardware reports MA with drifting
  CHRN (`&40`, `&01`), not NR (`&48`). This is AIHawk's open item too. The READ ID and READ DATA
  tests on FM and unformatted tracks, which failed before, are among the retired tests.
- **Ready-change reads and writes** (`fdc_read` "ready change between/during sectors", `fdc_write`
  "ready change between/during sector"). The got data is `1, &80` pairs where 7-byte results are
  expected, so the commands are being refused or are answered by a Sense Interrupt. This is the +3's
  motor and ready wiring (port `&1FFD` bit 3) against the CPC's, and the test's own timing of the
  motor stop. It needs a trace.
- **`fdc_read` EOT, skip and R = EOT = &FF groups.** AIHawk found these compare against the previous
  test's table (`cm_eot` overwrites HL before `LD (results),HL`): the suite's fault.
- **`fdc_seek`'s two "seek drive n and drive n+2" tests** (its step-rate tests are covered above). On the +3 only US0 selects, so units 0 and 2 are one drive,
  unlike the CPC tables.
- **`fdc_write` "wrong cylinder", "not ready".** The wrong-cylinder table is known stale (AIHawk).
  "Not ready" expects the 512 bytes to be taken (the count's high byte 2) with ST0 &48: the chip
  asks for the data though the drive isn't ready. To look at. ("Change data mark" is fixed above.)
- **`fdctest3` FORMAT results.** Most of its format failures expect the result CHRN `14 04 01 02`
  where Vitrine gives zeros. AIHawk's open item: on hardware a FORMAT returns the same CHRN each time,
  and where it comes from isn't understood well enough to model.
- **`fdctest3` "read data (all dtl)" / "(all gpl)".** These count the bytes a READ DATA transfers.
  - The N = 0 expected table is built wrongly by the suite: its loop steps IX by 128, or by the
    DTL, instead of 4.
  - The N = 1 and N = 2 tables expect 256 and 512 bytes from a sector formatted with a 512-byte data
    field and an ID of that N. Vitrine transfers 128. This is open. Start with how many bytes the
    test's counting loop takes before the overrun ends the command.
- **`fdctest3` SCAN "sector not found", FM reads, READ TRACK and the overrun counts.** To look at,
  group by group.

## Next

- Work through the failure groups above, each against the datasheet and the CPC results, and note
  which are the +3's wiring and which are the controller's.
- The same harness approach for the WD1772 (+D) once it exists.
