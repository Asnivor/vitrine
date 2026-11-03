# The C64 against VICE's test programs

VICE's `testprogs` are the community's measure of C64 accuracy: Andreas Boose's VIC-II and CIA tests,
Wolfgang Lorenz's CPU suite, and many more. Each program's result can be read by its test bench, and
Vitrine runs them as VICE's own bench does.

## The harness

`C64: VICE's test programs, by folder` (`[.testprogs]`, `src/cores/c64/tests/c64_testprogs_tests.cpp`)
reads VICE's `testbench/c64-testlist.in` and takes each **"exitcode"** test in the chosen folders (default
CIA, CPU, interrupts, VICII, general, REU and GEO-RAM; `VITRINE_TESTPROGS=CIA,VICII` for others):
- **The model:** each runs on the model its options name: PAL or NTSC, the old or new CIA (a C64 or a C64C),
  and the REU's or GeoRAM's size (`reu512k`, `reu2m`, `geo512k`). Tests needing a cartridge, a disk or a particular SID are left out.
  Programs saved from `$0800` (BASIC's leading zero byte with them) run like those from `$0801`.
- **Commodore's ROMs, no drive.** The harness puts the program in memory, sets BASIC's pointers and types
  RUN. That is the harness's shortcut, never the core's (decision 4).
- **The result:** the program writes it to `$D7FF` (0 passed, `$FF` failed). The C64's sync setting "Test
  bench register" (off by default) catches that write instead of the SID; the harness reads it from the Debug
  memory domain.
- **Timing:** each test runs until its result comes, or for the cycles VICE's list gives it.
- **Speed:** tests run in parallel, one session each, about 10 minutes for the 702 in release.
- **Output:** the results go to `build/c64-testprogs.txt`, with a pass count per folder.

The test programs come from VICE's SVN (`svn.code.sf.net/p/vice-emu/code/testprogs`). They are kept locally in
`tests/data/local/c64/ref/vice-testprogs`, since their licences vary and they are never committed.

## Results

| Folder | First run (2026-10-18) | 2026-10-20 | Now (2026-10-31) |
|---|---|---|---|
| general | 312 of 324 | 322 | 324 |
| CIA | 107 of 188 | 188 | 188 |
| CPU | 83 of 114 | 114 | 114 |
| VICII | 21 of 37 | 34 | 37 |
| interrupts | 4 of 39 | 30 | 39 |
| **All but REU** | **527 of 702** | **688** | **702** |
| REU (from 2026-10-20) | 33 of 87 | 71 | 78 |
| GEO-RAM (from 2026-10-20) | 3 of 3 | 3 | 3 |
| **All** | | **762 of 792** | **783 of 792** |

The 9 left are `reutiming2`'s "-m2" tests (references from a second C64 with another PLA, so they can't pass on the
model the others pass on). Everything else passes.

