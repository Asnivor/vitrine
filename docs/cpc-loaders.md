# CPC tape loaders: what loader acceleration covers

The CPC's loader acceleration (`src/cores/amstradcpc/loader_accel.*`) is generic. It doesn't recognise
loaders by their bytes. Instead it watches the loop round the tape's `IN`, sees it step the same way
twice, decodes it, and decides whether skipped passes could change whether the loop ends. This note
records how far that reaches across real tapes, and what was changed because of it.

## The survey

`CPC tape: survey of the loaders' edge loops` (`[.survey]` in
`src/cores/amstradcpc/tests/cpc_tape_tests.cpp`) loads every `.cdt` in `VITRINE_CDT_DIR` for
`VITRINE_SURVEY_FRAMES` frames (default 3000), with acceleration on. It reports each edge loop met:
- where it is, and 32 bytes before it and 16 after;
- the verdict: accelerated, or why not;
- the passes seen steady, the skips made and the passes skipped;
- the tapes it came from.

It names each loop's family with CPCEC's fast-loader patterns (`tests/cpcec_loaders.h`, GPL-3, used as test
data only); "unlisted" means CPCEC has no pattern for it. The tapes are local: a 354-tape sample of the TOSEC
CPC set, in `tests/data/local/amstradcpc/cdt_collection/sample` (never committed).

Run it with a copy of the test executable, so builds can go on meanwhile:

```powershell
$env:VITRINE_CDT_DIR = "tests/data/local/amstradcpc/cdt_collection/sample"; $env:VITRINE_SURVEY_FRAMES = "1500"
build/survey_bin/vitrine_tests.exe "[.survey]" > build/survey_sample.txt
```

## Results (2026-10-18, 354 tapes, 1,500 frames each)

107 distinct edge loops were met; 99 were accelerated at the first survey.

| Family (CPCEC's name) | Loops | Accelerated | Tapes |
|---|---|---|---|
| Amstrad CPC firmware | 2 | 2 | 354 |
| Speedlock v1-v3 | 16 | 16 | 40 |
| unlisted (custom) | 24 | 23 | 37 |
| Dinamic | 10 | 10 | 13 |
| Bleepload (single and double) | 9 | 9 | 11 |
| Alkatraz | 7 | 0 | 8 |
| Icon Design | 9 | 9 | 8 |
| Topo | 6 | 6 | 6 |
| Miniload-CPC, Codemasters (1/3, 2/3), Binary Design, Multiload v1, Opera v1/v2 | 16 | 16 | 22 |
| Hi-Tec, Unilode, Zydroload, Rainbow Arts, Mikro-Gen, and the Frank Bruno's Boxing, Supertrux and Lotus Esprit Turbo Challenge loaders | 8 | 8 | 8 |

**The eight loops not accelerated, and the fixes:**
- **Alkatraz (seven loops):** `INC B : RET Z : LD A,&F5 : IN A,(&FF) : RRA : RET Z : XOR C : AND &40 :
  JR Z,loop`. The second `RET Z` tests `INC B`'s zero again, because `RRA` changes only the carry. The
  analyser kept one state for all the flags, so after the rotate the zero looked as varying as A. **Fixed:**
  Z, S and P/V are now tracked apart from the carry, each instruction updating only the flags it sets:
  - rotates and SCF/CCF touch only the carry;
  - INC, DEC and BIT touch only the others;
  - AND, XOR and OR clear the carry.
- **Guillermo Tell (one loop, unlisted):** `IN A,(C) : RET M : INC L : JR loop`. An unconditional
  `JR` back wasn't decoded. **Fixed:** a backward `JR e` or `JP nn` is now the jump back. Its sign test
  reads the port, constant until the edge, and L just counts.

After the fixes, the re-survey of those tapes is recorded below.

## Not covered (by design)

- **Loops that compare a counter against a threshold** (`CP`, `SUB`, an `ADD` of another amount): a
  skipped pass could cross it. None of the 354 tapes needed one.
- **Loops with interrupts enabled, or that write memory or a port while waiting:** their passes aren't
  the same, so they run at full length.
- **Flash loading** (the tape's bytes put straight into memory) is a separate setting and is off by
  default.

## The folder check on Artura and Street Fighter (2026-10-19)

The accelerated and real-time loads differ by 2,097 bytes (Artura) and 297 (Street Fighter), over the check's 64. The ranges show loader state, not game data:
- **Artura:** `&24`-`&31` (the loader's variables), `&7B57`-`&7B6C` (its stack), and one band of screen rows (`&C340`-`&C43F`, then every `&800`): the counter the loader draws as it loads.
- **Street Fighter:** `&B187` and `&B192`, the stack at `&BFC2`-`&BFEF`, and screen memory at `&F052` onwards.

The game's code and data are the same, so both are accepted. The check's threshold doesn't allow for loaders that draw while loading.

## Known failure (found 2026-10-20)

The hidden `[.slow]` test "CPC tape: loader acceleration loads the same, sooner" fails: with acceleration on,
Stardust (`tests/data/local/amstradcpc/tape/Stardust__RERELEASE_KIXX.cdt`) doesn't reach its last block
within 60,000 frames (the deck never stops there). It fails the same way at `5f2ba3a` (checked in a separate
worktree), so it predates the 2026-10-19/20 changes; ctest doesn't run `[.slow]` tests, so it went unseen. To
look into: where the accelerated load stops, against the real-time one.
