<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC-88 timing accuracy: review findings

A review of the `pc88` core's timing (December 2026) against measurements made on a real PC-8801FH and against the
models in other emulators. The core boots and runs software, but its CPU speed and frame rate are wrong in ways that
change how fast every game runs. This page lists what is wrong, by how much, and where the reference figures come
from, so that the fixes can be checked against real hardware.

## References

- **Crazy Unit's PC-8801FH measurements** (`www7b.biglobe.ne.jp/~crazyunit/pc88.html`): vertical frequency, M1 waits,
  I/O waits and the effective CPU clock under text DMA, all measured on a real FH, plus the test programs used
  (`test-prog_20130728.zip`, `test-prog2_20131117.zip`: D88 disks, assembler sources, and the FH's full results for
  ROM, RAM, high-speed RAM and GVRAM access in every mode). Kept locally in `tests/data/local/pc88/ref/`.
- **"PC-8801 Programming - VRAM Information"** (`mydocuments.g2.xrea.com/html/p8/vraminfo.html`): V1/V2 text RAM,
  text DMA stopping the CPU in V1, port 40 bit 4 (V1S graphics high-speed mode), palette changes per line, and the
  p8suite tests. Kept locally as `tests/data/local/pc88/ref/mydocuments-vraminfo.txt`.
