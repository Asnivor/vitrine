<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The MGT DISCiPLE

Research for the question "should the DISCiPLE be built alongside the +D?" (2026-10-15). The answer
is yes, as a second front-end on the same parts (see "With the +D" below). Read with
[plusd.md](plusd.md), which covers the +D, the MGT disk format, G+DOS and the ROM licence.

**Status, 2026-10-17:** built with the +D on the shared WD1772 ([plusd.md](plusd.md#status-2026-10-17)).
GDOS 3d loads from its system tape (a local test).

## What it was

- **Miles Gordon Technology's first product** (Alan Miles and Bruce Gordon). Rockfort Products
  marketed it from 1986/87, at about £85-£90. A wedge that sits under the Spectrum, like Interface 1,
  with a through-port at the back.
- **Two drives.** Any Shugart drive, 5.25" or 3.5", 40 or 80 tracks, single or double sided, single
  or double density: up to 1.56 MB on two DS/DD drives. A 48K program loads in about 3.5 s, a 128K
  one in under 10 s.
- **More than a disk interface:**
  - a Centronics printer port;
  - two Atari joystick ports (one is Kempston and Sinclair 2, the other Sinclair 1);
  - two Interface 1-compatible network sockets (up to 64 Spectrums, the DISCiPLE as file server);
  - a snapshot ("magic") button;
  - an inhibit button.
- **Software.** Its DOS is GDOS. The system file comes off the DISCiPLE System Tape onto a system
  disk ("Miles Gordon Technology DOS 3b" / "GDOS 3,0:1"); 3d is the last version. The +D's G+DOS
  and the SAM's SAM DOS are backwards-compatible with it. SD Software's UNI-DOS replaced it for some
  users, with the +D's memory layout.
- **Why it gave way to the +D:** price, and a case that ran hot. The +D (1987/88) dropped the
  joysticks, network and through-port.

## Which machines

The manual covers the 48K, the Spectrum +, the 128K and the grey +2 ("If you are using a Spectrum
128K or Plus 2, go into the Edit mode... select Screen"). It predates the +2A and +3, and nothing
found says it works on them. As with the +D, Amstrad's changes to the expansion bus would stop it,
and no DISCiPLE equivalent of Datel's Fixer board has turned up. Plan: 48K, 128K and +2 only.

## How it works

From the PAL equations ("The MGT Disciple and Plus D PALS, finally unveiled" V2.2, 2024), Ramsoft's
technical guide and the manual. The PAL document corrects Ramsoft on one point: the interface pages
in at &0001, not &0000.

**Memory.** 8K ROM and 8K RAM overlay the Spectrum ROM's first 16K while paged in. A boot flip-flop
(port &7B) chooses the order:

| Flip-flop | &0000-&1FFF | &2000-&3FFF | When |
|---|---|---|---|
| reset (`IN` &7B, or a reset) | ROM | RAM | at power-on and after a reset: the ROM boots |
| set (`OUT` &7B) | RAM | ROM | once GDOS is loaded: the system runs from RAM at &0000 |

The 8K ROM holds the boot code. GDOS checks a RAM byte at offset &1DE4 from its keyboard-scan entry
at &028E, and copies 2335 bytes of ROM into RAM when the system file needs reloading (after two
resets with no DOS command between them). UNI-DOS ignores the flip-flop and keeps the +D layout,
ROM at &0000. Writes to the ROM go nowhere.

**Paging in:** an opcode fetch (M1) at &0001, &0008, &0066 (the NMI) or &028E (the 48K ROM's
KEY-SCAN, so every IM 1 interrupt), or an `IN` from port &BB. The &0001 fetch doesn't page in during
a reset cycle (a race on the RESET line, checked on a real DISCiPLE and +2).

**Paging out:** an `OUT` to &BB, a reset, or the interface being inhibited. Memory writes to the
trigger addresses don't page.

**Inhibit:** the inhibit button, or control bit 4 (which only works with the button pressed, per the
circuit). Inhibited, the interface neither pages nor answers its ports.

**Ports** (A0-A7 decoded; A8-A15 ignored):

| Port | In | Out |
|---|---|---|
| &1B | FDC status | FDC command |
| &5B | FDC track | FDC track |
| &9B | FDC sector | FDC sector |
| &DB | FDC data | FDC data |
| &1F | joystick 1 (Kempston: b0 right, b1 left, b2 down, b3 up, b4 fire), b6 printer busy, b7 network | control latch (below) |
| &FE | joystick 2 as Sinclair 1 (keys 1-5); joystick 1 is also Sinclair 2 (keys 6-0) | (the ULA's) |
| &3B | - | network wait: halts the Z80 (WAIT) until the net line is 0 |
| &7B | reset the boot flip-flop | set the boot flip-flop |
| &BB | page in | page out |
| &FB | - | printer data |

**Control latch, `OUT` &1F:**

| Bit | Meaning |
|---|---|
| 0 | drive select (1 = drive 1, 0 = drive 2) |
| 1 | side select |
| 2 | single/double density |
| 3 | ROM bank (a 16K ROM's upper half; every known dump is 8K) |
| 4 | inhibit (with the button pressed) |
| 5 | through to edge connector A30 |
| 6 | printer strobe |
| 7 | network output |

**The FDC is a WD1772.** The PAL document names IC4 a WD1772, and Ramsoft's guide a VL1772 (VLSI's
second source), the same chip as the +D's. Fuse models it as a WD1770, whose step rates (6, 12, 20,
30 ms) differ from the 1772's (6, 12, 2, 3 ms), so Fuse's step timing is not the hardware's.

**The snapshot button:** an NMI, paging in at &0066. With CAPS SHIFT held (as the NMI comes: the routine reads the
keys at once and leaves if CAPS SHIFT isn't down):
- 1 and 2 dump the screen to the printer (normal and large);
- 3 saves the screen;
- 4 saves a 48K snapshot ("Snap A"...);
- 5 saves a 128K snapshot, asking whether the screen changed, because the interface can't read port
  &7FFD's screen bit.

The routine puts six bytes on the program's stack (PC, AF, R+F).

**The network:** Interface 1's protocol (87.5 kbit/s, frames of up to 256 bytes). It's of no use
with a single emulated Spectrum. Port &3B's wait is the only part a lone machine would see.

## With the +D

**Shared:**
- The **WD1772** controller.
- The **MGT disk format**: 80 tracks x 2 sides x 10 sectors x 512 bytes, the 80-entry directory on
  tracks 0-3. A DISCiPLE disk and a +D disk are the same.
- The `.mgt`/`.img` images.
- The **snapshot file types**, and the system-file loading scheme.
- The printer, which is never busy in an emulator.
- The **ROM licence**: Datel's August 2000 permission names the DISCiPLE and +D ROMs alike (see
  plusd.md).

**Different:**

| | DISCiPLE | +D |
|---|---|---|
| Ports | &1B/&5B/&9B/&DB, &1F, &7B, &BB, &FB, &FE, &3B | &E3/&EB/&F3/&FB, &EF, &E7, &F7 |
| Paging in | M1 at &0001, &0008, &0066, &028E; `IN` &BB | reads at &0008, &003A, &0066; `IN` &E7 |
| Memory | ROM/RAM order set by the boot flip-flop | ROM at &0000, RAM at &2000 |
| Extras | two joysticks, network, inhibit, through-port | none |
| Machines | 48K, +, 128K, +2 | the same, plus +2A/+3 with Datel's Fixer |
| System | GDOS (System Tape, "SYS 3b"/"3d") | G+DOS (+D System Tape) |
| Drives | any Shugart; 40 or 80 tracks, SD or DD | the same, usually 3.5" DS/DD |

## Recommendation

Build both on one implementation:
- the WD1772 under `devices/storage/floppy/controllers/` (its own implementation from the datasheet,
  as planned for the +D);
- the MGT images in `formats/`;
- two interfaces under `devices/storage/floppy/interfaces/`, `plusd/` and `disciple/`, each only
  its paging, ports and memory map over the shared controller, drives, RAM/ROM overlay and printer.

The core's sync setting becomes "Disk interface: None / +D / DISCiPLE" on the 48K, 128K and +2, with
the +D also offered on the +2A/+3. The DISCiPLE's joysticks fit the existing joystick model (its
ports are Kempston and Sinclair 1/2), and the network is left out. Do the +D first: its paging is
simpler, and most software targets it. The DISCiPLE then adds the boot flip-flop, &028E paging, the
M1 condition and inhibit.

## Firmware and media

- **ROM:** GDOS's 8K ROM (Fuse ships `disciple.rom`), under the same Datel permission as the +D's.
  Per the firmware rule, it is kept locally (`tests/data/local/firmware/zxspectrum/`) until the user
  decides to ship it.
- **System tape:** archive.org "MGTDISCiPLE" (DISCiPLE ZX Spectrum complete collection) has
  `GDOS 3d.tzx`, the config disk and a games disk (as Fuse DSK and SAM MSA), with the manual and the
  technical guide. TOSEC's MGT disks run on either interface once a system is loaded. Local and
  gitignored, never committed.
- **Tests,** as for the +D: boot the system tape, make a system disk, RUN, SAVE, LOAD and the snapshot
  button. Then reset twice and check the system reloads (the flip-flop), and check the inhibit
  button and the joysticks.
  - **2026-10-30:** the +D's are done (its slow test: system disk, RUN, SAVE, LOAD, a 48K snapshot). GDOS 3d's
    utility (`disciple_system_tape_v3d.tzx`) asks more: several introduction pages, the drives, the printer port and
    some fifteen printer questions, each screen drawn slowly enough that a Return can land mid-redraw; 45 Returns
    reach only its third printer question. A test for it wants to wait for each question (the screen, or the
    keyboard poll) rather than count Returns.
  - **2026-10-30, done that way:** "DISCiPLE: a system disk made from the system tape boots with RUN, then SAVE and
    LOAD" (`[.slow]`, 90 s in release) waits for the screen's memory to stand still before each answer (the
    options flash, but that is an attribute bit), takes a Return that changes nothing as the y/n "are you sure?"
    (answered Y), and the head moving across the disk as the format. RUN then boots it ("O.K. GDOS", ERR_NR &14),
    and SAVE and LOAD give the bytes back. GDOS misses keys held for less than about 8 frames ("4096" typed
    quickly became "496").
  - **The snapshot button, traced (2026-10-30):** GDOS 3d's routine (in its ROM, paged in at &0066) reads the keys
    as the NMI comes: without CAPS SHIFT it restores the registers and leaves; with it, it reads 1-5, and a few
    microseconds later reads CAPS SHIFT again and, still down, flips its drive flag (&1ACE, the channel's IX+&0B).
    So a 48K snapshot (CAPS SHIFT and 4 held through the press) goes to the drive other than the last one used:
    here drive 2, empty in the test, where after a Force Interrupt GDOS waits for an index pulse for ever (the
    latch: bit 0 = 0, drive 2, where formatting drive 1 wrote 1). A real DISCiPLE with drive 2 empty would wait the
    same: GDOS behaving as written, not a fault here. Found on the way: the Spectrum's disassembler (and so the
    trace) read the Spectrum's ROM under a paged-in +D or DISCiPLE; it now reads what the CPU does.
  - **Drive 2 (2026-10-30):** the +D and the DISCiPLE now have a "Disk (D2)" media slot, after the other slots
    (their numbers unchanged), its queue in the state (section `media` version 3). The test goes on: a copy of the
    new system disk in drive 2, BORDER 2, CAPS SHIFT and 4 held through the button: the snapshot lands on drive 2;
    that disk in drive 1, reset, RUN and `LOAD p<n>` bring the machine back, its border with it. The disk panel shows
    either drive (a button each).

## Sources

- "The MGT Disciple and Plus D PALS, finally unveiled" V2.2 (2024), in the technical documentation
  of Spectrum Computing entry 1000117
- Ramsoft, "DISCiPLE / +D Technical Guide", revision 8c (2004), k1.spdns.de (DiSCiPLE & Plus D folder)
- MGT/Rockfort, DISCiPLE user manual (text version, Spectrum Computing hardware-info)
- Spectrum Computing entry 1000117 (DISCiPLE Interface); Wikipedia, "DISCiPLE"
- archive.org, "MGTDISCiPLE"
- Fuse: `peripherals/disk/disciple.c`, `z80_ops.c` (paging), `wd_fdc.c`

## The inhibit button (2026-12-11)

The control **Inhibit Button** (Disk Interface group) appears on a machine with a DISCiPLE fitted. Held, the interface neither pages in nor answers its ports while control-latch bit 4 is set, as the PAL equations have it and MAME models it (Fuse latches bit 4 but never acts on it). It is an ordinary control, so movies and states record it (open question 6). Tests: "DISCiPLE: the inhibit button..." in `src/cores/zxspectrum/tests/mgt_interface_tests.cpp`.
