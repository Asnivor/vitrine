<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# VIC-II

MOS's Video Interface Chip II: the C64's video, every revision.
- 6567R56A, 6567R8 and 8562 (NTSC);
- 6569R1, 6569R3 and 8565 (PAL).

**Ported from:** VirtualC64 by Dirk W. Hoffmann (github.com/dirkwhoffmann/virtualc64),
`VCCore/Components/VICII/` (`VICII.cpp`, `VICIICycles.cpp`, `VICIIDraw.cpp`, `VICIIMemory.cpp`,
`VICIISprites.cpp`, `VICIITable.cpp`) and `VCCore/Infrastructure/TimeDelayed.h`. Those files are
dual-licensed GPL-3.0-or-later or MPL-2.0; Vitrine takes them under the GPL. The colours
(`vic2_palette.*`) are VICE's measurements and decoding (`vicii-color.c`, `video-color.c`,
GPL-2.0-or-later).

## The model

- **Cycle-exact:** each `tick()` is one Phi2 cycle. In Phi1 the VIC fetches and draws 8 pixels; in Phi2
  it decides BA and makes the badline c-accesses. The machine runs it before the CPU each cycle.
- **The fetches:** refresh (cycles 11-15), the g-accesses (16-55), the c-accesses on a badline
  (15-54, with $FF and the CPU's data bus for the 3 cycles before AEC is the VIC's), idle reads ($3FFF,
  $39FF with ECM; in the cycle a DMA delay is triggered, $38FF on the 656x and $3807 on the 856x, as
  measured for VICE's `vsp-tester`), and each sprite's pointer and 3 data bytes.
  - **Sprite fetch timing:** built per revision from where sprite 0's pointer is fetched (cycle 58 PAL,
    59 NTSC) rather than written out per cycle. The 6567R56A's 64-cycle line comes out of the same rule.
- **BA and AEC:** BA goes low 3 cycles before the VIC takes Phi2 (`ba_low()` to the CPU's RDY;
  `owns_phi2()` when the CPU does no access).
- **Register timing:** a written register shows in the next cycle's pixels, in steps:
  - the colours after the first pixel;
  - $D016's mode after the fourth;
  - on the 656x, $D011's set bits after the fourth and its cleared ones after the sixth;
  - on the 856x, a grey dot where a colour is written.
- **Borders and display:** the border flip-flops (38/40 columns, 24/25 rows), badlines and the
  display/idle state, VC/VCBASE/RC/VMLI.
- **Sprites:**
  - DMA, MC/MCBASE (with the $D017 crunch), display;
  - X expansion, multicolour, priority;
  - the shift registers' freeze in DMA cycles.
- **Collisions** through a per-pixel depth buffer.
- **Interrupts:** the raster interrupt (cycle 1; cycle 2 for line 0), the light pen (once a frame, at
  the frame's start if held), collisions.
- **The bank** from CIA2's port A, through the C64C's integrated glue logic's intermediate bank when
  that is fitted.
- **Ultimax mode:** ROMH at $3000 of every bank.

## Output

Colour indices, a byte a pixel, the whole line (cycles x 8, blanking included), rows from the first line
of vertical blanking (PAL 300, NTSC 13). The monitor decides what to show. `vic2_palette` gives each
revision's signals:
- **luma:** Marko Mäkelä's voltage measurements, 5 levels on the first chips and 9 on the later;
- **chroma:** Tobias's measurements, the odd and even lines' angles apart, as a PAL delay line sees them.

It also has a clean decode to sRGB (PAL by YUV, NTSC by YIQ). No NTSC chip's chroma has been measured, so
the NTSC chips use their PAL contemporaries', as VICE does.

## Differences from VirtualC64

- **The machine owns no function table:** one cycle routine, driven by per-revision tables of sprite
  fetches and BA.
- **Frames run from raster 0 on NTSC too.** VirtualC64 starts an NTSC frame at raster 25. So the
  per-frame events (the refresh counter's reset, VCBASE, the light pen's frame start) and the DEN check
  of line $30 are at the real raster lines.
- **Every cycle and every line is drawn,** blanking included. VirtualC64 draws only the visible columns
  and skips the canvas in vertical blanking, where an opened border can show graphics and sprites.
- **The sprite and canvas fast paths are left out:** the exact path always runs.

## Tests

`tests/vic2_tests.cpp`:
- frame lengths per revision;
- a badline's BA and AEC cycles;
- the raster interrupt's cycle, and line 0's;
- a character drawn at the display window's corner;
- a sprite's DMA cycles and its position;
- the palette's luma order.

VICE's VIC-II testprogs come with the C64's accuracy phase (docs/c64.md §6).
