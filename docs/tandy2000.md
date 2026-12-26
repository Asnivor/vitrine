# Tandy 2000 (`tandy2000`)

## Status

**Runs MS-DOS and its programs** (2026-12-26, build of 5f8d3af, run with `vitrine-cli`).

- **MS-DOS 2.11.03** starts from `t2kdos.td0` ("Memory Size = 256K", the headings, the date after 21 seconds), takes every key
  typed at its prompt, and DIR lists both drives. **Lotus 1-2-3** starts from its own disk to the Access System's menu, in
  cyan with reversed letters and the clock counting. Pictures looked at.
- **Our test ROM** passes its four cases with pinned digests: memory of 128K, 256K and 896K, the pictures' interrupt, the
  processor's speed, the keyboard's bytes, and eight bars in the graphics board's planes.
- 7 times real time; 120 frames give 1.999 s of sound.
- 1-2-3 itself opens its worksheet from the menu and takes what is typed. WordStar's first disk is its installer; 1-2-3's
  graphs, Multiplan and pfs haven't been tried yet.
- **The ROM set's doubt is settled:** the two ROMs of the machine itself (`484a00.u48` and `474600.u47`, 4K each) are good dumps,
  and they are all the firmware the machine has. What MAME lists as undumped besides are six PALs, whose logic the board's
  description stands for, and the 8048 in the keyboard, which nobody has read out.

## The machine

The Tandy 2000 (November 1983) runs MS-DOS on an 80186 at 8 MHz, more than twice as fast as the IBM PC of its day, with
disks of 720K and a picture of 640 by 400. It is not a PC: its ports, its video and its disk format are its own, so only
well-behaved MS-DOS programs and those made for it run.

| Part | As emulated |
|---|---|
| Processor | Intel 80186 at 8 MHz (16 MHz crystal), with its own timers, DMA channels and interrupt controller |
| Interrupts | two 8259s, on the 80186's INT0 (serial 2, floppy 4, hard disk 6) and INT1 (keyboard 0, video 1, clock and mouse 2, printer 3, DMA error 6) |
| Memory | 128K to 896K in steps of 128K |
| Text | SMC CRT9007: 80 by 25 characters of 16 lines, a word each (code and attributes) in the main memory, where the high byte of the CRT9007's ports says. Shapes in 4K of RAM at F8000 (even bytes), which the ROM fills |
| Graphics | the graphics board: three planes of 32K at E0000, one at a time (port 1A0), 640 by 400 in eight of sixteen colours (ports 180-18F) |
| Sound | a loudspeaker on counter 0 of the 8253 (1 MHz) and a bit of port 0 |
| Keyboard | the Tandy 1000's 90 keys. Its bytes arrive on the 8255's port B with the second 8259's interrupt 0 |
| Disks | uPD765 at ports 30 and 32, its bytes moved by the 80186's DMA through port 80; two drives of 80 tracks, 9 sectors of 512 bytes, 720K |
| Clock, mouse | the board's 8042 at 2FC-2FF answers as MS-DOS expects, with a time of zeros; no mouse |

## What was decided, and what isn't known

- **The video isn't followed dot by dot.** MAME clocks the CRT9007, its two row buffers and the CRT9021; here a picture is drawn
  all at once as its last line ends, from the memory as it is then. The CRT9007's sequential and row-table addressing, its wide
  and tall rows, the cursor, and the CRT9021's reverse, blank, blink and intensity are there. Underline and the two block
  graphics modes of the CRT9021 are not, nor smooth scrolling.
- **The frame** is 848 dots by 440 lines at 22.4 MHz, 60.03 pictures a second, whatever the registers say.
- **The keyboard** sends the codes of MAME's stand-in, which are the Tandy 1000's: a byte when a key goes down and the same
  with bit 7 when it comes up, and a held key repeats after half a second.
- **The motors** run for three seconds after the last byte to the floppy controller. The real machine starts them with the
  head-load line and a one-shot of about that length.
- **The text and the graphics board's picture don't mix:** the board's picture replaces the text while port 1A0's bit 5 is set,
  as in MAME.
- **No printer, serial device or hard disk** yet. The 8251 is there with nothing on its line; the printer port says busy.

## Firmware

| Id | File | SHA-1 | |
|---|---|---|---|
| `tandy2000.u48` | `484a00.u48` | `4b1f404a4337c67065dd272d62ff88dcdee5e34b` | required: the even bytes |
| `tandy2000.u47` | `474600.u47` | `a775cbfa110b7a88f32834aaa2a9b868cbeed25b` | required: the odd bytes |

## Settings

Sync: `memory` (128 to 896, default 256). Cosmetic: `volume`.

## Media

Two drives (`drive_a`, `drive_b`) that take what a PC's drive does: plain images of 720K, TD0, IMD, HxC's MFM, HFE, SCP and the
rest. A disk with MS-DOS starts by itself and asks for the date and the time.

MAME's software list has seven titles (local: `tests/data/local/x86b/tandy2000/disks`): MS-DOS 2.11, Lotus 1-2-3, Multiplan,
pfs:File and pfs:Report, WordStar and a diagnostic disk. More is on GitHub (Tandy2K/Tandy2000).

## Tests

`src/cores/tandy2000/tests/tandy2000_tests.cpp` (local firmware and disks): the ROM's picture, MS-DOS to its prompt and DIR,
the keys at the prompt, 896K found by CHKDSK, a second drive, a replay from a savestate, the controls.
`tests/roms/tandy2000`: our own ROM, with 256K, 896K and 128K.

## Open items

- The hard disk model (WD1010 on its own board, MAME `tandy2k_hdc.cpp`), the printer, the mouse and a real clock.
- The CRT9021's underline and graphics modes; mixing text over the graphics board's picture.
- A bezel of Tandy's own monitors (the VM-1 and the CM-1): IBM's colour display stands in.

## References

- MAME `src/mame/trs/tandy2k.cpp` and `src/devices/video/crt9007.cpp` (BSD-3-Clause, Curt Coder): ported, see
  `THIRD-PARTY-NOTICES.md`.
- SMC's data sheets of the CRT9007 and the CRT9021, as far as MAME's sources quote them.