**What raised it:**
- **2026-10-31, irqdma tests 6 and 7 and the NMI test (774 -> 783: all 39 interrupt tests).** Found with VICE 3.10's
  x64sc built from source in WSL (`~/vice-build`, reference only, never vendored) and instrumented: a per-cycle log
  (raster line and cycle, BA, sprite DMA, the IRQ's and NMI's clocks, each opcode fetch with A, X and Y, each steal),
  started when irqdma's own counters (`$F8` the sprite mask, `$F9` the timer) reach a given measurement, and a RAM
  dump at `-limitcycles`. Its record6 dump equals the real C64's byte for byte, so it stood in for the hardware; ours
  was set beside it measurement by measurement (record6: 104 sprite masks differing, then 82, 75, 36, 0). Five rules
  in the 6502's RDY model (`devices/cpu/m6502`), all for interrupts around a hold:
  - **A hold ends in the cycle RDY goes high**, whatever the other pins. The interrupt logic ran only in cycles with
    SYNC, IRQ, NMI, RDY or RES active, so the release waited for the next such cycle, which could be the IRQ's
    first, and the IRQ was then given the hold's extra cycle.
  - **The extra cycle an IRQ gets after a hold respects the I flag in that cycle**: a PLP whose pull ends the hold
    has set I by then, so the IRQ waits out the CLI after it and the next instruction.
  - **A CLI whose second cycle is held has cleared I for the hold**: an IRQ seen then is taken straight after the CLI
    (x64sc's steal rule for CLI).
  - **An SEI whose second cycle is held has set I for the hold**, and the pipeline stands still (as for a held opcode
    fetch): an IRQ seen before the hold is still taken after the SEI, one seen during it is not.
  - **An NMI whose edge comes in the cycle the hold ends gets no extra cycle**; one seen during the hold does.
  The earlier note on hit 148 was a misreading: x64sc's monitor stops before a lazily taken steal, so its line and
  cycle there weren't the fetch's. The values read matched all along.
- **2026-10-31 (762 -> 766):** the whole set rerun after f331e92. `spritevssprite` passes (the `$D01E` clear,
  half-way through the cycle after next); `REU/floatingbus/floating3b` passes; and `general/fuxxortest` (now
  its own folder, eight programs) passes in full. Then `vsp-tester` (PAL and NTSC, 766 -> 768): the idle fetch in
  the cycle after the `$D011` write that triggers a DMA delay (the CPU's write lands in Phi2, so that cycle's
  g-access is the last in idle state, the display state taken at its end) comes from `$38FF` on the 656x, `$3807`
  on the 856x.
- **2026-10-31, the REU's swaps (768 -> 774: reutiming2 e4, e5, e6, f3, f4, g3, g4 all match the real C64's
  recordings byte for byte).** Found by logging each swap read's raster line, cycle and BA beside the reference:
  - **A swap's last write follows its read in BA's first cycle at once** (the bus is still the CPU side's), rather
    than waiting for BA: the transfer, and so the CPU's loop, ended a cycle late (f3, f4).
  - **No swap read in the cycle before BA falls**, for a sprite whose DMA is already on (as tried before) and for a
    badline (cycle 11): g3's sprite 7 lines.
  - **A read made in BA's first cycle is made again if its write then waits long**: a real C64 keeps it through a
    badline's 43 cycles but reads again when the badline runs into sprite DMA (48 cycles or more; e4, e6). The
    threshold, 45, is fitted between the two.
- **The REU (2026-10-20, 33 -> 71 of 87).** Its timing was found by recording `reutiming2`'s transfers
  (`VITRINE_RECORD_REU`, the REU's first 64K saved beside the dump) and comparing them byte by byte with the
  references measured on a real C64 (`ref/*-ref.bin`). The C64-to-REU tests (e, e2, e3, f, f2, g, g2) now match
  exactly:
  - **The REU watches BA itself**, the VIC-II's BA of the cycle, not the CPU's RDY (a cycle behind it): it stops
    in the cycle BA falls and goes on in the cycle it rises.
  - **A DMA read while BA is low gets the RAM beneath `$D000`-`$DFFF`**: the PLA's I/O read term includes BA. The
    tests put a marker (`$42`) there, and it shows where the REU read in BA's first cycle.
  - **It reads in BA's first cycle straight after one of its writes** (a swap's read), as x64sc has it; for
    swaps, see 2026-10-31 below.
  - **On a sprite's first line BA falls late in cycle 55** (the Y compare turns the DMA on in that cycle): the REU
    still makes its access, and gets the RAM. The VIC-II reports it (`ba_fell_late()`).
  - **/DMA is held a cycle after each transfer** before the CPU runs: the f and g tests' loops take 504 cycles,
    not 503.
  - **The transfer starts in the cycle after its trigger**, and a CPU write meanwhile is lost (/DMA takes AEC
    too): `inc $ff00` triggers on its dummy write and its second write never reaches the RAM (`rmw-trigger`).
  - **The $FF00 trigger fires from the command register as it stands**: writing a command without execute
    disarms it.
- **2026-10-19 night (679 -> 688):**
  - **The light pen** (+3): CIA1's PB4 line (a key, joystick 1's fire, or the CIA driving it low) now reaches the
    VIC-II's LP pin, which was never driven: `lplatency`, `lp-trigger/test2`, `split-tests/lightpen`.
  - **The harness's models** (+3): VICE's `vicii-new` (the 8565) and `vicii-ntscold` (the 6567R56A) options were
    ignored, running those tests on the wrong VIC-II: `lp-trigger/test2new`, `phi1timing_ntscold`,
    `spritesteal_ntscold`.
  - **The TOD divider** (+1, `hzsync6`): a ring counter compared for equality as the line ticks (VICE's model), not a
    count against 5 or 6, so a switch to 50 Hz with the count at 5 waits for it to wrap.
  - **A taken branch held by RDY** (+2, irqdma tests 5 and 5b): a taken branch within its page doesn't poll for
    interrupts at its end, so an IRQ that comes while its dummy read is held by a badline waits out the next
    instruction. The hold's pipeline kept counting, as for other held reads; it now stands still, as for a held
    opcode fetch. Found by comparing the IRQ handler's start with x64sc's, hit by hit.
0. **CIA serial shift register with timer A at 0 or 1** (2026-10-19, 153 -> 187: all the `cia-sdr-icr` tests VICE
   passes): an underflow in the cycle after another can't toggle CNT (VICE's NOGGLE). Our port puts the CNT
   toggle a stage earlier in the pipeline than VICE does, but still checked VICE's stage for the earlier one, so
   underflows two cycles apart were dropped and those one cycle apart weren't: at timer A 0 the register never
   shifted out. Found by dumping the test's own result and reference tables.
