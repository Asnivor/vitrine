<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari ST

**Status, 23 December 2026.** The `atarist` core boots seven models to GEM.
The 520 STFM is the default. Both STFM memory sizes, the Mega ST, both STEs and the Mega STE
have local TOS boot and replay tests. A controller-driven mouse double-click opens
drive A. Compatibility with protected discs and overscan demos is incomplete.
See the [progress log](atarist-progress.md) for the individual checks.

| Model | RAM | System ROM | Hardware |
|---|---|---|---|
| `520stfm` | 512 KB | 1.04, 1.02 or 1.00 | STFM |
| `1040stfm` | 1 MB | same | STFM |
| `megast` | 1, 2 or 4 MB | same | blitter and RP5C15 |
| `stacy` | 1 MB as sold (2 and 4 MB too) | same | a portable: RP5C15, its own 640 by 400 panel, no blitter |
| `520ste` | 512 KB | 1.62 or 1.06 | blitter, scrolling, extended palette, DMA sound |
| `1040ste` | 1 MB | same | same |
| `megaste` | 2 MB | 2.06 or 2.05 | the STE's without its joystick ports, RP5C15, 8 or 16 MHz with a 16K cache, Z8530, 1.44 MB floppies |

A host folder as a drive is omitted. The TT030 and the
Falcon030 are [cores](atari030.md) [of their own](falcon030.md). The ST Book is outside the scope: the TOS 2.06 of its own wasn't found.

### The STacy

- Its parts, by Atari's parts list and schematic (C103419): a 68HC000, the ST's GLUE, MMU, DMA and Shifter, an RP5C15, a
  32.04245 MHz crystal (so `ntsc` as standard) and no blitter. How the empty parts of its address space answer is taken
  from the Mega ST; nobody has measured a STacy's.
- **The panel** is a blue liquid crystal, 640 by 400, driven by a chip named Shadow that copies what the Shifter is given
  into 32 KB of its own. Set `monitor` to an SM124 or SC1224 for one plugged in instead; Shadow's picture of the colour
  modes isn't made.
