<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Game Boy's chip and cartridges

`GameBoyChip` is the DMG-CPU B of the Game Boy, the CPU MGB of the Pocket and the Light, or the CPU CGB E of the Color: an SM83 processor, timers, the
picture, the sound, the link and the buttons. It is stepped by the instruction; what the parts see of each other within one is to the half
period of the 4.19 MHz clock. `GameBoyCartridge` is what goes in the slot.

| File | What |
|---|---|
| `cpu.cpp` | the instructions, interrupts, HALT and STOP; when in its cycle a write reaches each register |
| `bus.cpp` | the map, the registers, the transfers to the objects' and the picture's memory |
| `oam_fault.cpp` | the first chips' fault that spoils the objects' memory |
| `timing.cpp` | the divider, the timer, the link, the buttons |
| `video.cpp` | the picture, dot by dot, with its two queues of pixels |
| `sound.cpp` | the four voices |
| `power.cpp` | power-on, how the boot ROM leaves things, the state |
| `mega_duck.h` | where the Mega Duck's chip has these registers, and their bits |
| `cartridge.cpp` | MBC1, 2, 3, 5, 7, MMM01, HuC1, HuC3, the camera, Wisdom Tree's board, the Mega Duck's |
| `sm83_disassembler.cpp` | for the debugger |

The Super Game Boy's two chips are models of this one. `set_partner()` gives them what is there in place of the panel and the buttons: it gets each line
and answers the lines of the buttons. `set_sound_steps()` hands the sound out as steps.

**Ported from** [SameBoy](https://github.com/LIJI32/SameBoy) (MIT, Lior Halphon): `Core/` and, for the Color's palettes, `BootROMs/cgb_boot.asm`. The Mega Duck's
registers are from MAME's `gb.cpp` (BSD-3-Clause, Wilbert Pol) and SameDuck (MIT, Lior Halphon).

**Different from SameBoy:** only these three revisions of the chip. The sound goes out as steps to the band-limited synthesizer. A cartridge's clock
runs by the machine's time and not the host's. The camera sees a drawn scene. Memories come up at random from a fixed seed.

**Left out:** the Super Game Boy and the Game Boy Advance; the boards MBC6, TPP1 and TAMA5; infrared; what is at the other end of the link
(`Link` is there for it).

**Tests:** `tests/game_boy_tests.cpp`.
