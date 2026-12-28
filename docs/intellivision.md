<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mattel Intellivision (`intellivision`)

Mattel's console of 1979, with a 16-bit processor and hand controllers that have twelve keys, three action buttons and a disc.

| Model | |
|---|---|
| `intv` | Intellivision. The Tandyvision One and the GTE/Sylvania are the same machine |
| `sears` | Sears Super Video Arcade: its own program, whose title screen doesn't name Mattel |
| `intv2` | Intellivision II: its program also looks at the cartridge, and refuses some of other makers |
| `ecs` | Intellivision with the Entertainment Computer System |

`intellivoice` adds the speech module to any of them. `ecs_socket` says what is in the computer's sockets: the keyboard, the Music Synthesizer
or two more hand controllers.

## Map

Addresses are of words. "System Bus" in the debugger has two bytes for each, the upper one first, so a byte's address there is twice the
word's.

| Address | What |
|---|---|
| 0000-003F | the STIC's registers; read again at 0040, written again at 4000, 8000 and C000 |
| 0080, 0081 | Intellivoice: a sound's number, and the speech buffer |
| 00F0-00FF | the computer's AY-3-8914; its ports have the sockets |
| 0100-01EF | RAM, 240 bytes |
| 01F0-01FF | AY-3-8914; 01FE is the right controller, 01FF the left |
| 0200-035F | RAM, 352 words, the first 240 of which are the screen's cards |
| 0400-04FF | the rest of the Intellivision II's program |
| 1000-1FFF | the console's program (EXEC), ten bits wide |
| 3000-37FF | graphics ROM |
| 3800-39FF | graphics RAM; read again up to 3FFF, written again at 7800, B800 and F800 |
| 2000, 7000, E000 | the computer's ROMs, 4K words each, on pages 1, 0 and 1 |
| 4000-47FF | the computer's RAM, 2K bytes |

A page is chosen for a segment s by writing sA5p to its last address. World Series Major League Baseball uses that too.

## A frame

The processor has 14,934 cycles of 1.117 us to a frame. Vitrine's frame begins with the interrupt, as the picture ends. The STIC lets the
processor reach its registers for 2,990 cycles and the graphics memories for 3,790, and then stops it 14 times to fetch cards from the RAM
(`src/devices/video/ay38900/README.md`). It stops only after an instruction that may be interrupted.

## Cartridges

A plain file (`.int`, `.bin`, `.itv`) holds the ROMs one after the other and doesn't say where they go. Vitrine

1. knows the published cartridges whose addresses are unusual, by their CRC-32;
2. reads a `.cfg` of the same name beside the file (`[mapping]` and `[memattr]`, with pages);
3. reads the Intellicart's `.rom`, which has the addresses in it, and checks its sums;
4. takes a set of files named by their addresses (`.50`, `.d0`) as one cartridge;
5. and puts everything else at 5000, D000 and F000, up to 16K words.

A program for the Entertainment Computer System asks for that model.

## Controls

The left controller has the keypad's digits, or the row above the letters; Enter is Enter and minus is Clear. Z, X and C are the action
buttons and the cursor keys the disc. The disc has sixteen directions, which a gamepad's stick gives too. On a gamepad the keys are around the
right stick: its four directions are 2, 4, 6 and 8, the shoulders 1, 3, 7 and 9, Y is 5, pressing the stick is 0, Back is Clear and Start is Enter.

With the computer's keyboard plugged in, a key of the PC works both, as the machine has both. The computer's menu listens to the hand
controller: press the disc on the title screen, then 1 to 3 and Enter.

## Firmware

`docs/firmware.md` has the list. The console's own two ROMs are required; the Intellivoice's and the computer's are asked for with them.

## Checked

- `[ay38900]`, `[ay3891x]`, `[sp0256]`, `[intellivision]`, and `tests/roms/intellivision`: our own EXEC, graphics ROM, computer ROMs and
  cartridge, which test the memories, the STIC's registers, a frame's length, two objects' interactions, the pages and every kind of control.

## Open

- PAL: the AY-3-8900 and the machines with it.
- A row of cards that the STIC misses because the processor kept the bus too long. On the hardware the last row is shown again.
- The Keyboard Component of 1981, and Quest, which was for it.
- In foreground/background mode an object's colour bit 3 counts for the graphics ROM's shapes too; BizHawk has it for the graphics RAM's only.