- **M88** (cisc; the M88M port, BSD-2-Clause for the port's own code): a measured wait table for 4/8 MHz, S/H modes,
  display on or off, retrace, and GVRAM access (`src/pc88/memory.cpp`), and CRTC-derived line timing
  (`src/pc88/crtc.cpp`). Read for the figures only, not ported.
- **QUASI88** (BSD-3-Clause): 3.9936 MHz, an approximate M1 and DMA wait model (`pc88main.c`), which its author
  calls rough.
- **MAME** `pc8801.cpp`: the clocks (31.9488 MHz / 8, 14.318 MHz and 21.0526 MHz pixel clocks); it lists wait states
  as a TODO, so it is not a reference for them.

## Status

Fixed in December 2026 (see [pc88.md](pc88.md), Timing): items 1 to 10, checked against the FH by `[pc88timing]`
(the test programs' counts in seven modes) and `[pc88frames]` (the four measured frame rates). Item 11 was already
right: the core's VRTC is the programmed retrace period once the frame follows the uPD3301. Two details came out
of the fit that the table below does not show: at 4 MHz the memory wait switch delays reads and fetches but not
writes, and in V1S without the high-speed bit a GVRAM access in the display period costs about 89 cycles (102 at
8 MHz), not M88's 42, once the retrace lines are allowed for.

Follow-up the same month: item 13 is fixed (the Z80 executes the byte on the bus in IM 0). The V1S GVRAM averages are
now per line rate (95 and 137 at 4 MHz, 113 and 172 at 8 MHz, for 15 and 24 kHz), fitted to t-gvram and t-gvram2
together, and the text RAM's waits follow XM8. The V1S access is scheduled within each line on the real machine
(t-gvram2 gives whole accesses a line: 1.00 at 24 kHz and 4 MHz, 2.12 at 15 kHz, 1.61 and 3.62 at 8 MHz); a
per-line window reproduces the 4 MHz counts but not the 8 MHz ones, so that mechanism is still open. XM8 and M88
use averages for it too.

## Findings

The table is the review as it was written, before the fixes; Status above says what has changed since. Figures for the core were measured on the mkII SR (V2, 4 MHz, 15 kHz, 25 rows) idling at BASIC over 600 frames.

| # | Area | The core at the review | Real hardware | Effect |
|---|---|---|---|---|
| 1 | CPU clock | 4.000000 MHz | 3.9936 MHz (31.9488 / 8); 7.9872 MHz in 8 MHz mode. The PC-8001 is 4.000 MHz. | Everything 0.16% fast on the PC-8801 models, OPN pitch included. Small, but free to fix. |
| 2 | Frame rate | Fixed 60 Hz, 260 lines | Set by the uPD3301's programming. Measured on the FH: 15 kHz 25 rows **62.422 Hz**, 20 rows 61.462 Hz; 24 kHz 25 rows **55.416 Hz**, 20 rows 56.424 Hz. M88 derives it from the CRTC (lines per row × (rows + retrace rows)). | Every game timed by VRTC runs about 4% slow at 15 kHz and 8% fast at 24 kHz. Music driven by VRTC is slow by the same amount. |
| 3 | Text DMA in V2 | The 8257 halts the Z80 for every row burst: **18% of all cycles** | In V2 the text sits in its own high-speed RAM and the DMA costs the CPU nothing: effective clock **3,993,600 Hz** with the display on. | V2 software (most games) runs too slowly. |
| 4 | Text DMA in N/V1 modes | 18% (the same burst) | Effective clock 2,870,004 Hz at 15 kHz/25 rows (**28% lost**), 3,108,547 Hz at 20 rows; 2,996,112 / 3,181,094 Hz at 24 kHz. | V1 and N-BASIC software runs too fast. |
| 5 | M1 wait | One wait on every M1 at 4 MHz, every mode: **8.6% of cycles** | With the "Memory wait" switch off: an M1 wait in N and V1S only, none in V1H and V2; none at 8 MHz. With it on: no M1 wait, but a wait on every memory access. High-speed RAM reads (F000–FFFF, the interrupt vectors at F300) get a wait in N and V1S. | V2 loses about 9% it should not, on top of item 3. |
| 6 | Memory wait switch | Not modelled; always off | DSW1 bit 6 on the mkII SR and later. On: ROM/RAM access counts drop from 3503H to 29EAH in the FH's tests (about 22% slower). | Missing setting. |
| 7 | V1S mode | Not selectable: the "V1 mode" setting sets DSW2 to F9, which is V1**H** (bit 6 set) | DSW2 bit 6 chooses V1S (0) or V1H/V2 (1). V1S is the mode older V1 software expects. | V1S-only software runs at the wrong speed. |
| 8 | GVRAM access waits | None | In V1S with port 40 bit 4 clear, GVRAM reads take about 2.8 times as long as main RAM (0F1DH against 29EAH in the FH's tests); with bit 4 set, about the same as RAM. In V2/V1H, M88 gives 2 waits a GVRAM access during display and 1 in retrace (4 MHz), 5/3 at 8 MHz. | Graphics-heavy software too fast, V1S above all. |
| 9 | Port 40 bit 4 | Ignored | Selects V1S graphics high-speed mode. The VRAM document's test (V1S, `LINE` box fill × 7) takes 34 s in standard mode and 17 s in high-speed mode on a real machine. | Not modelled; needed for item 8. |
| 10 | 8 MHz waits | None; DMA halts as at 4 MHz (MH effective 6.56 MHz) | Memory waits on every access at 8 MHz (the FH's RAM test: 54A8H at 8 MHz against 3503H at 4 MHz, a ratio of 1.59, not 2); no DMA penalty in V2. | MH, FA and MA speed wrong in both directions. |
| 11 | VRTC signal | Port 40 bit 5 is set for every non-active line (top and bottom borders) | VRTC is the vertical-retrace rows the CRTC was programmed with (M88: `vretrace` rows after the active rows). | Code that waits for VRTC to start or end sees the wrong period. |
| 12 | I/O waits | None | None on port 40 in any mode (measured). | Correct. |
| 13 | Shared Z80 IM 0 | The disk unit compensates for the Z80's IM 0 stub | — | See `docs/pc88.md`. |

The measured effective clock in the core: SR (V2) 2.94 MHz against 3.99 MHz on real hardware, about **26% slow**;
PC-8801 (V1) 2.94 MHz against about 2.87 MHz less its M1 waits; MH at 8 MHz 6.56 MHz.

## How to check a fix

The FH's results for the Crazy Unit tests are in `tests/data/local/pc88/ref/test-prog2_20131117/FH/`, one row per
mode (N/V1S/V1H/V2, 4/8 MHz, memory wait on/off, 15/24 kHz), as loop counts over 255 ticks of the 1/600 s timer.
Running `test-prog2-N88.d88` (with a Disk BASIC system disk in drive 1, `How many files` 1, `run "2:test"`) in each
mode and comparing its counts with the FH's gives a direct pass/fail for items 3 to 10. Its results file is written to
the disk, so a test can read it back from the written image.