1. **The SH* stores** (SHA, SHX, SHY, SHS: `devices/cpu/m6502`):
   - the base address's high byte plus one;
   - on a page cross, the address's high byte becomes the ANDed value;
   - the AND drops when a RDY stall held the dummy read before the write (VICE x64sc's rule).
2. **ANE's magic constant** per CPU: the 6510's `$EF` (`$EE` when a stall held the immediate's fetch).
3. **The CIA's serial shift register:** VICE's model (`ciacore.c`'s delay line, with the extra flags from
   VICE bug 1219) in place of VirtualC64's.
   - Its timer A hook sits a cycle later than VICE's, where our timer A's underflow is seen. That was found
     by searching the alignment against the `cia-sdr` tests.
4. **A RDY stall adds at most one cycle to an interrupt's delay** (VICE's rule), rather than the 6502 core
   counting every held cycle: +1 (`irqnoack/ackcia3`).
5. **RDY from the cycle before** (+19: every SH* variant, Acid800's `cpu_timing`, `spritesteal` PAL and NTSC,
   `bascan`, both sprite collision cycle tests). The 6502 holds a read by repeating it when RDY is seen at the
   start of the next cycle, so RDY must carry the BA of the cycle the read was in. It carried the BA of the cycle
   after, which held the read just before BA fell and let the read in BA's last low cycle through. Found by
   tracing `spritesteal` cycle by cycle: the read in cycle 54 was being repeated through sprite 0's steal.
6. **Interrupts around a RDY hold, as x64sc times them** (+8: irqdma tests 1-4 and their "b" variants). Found by
   running VICE 3.10's x64sc beside Vitrine on irqdma's test 1 and comparing the IRQ handler's start, raster line
   and cycle, for all 700 measurements (VICE's remote monitor; `[.c64-record]` was not needed):
   - an **opcode fetch** held by RDY decides its interrupt as at its first attempt: the IRQ pipeline stands still;
   - after any **other read** held, the pipeline has kept counting, and an IRQ that came in the hold's last cycle
     waits one cycle more (VICE's `maincpu_steal_cycles`: stolen cycles add at most one to an interrupt's delay).
   Vitrine now starts the handler in the same cycle as x64sc on every one of the 700.
7. **The interrupt lines reach the CPU a cycle late.** The VIC-II's and CIAs' timings (VirtualC64's) are
   for a CPU that polls the lines as they stood the cycle before; this 6502 polls them as they stand.

## Still failing (the nine REU "-m2" tests)

| Tests | Count | Notes |
|---|---|---|
| ~~REU/reutiming2 swaps (e4, e6, f3, f4, g3, g4)~~ | 6 | **Pass, 2026-10-31** (above) |
| REU/reutiming2 "-m2" (e, e3, e4, e5, e6, f3, f4, g3, g4) | 9 | References from a second real C64, a breadbin whose DMA reads in BA's first cycle return the I/O register, not the RAM beneath (another PLA). VICE runs them on the same model as the others, so both sets can't pass; those with no such read pass |
| ~~REU/floatingbus/floating3b~~ | 1 | **Passes, 2026-10-30:** it reads only 0s, as the real REU does, so its binary search runs the whole way, 1.73G cycles against the list's 1.5G; the harness gives it 2G |
| ~~interrupts/irqdma~~ | 9 | **Pass, 2026-10-31** (above): x64sc built and instrumented, five RDY-hold interrupt rules |
| ~~VICII/vsp-tester (PAL, NTSC)~~ | 2 | **Pass, 2026-10-31:** the special fetch belongs in the cycle after the write (the earlier try used the write's own cycle) |
| ~~VICII/spritevssprite~~ | 1 | **Passes, 2026-10-30** (below) |
| ~~general (fuxxor tests)~~ | 2 | **Pass, 2026-10-30:** the harness's doing (below) |

**spritevssprite, 2026-10-30.** Two identical sprites (a diagonal line) at the same place, moved a pixel a
frame; on each of 20 lines `$D01E` is read twice, four cycles apart, and the second read stored. The program
compares the screen with the real C64's table at `$0CC0`. Ours had the table's shape, but each line's band of
collisions started 4 pixels too far left: our read's clear (VirtualC64's, at the end of the next cycle) let
collisions from 4 pixels too early count. Clearing a cycle later went 4 pixels too far the other way. The read
now clears the register half-way through the cycle after next (`Vic2::ss_clear_`; state section `Vic2`
version 2): collisions from that cycle's first four pixels go with it, and all 20 lines match the table.
`$D01F` keeps the old timing (no test here measures it). The C64 and VIC-II unit tests pass; the full
`[.testprogs]` rerun was stopped by Claude Code when the machine ran low on memory (another program's build),
and is still to do. **Done 2026-10-31** (open question 4): 766 of 792, no regressions.

**emu-fuxxor, 2026-10-30.** Both failures were the harness's. `ef2-inst1` talks to the drive ("fails without
true drive emulation"), and the harness fitted none: VICE's testbench runs x64sc with its defaults, a true 1541
on drive 8 among them, so the `general/fuxxortest` programs now get a 1541. `test-fuxxored.prg` (the combined
test, a BASIC program encoded by emu-fuxxor v2) folds each check's result into the key that decodes the next
stage; its drive check sends to the device in `$BA` (FA, the last one used), which a program poked into memory
leaves at 0, so LISTEN found no device and the key came out wrong ("C64 PRIDE! DUDE, USE THE REAL THING.").
The harness now sets `$BA` to 8, as a LOAD from drive 8 (VICE's autostart) leaves it. All 8 pass.

The way on is to compare cycle-by-cycle dumps against the references. `[.c64-record]` runs one of VICE's
"record" programs and saves `$2000`-`$9FFF` like the real C64's dumps (`VITRINE_RECORD_PRG`,
`VITRINE_RECORD_OUT`, `VITRINE_RECORD_CYCLES`, `VITRINE_RECORD_MODEL`).
- **irqdma test 1, 2026-10-19:** 21,884 of 32,768 bytes matched the real C64's dump at first. After the RDY
  fix, 16,162 of its 16,384 measurements match (record for 600M cycles: 300M stops short of the last sprite masks).
  - Each measurement is a pair: A, CIA2's timer A read by the timer IRQ's handler (the interrupt's latency), and
    B, CIA2's timer B from the handler's restart to the main code's read.
  - The 222 that differ are almost all A -2 / B +2: our IRQ is taken two cycles early, at one or two timer
    values per sprite mask (timer indices 94 and 99-111 mostly).
  - In the case `test1.prg` stops at, the CIA's IRQ reaches the CPU at line 76 cycle 25 and is taken after the
    NOP fetched at cycle 26. Before it in that frame: sprite DMA at 74.55-75.09 and the badline at 75.12-76.09.
    The real C64 takes it one NOP later. **Explained 2026-10-31** (c4951ac): the RDY-hold interrupt rules found
    against an instrumented x64sc; irqdma passes (item 6 above).
- **Tools:** `vitrine-cli run --trace` now gives each instruction's VIC-II line and cycle (`Ln:076.25`). A
  Lua script can put a test in, run it until the bench register has a result, and keep a state from a few frames
  before.