- **FF827E** is Shadow's register, four bits on the bus's low lines: bit 2 turns the display off, bit 3 its lamp. A byte
  written to the even address reaches it, since the 68000 puts a byte on both halves of the bus. Atari's *Mouse
  Accelerator III* 3.3 shows both, and that the register reads back, by which it knows a STacy. (Its code was read; run here on its
  standard settings it had not blanked the panel after six minutes, and its settings were not tried.) Published lists that give
  bits 0 and 1, or 9 and 10, are mistaken. Bits 0 and 1 (the chip and its clock, in the ST Book's specification) blank
  the panel too.
- **The trackball** is the mouse on port 0. The panel's colours are from a photograph; its slow response isn't modelled.
- Its internal disk is on the ACSI port, as slots 2 and 3 are.

## Running the machine

Select the model and monitor before boot. The SC1224 displays low and medium
resolution. The SM124 selects 640 by 400 through GPIP7. The standard selects
the motherboard clock. TOS or a program can change the sync register at runtime.
Use `rom` on STFM, Mega ST and STacy, `ste_rom` on STE, `megaste_rom` on Mega STE and `language` for the region.
Choose a combination present in the firmware table. Mega RAM is set with `ram`.

Port 0 takes the relative mouse or a second joystick. Port 1 takes the first
joystick. The keyboard runs the original 4 KB HD6301V1 ROM if it's there. Help and Undo
are mapped to Page Up and Page Down. Use the on-screen keyboard for function
keys reserved by the host. STE enhanced ports offer directions, three fire
buttons, Option and Pause, and the Jaguar pad's keypad (nothing is bound to its keys as standard).

Media slot 4 is the **cartridge** port (`.rom`, `.bin` or `.stc`, up to 128 KB): reset the machine after putting one
in, as it had to be switched off for that. Slots 2 and 3 are the hard disks.

Use media slot 0 for A and 1 for B. Both are 3.5-inch drives. A also takes a program alone (`.prg`, `.tos`), on a
disc made for it with the program in its AUTO folder. ST and MSA can
be saved back as sectors. The MSA writer emits uncompressed tracks. DIM,
STX, IPF, SCP and HFE are read-only. Pasti v3 uses the recorded sector positions,
track lengths, CRC status and individual fuzzy bits. The WD1772 follows recorded
sector durations and revision 2 timing blocks of 16 bytes. Revision 0 variable
rates need more work.

### Hard disks and EmuTOS

The hard disk port (ACSI) takes two disks, in media slots 2 and 3, as raw images (`.hd`, `.ahd`, `.img`). `acsi.cpp` is the
port: the command's bytes, each answered on GPIP5, the DMA in bursts of sixteen bytes, the status byte, and ICD's prefix for
long commands. Behind it are the shared SCSI disk and hard disk image. A command takes 8 ms to its first block and the data
comes at 1 MB a second, faster than a Megafile's disk.

TOS has no hard disk driver of its own: it loads one from the disk. So:

- an image with a driver on it (AHDI, HDDRIVER, ICD's) starts as it would on the machine;
- **EmuTOS** (the TOS setting, "EmuTOS 1.4 (free)", shipped in `firmware/atarist/`) has a driver built in and reads any image
  with Atari's or a PC's partitions;
- Atari's TOS with an image that has no driver sees no drive C. Vitrine has none to offer.

On 23 December 2026 EmuTOS showed drive C on the 1040 STFM and the 1040 STE, and Llamatron and Stunt Car Racer, copied from
their floppies into drive C's AUTO folder with `vitrine-cli media`, started from it.

The media tool makes such disks ("Atari ST hard disk", 5 to 1024 MB) and puts files on them.

**Memory** is as the model was sold, or an upgrade to 1, 2 or 4 MB.

## Hardware and timing

| Address | Device |
|---|---|
| $000000–$3fffff | MMU bank selection and RAM. The reset vectors come from TOS. |
| $e00000–$e3ffff | 256 KB STE TOS |
| $fa0000–$fbffff | The cartridge port; reads high with nothing in it |
| $fc0000–$feffff | 192 KB ST and Mega ST TOS |
| $ff8001 | RAM configuration |
| $ff8200–$ff827f | Video base, counter, sync, palette, resolution and STE scroll |
| $ff8604–$ff860f | DMA and WD1772 |
| $ff8800 | YM2149, including drive and side select on port A |
| $ff8900–$ff8925 | STE sample DMA and Microwire |
| $ff8a00–$ff8a3f | Mega ST and STE blitter |
| $ff9200–$ff9203 | STE enhanced ports |
| $fffa00–$fffa2f | MC68901 on the low byte lane |
| $fffc00–$fffc06 | Keyboard and MIDI MC6850 ACIAs |
| $fffc20–$fffc3f | Mega ST clock, starting at 1989-04-06 for deterministic replay |

Moira is built privately with precise timing and address and bus errors. Bus
transfers align to four CPU cycles. GLUE counts 512 clocks by 313 lines for PAL,
508 by 263 for NTSC and 224 by 501 for monochrome. The display comparators
use the STF WS1 positions from Hatari video.c. Palette writes can change colour
during a group of plane words, and the Shifter looks a pixel's colour up 19
cycles after the address counter says it was fetched, which is what Spectrum 512
pictures need. The MMU's address counter takes the screen's base as the vertical
sync starts (line 310 at 50 Hz, 260 at 60 Hz) and again at its end, and programs
that open the top border wait for that. Timer B sees display enable transitions. The
monitor timebase checks the signal and the virtual picture stays 4:3.

The MFP prescalers use a fractional 2.4576 MHz clock. Timer D clocks the
USART transmitter and receiver. Loopback is available internally and the
external receive line idles high. Timer A receives STE
sound frame edges. Hatari's measured wiring takes precedence over MAME for
the enhanced pad selects and looping XSINT. The STE sample rates range from
6258 to 50066 Hz. Microwire shifts every eight CPU clocks. The LMC1992 uses
2 dB steps and approximate filters. The YM2149 uses Vitrine's existing DAC.
The DMA chip currently moves a byte on each WD1772 request. FIFO bus timing,
the PSG output circuit, USART break detection, MIDI output, the
blitter's exact bus handover and full border tricks remain open.

GLUE, MMU, Shifter, the two DMA paths and blitter stay in the core because their
timing depends on the ST bus. The MFP and LMC1992 are separate reusable devices.
The debugger offers RAM, ROM, System Bus, CPU registers, Moira disassembly,
instruction and RAM hooks and a trace.

## Firmware

These are the local MAME single-image sets, verified with `sha1sum` and MAME's
ROM declarations. US English is the default. The host resolves the files by
hash. No firmware is embedded.

| File | Region | SHA-1 |
|---|---|---|
| tos100.bin | us | `7bcc2311d122f451bd03c9763ade5a119b2f90da` |
| tos100de.bin | de | `663d9c87cfb44ae8ada855fe9ed3cccafaa7a4ce` |
| tos100fr.bin | fr | `ecb00a2e351a6205089a281b4ce6e08959953704` |
| tos100uk.bin | uk | `9a6e4c88533a9eaa4d55cdc040e47443e0226eb2` |
| tos102.bin | us | `735793fdba07fe8d5295caa03484f6ef3de931f5` |
| tos102de.bin | de | `cad5d2902e875d8bf0a14dc5b5b8080b30254148` |
| tos102fr.bin | fr | `f5a79aac0a4e812ca77b6ac51d58d98726f331fe` |
| tos102se.bin | se | `433de547e09576743ae9ffc43d43f2279782e127` |
| tos102sg.bin | sg | `45acb2fc4b1b13bd806c751aebd66c8304fc79bc` |
| tos102uk.bin | uk | `87900a40a890fdf03bd08be6c60cc645855cbce5` |
| tos104.bin | us | `2487f330b0895e5d88d580d4ecb24061125e88ad` |
| tos104de.bin | de | `5313733f91b083c6265d93674cb9d0b7efd02da8` |
| tos104es.bin | es | `df63f8ac09125d0877b55d5ba1282779b7f99c16` |
| tos104fr.bin | fr | `20dba880344b810cf63cec5066797c5a971db870` |
| tos104nl.bin | nl | `6de7c96b2d2e5c68778f4bce3eaf85a4e121f166` |
| tos104se.bin | se | `b7ad34d5cdfbe86ea74ae79eca11dce421a7bbfd` |
| tos104sg.bin | sg | `aa40bf7203f02b2251b9e4850a1a73ff1c7da106` |
| tos104uk.bin | uk | `9526ef63b9cb1d2a7109e278547ae78a5c1db6c6` |
| tos106.bin | us | `6a850810a92fdb1e64d005a06ea4079f51c97145` |
| tos106de.bin | de | `3b8cf5ffa41b252eb67f8824f94608fa4005d6dd` |
| tos106es.bin | es | `3a18f342c8288c0bc1879b7a209c73d5d57f7e81` |
| tos106fr.bin | fr | `7d7e3cef435caa2fd7733a3fbc6930cb9ea7bcbc` |
| tos106it.bin | it | `28dc74e5e0fa56b685bbe15f9837f52684fee9fd` |
| tos106uk.bin | uk | `06f9ea322e74b682df0396acfaee8cb4d9c90cad` |
| tos162.bin | us | `42b875f542e5b728905d819c83c31a095a6a1904` |
| tos162de.bin | de | `10d9f61705048ee3dcbec67df741bed49b922149` |
| tos162fr.bin | fr | `041e134da613f718fca8bd47cd7733076e8d7588` |
| tos162se.bin | se | `6e5454e861dbf4c46ce5020fc566c31202087b88` |
| tos162uk.bin | uk | `70db24a7c252392755849f78940a41bfaebace71` |
| keyboard.u1 | all | `1102f20d38f333234041c13687d82528b7cde2e1` |

## Checks and known failures

- The local `[atarist]` suite checks reset, RAM detection, desktop pixels,
  controller input, replay, sector images, HD6301 operations, blitter transfers,
  sample DMA and the LMC1992. The MFP has its own `[mc68901]` tests.
- The five local `[atarist-hardware]` tests boot programs from Hatari's
  test directory. On the 1040 STFM, all 16 cyccheck timings and both
  buserr address lists match the supplied reports. The Mega ST matches
  the blitemu report including single-word transfers. At frame 300,
  flixfull draws aligned bars across all four borders. The test checks
  the 32-pixel repeat and every row in the visible 768×480 crop. It
  does not compare the entire uncropped reference image.
- Loading a PRG creates a read-only FAT12 disc with AUTO/START.PRG.
  The hardware tests use writable ST copies to collect their reports.
- A 1040 STFM with `#E 18 12` in DESKTOP.INF reached the medium-resolution
  GEM desktop by frame 500 with $ff8260 set to 1.
- TOS 1.04 with both drives empty showed the desktop by frame 3600.
  Empty-drive verification takes much longer than booting with a formatted
  disc. TOS 1.62 also waits on the absent ACSI device.
- Super Sprint reached its title at frame 1800 from ST and from a converted
  MSA. 9 Lives on DIM reached its title after Space and N in the trainer.
  Dungeon Master STX reached its title. Later protection checks are unverified.
  Xenon 2 STX reached the title and request for the other disc by frame 4000
  on the 1040 STFM. Only the first disc was available.
- The Cuddly Demos and Mindbomb showed their intros by frame 1800. Syntax
  Terror stayed black at $02fc0b50 on the 1040 STFM at first; it runs now.
- Some thirty demos of TOSEC's collection were run and looked at, the borderless ones of Dark Side of the Spoon,
  Enchanted Land, the Overscan Demos and Nostalgic among them. No Cooper once took the ST for an STE, by a palette
  register that kept a fourth bit. Spectrum 512 pictures come out clean at 50 Hz (a slideshow, on ST and STE) and at
  60 Hz (Place to Be Again's title, STE).
- **Programs on the desktop** (28 December 2026). TOS starts a boot sector or the AUTO folder; about one TOSEC demo disk
  in thirteen has neither, only a program to be double-clicked. `src/host/typing/st_desktop.cpp` works out where that is
  and moves the mouse there: from the disk's folder in the order the desktop sorts it, and its DESKTOP.INF's windows,
  scroll bars, view and mode. Without a window it opens drive A, makes that window as large as the screen and scrolls it.
  The places were measured on TOS 1.00, 1.02, 1.04, 1.62, 2.06 and EmuTOS, in colour and in monochrome. With several
  programs it goes by the image's name, or by the one program that the disk's own window was made to show. A disk whose
  only programs are in one folder has the folder opened first.
- Two faults came to light on the way. The blitter started its word over whenever TOS set the busy bit again, so every
  menu that closed on an STE or Mega ST smeared what was under it. And the HD6301 took serial bits where its own clock
  happened to tick: at 3 of 128 alignments the ST's bytes came through spoilt and the mouse stayed dead.
- Grotesque requires OMEGA_92.PRG in AUTO on the 1 MB STE, as described in
  OMEGA.TXT. A temporary copy with that layout showed the Omega graphic after
  the XSINT fix. Its 600-frame WAV lasted 12.003 seconds with nonzero samples.

The launcher's model cards (`ui/models/atarist/`) are credited in `ui/models/README.md`. The SC1224 and
SM124 bezels approximate the monitors' cases with existing panel shapes.

## Running without Atari's ROMs

With no TOS and no `keyboard.u1` the ST still starts: EmuTOS stands in for TOS 1.04 and 1.62 (another version chosen by
hand stays missing), and `ikbd_protocol.cpp` for the keyboard's processor. Both say so when the machine starts. The
`keyboard` setting (`auto`, `rom`, `protocol`) picks the keyboard by hand.

`IkbdProtocol` was written from Atari's document of the protocol and then compared with the ROM, command by command
(`src/cores/atarist/tests/ikbd_tests.cpp`). What the document leaves out and the ROM showed:

- Commands 14 and 15 take port 0 and both buttons from the mouse; 08, 09 and 0A give them back; 12 gives them to nobody.
- A pointer that turns round loses its first step.
- Directions and fire that change together make two reports, the directions first.
- 16 isn't answered after 1A. 88 and 94 give the last mode even when 12 or 1A has switched it off.
- 17 is meant to report every so many hundredths of a second; the ROM takes about a tenth longer, which ours doesn't.

## The Mega STE

`mega_ste.cpp` has what its board adds to the STE's; `atarist.cpp` puts it on the bus.

- **The clock.** The board stays at 8 MHz. At 16 the processor's cycles are half the board's, and each transfer still waits
  for a whole turn on the bus, so it gains little. **The cache** (16K, a word a line) answers what it holds without the bus.
  In a test program TOS 2.06 starts from a floppy, a counting loop runs at the same speed or a little more at 16 MHz without
  the cache, and at twice the speed with it.
- The cache is written through, and emptied when the DMA chip or the blitter has had the bus.
- **The System Control Unit** masks each interrupt level. The MFP and the Z8530 go through its VME mask.
- **High density.** Register FF860E doubles the floppy controller's clock. It then reads 1.44 MB disks only, as `.st` images
  of 18 sectors a track; at 8 MHz it doesn't see them, and nor do the other models.
- TOS 2.06 is here in five languages and 2.05 in five. The US 2.05 is only known as two chips and isn't offered.

## Wait states

Each chip that isn't as fast as the memory holds the processor up (Hatari's figures, measured on an STF):

| Access | Extra cycles |
|---|---|
| MFP, the DMA chip's data register, writes to its mode | 4 |
| YM2149 | 4 for each instruction, and 4 more for every four transfers of a MOVEM after the first |
| Keyboard and MIDI ACIAs | 6, and the wait for the E clock (every 10 cycles) |
| Interrupt from the MFP | 8 |
| Horizontal and vertical blank interrupt | 6, and the wait for the E clock |

Until 23 December 2026 only the YM2149's were there, and for each transfer. Loaders that decode themselves with the video
counter as the key (Dark Side of the Spoon, Syntax Terror) crashed for want of the MFP's.

## The MIDI and parallel ports

`ports.cpp`. **MIDI out** sends each byte in its own 320 microseconds and interrupts for the next; what goes out can be kept
as a MIDI file (`record_midi` in the ST's own menu, or `vitrine-cli run --midi`). Until 23 December 2026 the ACIA never took a second
byte unless it was written to, so a program that sends by interrupt stopped. A Roland MT-32 plays it
([midi-module.md](midi-module.md)). Nothing can be plugged into MIDI in yet.

The `parallel` setting puts a **printer** there (its text goes to a file) or the **four-player adapter** for Gauntlet II and
Leatherneck: players 3 and 4 are on the printer's data lines, their buttons on BUSY and STROBE (Hatari's `psg.c` and
`mfp.c`). No game has been tried with it yet.

## Atari's own diagnostics

Atari's field service cartridges run from the cartridge port, and were used to check the machines on 23 December 2026:

- **ST and Mega ST** (4.4): all the internal tests pass (memory, ROM, colour, keyboard, sound, timing, clock, blitter).
- **STE** (1.9): memory, ROM, timing and blitter pass. It then asks for a disk in each drive.
- **Mega STE** (1.5): the same, but for the one check under "Open items".

They found that nothing refused a program the memory it may not have. Now a user program gets a bus error below $800 and
from $ff8000 on, and so does any write to the first eight bytes, which read as the ROM's.

The floppy's DMA moves sixteen bytes at a time, as the chip does, and takes the bus for eight words when it does.

## Open items

- **The Mega STE:** its Z8530 has nothing plugged into it, its VME slot is empty, and no program written for it has been
  tried.
- **Hard disks:** no driver of ours for Atari's TOS, and no host folder as a drive.
- **Vitrine's own keyboard** can't run programs loaded into the keyboard's processor, and a joystick in the mouse's port
  doesn't move the pointer by the odd step that it does on the real one.
- **Demos:** the Cuddly Demos crash on an STE, as they are said to on a real one. (Delirious Demo III hung in its own
  loader, because TOS looks at the other drive in the middle of a read when a program hasn't set `$43E`; Delirious IV's
  picture without borders needs 230 bytes a line on an STE as on an ST.)
- **Protections:** Dungeon Master's later checks and other STX originals past their titles are unverified;
  Pasti revision 0 variable rates need more work. Turrican's sectors, one hidden half a cell out of step inside the
  other, are laid as they were, and the game runs from its original disk.
- **Mega STE diagnostic:** Atari's cartridge (1.5) stops at one check of its own, a delay loop against timer A at 8 MHz.
  By the processor's cycle counts the loop is about 33 cycles too long for it; what a real board does differently isn't
  known. With that check skipped, its internal tests pass, but for the empty drives.
- **The Ultimate Ripper** (1.2) shows nothing in the cartridge port; not looked into.
- **Starglider** as a plain `.st` halts by design: it looks for a sector numbered 247 on track 79, which only an `.stx`
  can hold.
- **Bezels:** the SC1224 and SM124 are approximations.
- **Peripherals** still to do: MIDI in and linked machines
  ([research/atarist-peripherals.md](research/atarist-peripherals.md)).

## Sources and licences

| Source | Licence | Use |
|---|---|---|
| MAME `atarist.cpp`, `atarist_v.*`, `stvideo.*`, `stmmu.*`, `stkbd.*`, `ataristb.*`, `mc68901.*`, `lmc1992.*`, `st_dsk.*`, `dim_dsk.*`, `pasti_dsk.*`, `wd_fdc.*`, `6850acia.cpp`, `rp5c15.cpp` (commit ad5ea3d) | **BSD-3-Clause** (each file's header) | port as `src/cores/pc88/pc88.cpp` does; `licenses/MAME-atarist-BSD-3-Clause.txt` |
| Hatari 2.6.1 `src/*.c` and `src/includes/*.h` that are kept | **GPL-2.0-or-later** (each file: "version 2 or at your option any later version") | the accuracy reference; port as `src/cores/kc85/` handles GPL-2.0-or-later MAME sources (the original notice in SPDX form, `Derived from: Hatari src/...`, the modifications line); `licenses/Hatari-GPL-2.0-or-later.txt` |
| Hatari `doc/` and `tests/` (test programs with their expected output) | GPL-2.0-or-later | test programs and their results |
| Moira | MIT | already in the tree |

**Do not use**: Hatari's `src/cpu/` (WinUAE's CPU, mixed licences: Vitrine has Moira), `cfgopts.c` and `unzip.c` (not
in the local copy); Steem and Steem SSE, STonX, Atari800-ST, any emulator not listed here, or anything without a
licence. MAME marks the ST "not working": where MAME and Hatari disagree, Hatari's measured behaviour wins; record
each such decision.
