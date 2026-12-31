<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Multiface One, 128 and 3

Romantic Robot's Multiface (1986-1988) plugged into the expansion port and had one red button. Pressed at any
moment, it stops the running program and opens a menu along the bottom of the screen. From there you can save the
program as it stands to tape (or disk, or Microdrive), poke it ("tool"), print or copy the screen, and return to it.
- The Multiface One is for the 48K, and the 128 is for the 128 and +2.
- The Multiface 3 is for the +2A and +3. It also saves to the +3's disk.

Built 2026-11-02 (`src/cores/zxspectrum/hardware/multiface.*`), ported from Fuse's `peripherals/multiface.c`
(GPL-2.0-or-later; see THIRD-PARTY-NOTICES).

## Using it

- **Setting:** the sync setting "Multiface": None, Multiface One, Multiface 128 or Multiface 3.
  - The One and the 128 fit the 16K, 48K, 128 and +2; the 3 fits the +2A and +3.
  - On another model the setting is ignored.
  - It goes alongside a disk interface or the Interface 1. Its ROM, paged, is over theirs.
- **The One's switch:** the sync setting "Multiface One switch", on by default. Off makes the One invisible and leaves
  its red button ineffective.
- **Kempston joystick:** the One's port &1F also accepts Kempston joystick input from the core's existing P1
  controls. Its read and the paging decode are ANDed on the bus.
- **The control:** "Red Button" (group "Multiface").
- **Firmware:** `zx.mf1`, `zx.mf128` and `zx.mf3`, TOSEC's dumps (each named with its screen number, "ScNu").
  - The One: MU21 (two dumps), MU20 (two) and MU12.
  - The 128: 87.2 v36, 87.12 v35, 87.1 v34 and an 87.2 variant.
  - The 3: 3C v50.
  - Local only, like the other interface ROMs.

## The hardware, as built (Fuse's model)

- **Memory:** 8K of ROM over &0000-&1FFF and 8K of RAM over &2000-&3FFF while it is paged in. Writes to the ROM half
  are ignored. The RAM is cleared at power-on, not by a reset (Fuse).
- **The button** pulls the NMI. The NMI's opcode fetch from &0066 pages the Multiface in, so the ROM's own &0066 runs.
  - The button is then spent until an OUT to the Multiface's port arms it again (its ROM does this as it returns).
  - The NMI line is shared with a disk interface's snapshot button and with the Opus's or Didaktik's controller.
- **Ports** (Fuse's decoding: A1 and A4 high, A6 low; A5 low for the One, high for the 128 and 3):
  - The One: `IN &9F` (A7 high) pages it in, and `IN &1F` (A7 low) pages it out. That is the Kempston's port, so a
    joystick read pages it out too, as on the real interface.
  - The 128: `IN &BF` pages it in and reads the 128's screen bit (&7FFD bit 3) on bit 7. `IN &3F` pages it out.
  - The 3: `IN &3F` pages it in, and `IN &BF` pages it out. Its reads give back the low nibbles last written to
    &1FFD, &3FFD, &5FFD and &7FFD, which the +3 can't read, so the menu can save the paging.
  - An OUT to the port arms the button. On the 128 and 3, while paged in, its A7 decides whether software can find the
    Multiface again: A7 low hides it.
  - The One can be paged by software when its switch is on (as in Fuse). The 128 and 3 stay hidden until the button
    is first used.
  - Its reads are ANDed with the rest of the bus.
- **State:** its RAM, its paging and the button's flip-flops.

## Snapshots

- **SZX** carries the Multiface in its `MFCE` block, as Fuse writes it: the model (the One, or the 128, which on a +2A
  or +3 is the 3), paged in or not, hidden from software (lockout), the button spent, and its 8K of RAM (a 16K one's
  first 8K is read). A compressed block is read too; one marked switched off is taken as no Multiface.
- **Exported snapshots** (Save Snapshot, `--save-snapshot`, an RZX recording's segments) are SZX rather than .z80 when a
  Multiface is fitted, so the menu can be left with R after loading one.
- Loading a snapshot without an `MFCE` block resets the Multiface (paged out, the button armed). The 3's copy of the
  paging ports is taken from the snapshot's &7FFD and &1FFD.
- A .z80 can't hold it.

## Tests (`src/cores/zxspectrum/tests/multiface_tests.cpp`)

- **Each one** (the One on a 48K at its start-up screen, the 128 and the 3 at their menus): the red button brings up
  its menu (the One's "exit return save tool copy jump", "MULTIFACE 128 Version 87.2", "MULTIFACE 3 V3.C"). R returns
  the screen exactly as it was, and the button works a second time.
- **Determinism** with the Multiface One on a 48K.
- **Snapshots:** the menu opened on the One (48K) and the 3 (+3), exported as SZX, loaded into a fresh machine: R
  returns the program's screen. The `MFCE` block reads back as written.
- **The ports:** paging in and out, the RAM and ROM halves, hiding, and the button spent until an OUT.
- **The One's switch and Kempston port:** off leaves it invisible and disables the red button. On, port &1F
  exposes the existing Kempston joystick buttons and pages it out.

The ROMs are local, in `tests/data/local/firmware/zxspectrum/multiface`.
