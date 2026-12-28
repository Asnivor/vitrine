<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Tatung Einstein

The Tatung Einstein TC-01 and Einstein 256: core id `einstein`. Vitrine's own core, with one new shared device, the **Z80 PIO**
(`src/devices/io/z80pio`, ported from MAME, BSD-3-Clause).

## 1. Status

Built (2026-12-13):
- The TC-01 boots MOS 1.2 and 1.21 (local firmware) to the Xtal MOS monitor's banner, "Ready" and its `>` prompt,
  and the prompt answers a typed command (`DIR`).
- The Z80A at 4 MHz, 64K of RAM with the MOS ROM at &0000-&3FFF switched out by port &24, the TMS9929A (PAL,
  50 Hz) on its own 16K of VRAM, the AY-3-8910 (both its I/O ports: A drives the keyboard's eight scan lines, B
  reads the keys), the Z80 CTC (channels 0-1 the serial baud clocks, channel 2 triggering channel 3), the Z80 PIO
  (the parallel port), the 8251 USART (status and registers only), the ADC0844 (the two analogue joysticks), the
  daisy chain (keyboard, CTC, ADC, PIO, fire) and the 50 Hz keyboard scan.
- The keyboard: its 8 x 8 matrix with its own legends (Graph, Ctrl, F0-F7, Break, Esc...), the graph/control/shift
  keys in port &20, the two joysticks' axes through the ADC and their fire buttons in port &20 and the fire daisy;
  an on-screen keyboard (shape `einstein`) and `default_bindings()`.
- The WD1770 with one or two 3" single-sided drives (the `disk_drives` setting), extended and plain CPC/DSK images,
  write-back as an extended DSK, drive activity ("3inch").
- Disks: BBC BASIC's system disk boots Xtal DOS 1.11 (its `ø:` prompt), loads BBC BASIC from the disk (its `>`
  prompt) and runs a typed `PRINT 42`; Starquake (Bubble Bus/Merlin) boots to its title screen; System 80 boots
  DOS80; Chuckie Egg and Disco Dan (both formerly blank screens: the I/O map aliased ports &48/&49 onto the VDP)
  reach XtalDOS and run from its prompt; BBC BASIC saves a program to the disk and the written extended DSK
  reloads and runs it in a fresh machine.
- Sound: the AY through `StereoSynth`.
- Debug services: memory domains (RAM, the system bus, VRAM, the MOS ROM, the VDP's registers), registers,
  disassembly, tracing, exec/step/port/RAM hooks, drive activity, disk information.
- The launcher: maker "Tatung"; the description names the TC-01 and its MOS versions.

Open: see §10.

## 2. The machine

| Model | Notes |
|---|---|
| TC-01 (1984) | The only TC-01 model: a Z80A at 4 MHz, 64K of RAM, an 8K Xtal MOS ROM (i023), a TMS9929A with 16K of VRAM, an AY-3-8910, a Z80 CTC, a Z80 PIO, an 8251 USART, an ADC0844 for two analogue joysticks, and one built-in 3" single-sided 40-track drive (a second is an option). |
| Einstein 256 (TC-256, 1986) | The Z80A at 4 MHz and 64K of RAM, a 16K MOS 2.1 ROM (i008), a V9938 with 192K of its own (128K and 64K of expansion RAM), the AY-3-8910, the CTC and the 8251. No PIO and no ADC: two ports for switched joysticks, which are the printer's port as well. One built-in 3" drive (a second is an option). |

The MOS is a sync setting (`mos`) rather than a model: MOS 1.2 and 1.21 are the same machine with a different
i023 ROM. The 80-column card is not built (§10).

## 3. The hardware, as emulated

### Clocks and the frame
- The 10.738635 MHz crystal: the CPU runs at 8 MHz / 2 = **4 MHz**, the TMS9929A's dot clock is half the crystal
  (5.3693175 MHz), the AY at 8 MHz / 4 = 2 MHz.
- The CPU counts its T-states; the VDP counts dots. The ratio is 2,147,727 dots per 1,600,000 CPU cycles. A PAL
  frame is 313 lines x 342 dots = 107,046 dots, about 79,746 CPU cycles; the exact rate is
  10,738,635 / (2 x 107,046) = **50.16 Hz**, as a `Rational`.
- **Wait states:** MAME models none on the Einstein, and the hardware has none on the CPU's memory. The only
  waits are the VDP's own VRAM access slots (the TMS9929A's "real" timing, on by default), which the video chip
  models itself.

### Memory map
- &0000-&7FFF: the MOS ROM when the ROM switch is on (an 8K ROM mirrored at &0000-&1FFF and &2000-&3FFF, with
  &4000-&7FFF reading &FF), otherwise RAM. Writes always reach RAM.
- &8000-&FFFF: RAM.
- Port &24 read or written toggles the ROM switch (and reads &FF); it is how a program frees the full 64K.

### Ports (MAME's `einstein_io`: eight blocks from A3-A7)
| Port | Write | Read |
|---|---|---|
| &00-&01 | reset the AY and the WD1770 | the same (and &FF) |
| &02 | AY register select | AY register read |
| &03 | AY data write | |
| &08-&09 | VDP data / control | VDP data / status |
| &10-&11 | 8251 data / control | 8251 data / status |
| &18-&1B | WD1770 command, track, sector, data | WD1770 status, track, sector, data |
| &20 | keyboard interrupt mask (bit 0) | fire buttons (0-1), printer status (2-4), graph/control/shift (5-7); clears the keyboard interrupt |
| &21 | ADC interrupt mask (bit 0) | |
| &23 | drive select: bits 0-3 the drive, bit 4 the side | |
| &24 | the ROM switch | the ROM switch (&FF) |
| &25 | fire-button interrupt mask (bit 0) | |
| &28-&2B | Z80 CTC channels 0-3 | the same |
| &30-&33 | Z80 PIO data/control A and B (B/A on bit 1, C/D on bit 0) | the same |
| &38 | ADC0844 multiplexer address (starts a conversion) | the result |

The I/O address map decodes the low byte's A3-A7 as MAME's `einstein_io` does, with its exact mirror masks
(`mirror(0xff04)`/`0xff06`/`0xff07`/`0xff00`): for example `&08-&0F` all reach the VDP and `&48`/`&49` are
unmapped. Treating the high A6-A7 bits as ignored made unmapped ports alias onto the VDP and corrupt its
registers, leaving some disks on a blank screen.

### The Einstein 256's ports (MAME's `einst256_io`), where they differ
| Port | Write | Read |
|---|---|---|
| &08-&0B | the V9938's four ports | data, status |
| &22 | toggles the ALPHA LOCK lamp | the same (&FF) |
| &26 | | the ALPHA LOCK key (bit 0), the ROM switch (1), the switches at the back (2-5: 625 lines, a serial printer, the language in two bits), no mouse (6), the cassette's input (7) |
| &30, &32 | the printer's data, half a byte in each; bit 4 of &30 its strobe | the two joysticks (bits 0-4: up, down, left, right, fire, low while pressed) |
| &31 | port A's interrupt (kept only) | |
| &38 | chooses a joystick (bit 1) and an axis (bit 0), and raises the ADC's request | what the TC-01's ADC would give: &00, &7F or &FF |
| &80 | the V9938's interrupt mask (bit 0) | |

The ROM is the whole 16K at &0000-&3FFF. The V9938 is in the daisy chain in the PIO's place, with vector &FE.

### Interrupts
A Z80 IM 2 daisy chain, highest first: a plain device for the **keyboard** (vector &F7), the **CTC** (its own
daisy logic), a plain device for the **ADC** (&FB), the **Z80 PIO** (its own), and a plain device for the
**fire buttons** (&FD). The CPU fetches the vector on the acknowledge (`FetchDB`) and the in-service device is
released on `RETI` (ED 4D seen on the bus). The keyboard is scanned fifty times a second; a key down asserts its
request line, and reading port &20 clears it.

The Xtal MOS masks the keyboard, ADC and fire interrupts and polls the keyboard instead; the CTC channel 3
interrupt (from channel 2) is its timebase. The daisy chain is fully wired for software that enables them.

### Video
The TMS9929A (PAL, 50 Hz) with 16K of VRAM, all its modes, its sprites, borders and the VDP's real VRAM access
slots; the palette is TI's data manual's (or MEMU's, or monochrome). The visible picture is 284 x 294 pixels and
is shown with PAL's square-pixel aspect (780 x 588 virtual).

The Einstein 256 has the V9938 (`devices/video/v9938`), with its own 64K of expansion RAM beside the 128K. The line
standard's switch sets both the picture (625 lines at 50 Hz, or 525 at 60 Hz) and what the MOS reads.

### Sound
The AY-3-8910 at 2 MHz, its three tone channels, noise and envelope through `StereoSynth` at 48 kHz.

### The keyboard
Eight scan lines driven by the AY's port A (register 14, active low through the ROM's complement) and eight key
bits read on port B (register 15): the matrix is in `src/cores/einstein/keyboard.h`, after MAME's input map.
Graph, Control and Shift are not in the matrix: port &20 bits 5-7 read them (active low). Caps Lock (Alpha Lock)
is a matrix key.

### Disks
The WD1770-PH at &18-&1B, its drives selected by port &23 (bits 0-3 the drive, bit 4 the side), at 250 kbit/s in
MFM. The 3" drives are single-sided 40-track, 300 rpm, 12 ms a step, 400 ms to speed. Images are the extended
(and plain) CPC/DSK that TOSEC's Einstein set uses; a disk the machine writes is offered back as an extended DSK.

### Joysticks and the ADC
Two analogue joysticks: the ADC0844's channels 1-4 are P1 X/Y and P2 X/Y, of which Y reads high for up. A write to &38 starts a 40 us
conversion and raises the ADC daisy request; a read takes the result. The fire buttons are port &20 bits 0-1 and
also the fire daisy.

### The 8251
Only the registers and a status that reports the transmitter ready and empty (with no serial device attached), so
the ROM's serial polling ends. It is not a working serial port (§10).

## 4. References and licences

- MAME `src/mame/tatung/einstein.cpp` (the ports, the keyboard matrix, the ROM switch, the daisy chain, the drive
  select and the firmware), copyright-holders Kevin Thacker, Dirk Best, Phill Harvey-Smith and Nigel Barnes,
  **GPL-2.0-or-later**. The machine's behaviour follows it.
- MAME `src/devices/machine/z80pio.cpp`, `z80pio.h`, copyright-holder Curt Coder, and
  `src/devices/machine/i8251.cpp`, `i8251.h`, copyright-holders smf and Robbbert, **BSD-3-Clause**: the new
  `src/devices/io/z80pio` is a port, and the 8251 follows the register behaviour. Notices:
  `THIRD-PARTY-NOTICES.md`; licence text `licenses/MAME-einstein-BSD-3-Clause.txt`.
- The TMS9918A family, the AY-3-8910, the Z80 CTC, the WD1770 and the ADC0844 are Vitrine's existing shared
  devices (see their own READMEs and notices).

## 5. Firmware (local only; never committed)

| Requirement | File (MAME's set) | SHA-1 | Size |
|---|---|---|---|
| `einstein.mos12` | `einstein_mos12.i023` (MOS 1.2, i023) | `a02125d8ebcda48aa784adbb42a8b2d7ef3a4b77` | 8192 |
| `einstein.mos121` | `einstein_mos121.i023` (MOS 1.21, i023) | `f75aaaa777d0fd92225acba291f6bf428b341d3e` | 8192 |

| `einstein.mos21` | `einstein_mos21.i008` (the Einstein 256's MOS 2.1) | `9168df70af6746c88748049d1b9d119a29e605de` | 16384 |

Both of the TC-01's are declared (not required individually); the `mos` setting picks one, and if only the other is present the
core uses it and says so. Local path: `tests/data/local/firmware/einstein/`.

## 6. Controls

- **Keyboard:** `Key A`-`Key Z`, `Key 0`-`Key 9`, `Key Space`, `Key Enter`, `Key Esc`, `Key Tab`,
  `Key Caps Lock`, `Key Delete`, `Key Break`, `Key F0`-`Key F7`, `Key Graph`, `Key Ctrl`, `Key Shift`, the four
  arrows, and the punctuation keys (`Key Minus`, `Key Equals`, `Key Backslash`, `Key Semicolon`, `Key Colon`,
  `Key Comma`, `Key Period`, `Key Slash`).
- **Joysticks:** `P1 X`, `P1 Y`, `P1 Button 1`, `P2 X`, `P2 Y`, `P2 Button 1`.
- **The Einstein 256's joysticks:** `P1 Up`, `P1 Down`, `P1 Left`, `P1 Right`, `P1 Button 1`, and `P2`'s. Its on-screen
  keyboard is the TC-01's with ALPHA LOCK on the lock key; its own layout is not drawn, for want of a photograph.
- **Power:** `Reset`, `Power`.
- `default_bindings()` maps the PC keyboard; the function keys F0-F7 are left for the on-screen keyboard because
  the host's hotkeys are on the PC's F-keys.

## 7. Settings

Sync (per instance):
- `model` = `TC-01` (default) or `TC-256`.
- `mos` = `1.2` (default) or `1.21` (the TC-01).
- `line_standard` = `625` (default) or `525`, `language` = `English` (default), `ASCII`, `German` or `Spanish`: the
  Einstein 256's switches.
- `disk_drives` = `1` (default) or `2`.
- `vdp_timing` = `Real` (default) or `Ideal`.

Cosmetic:
- `palette` = `Datasheet` (default), `Memu`, `Monochrome`.
- `psg_volume` (0-100, default 75).

## 8. Media

- **Drive A / Drive B** (`disk1` / `disk2`), `.dsk`: extended or plain CPC/DSK images (TOSEC's Einstein set), and
  a raw 40-track single-sided 10 x 512K dump. Several images queue per drive; write-back is an extended DSK.
  Drive B exists only with `disk_drives=2`.
- No tape: the TC-01's cassette interface is not built (§10).

## 9. Tests and results

`src/cores/einstein/tests/einstein_tests.cpp`, tag `[einstein]` (local firmware/media skip when absent):
- the frame rate is 50.16 Hz;
- every MOS version (1.2, 1.21) boots to the Xtal MOS monitor (local);
- the MOS answers a typed command, `DIR` (local);
- a run is deterministic and a savestate halfway replays it (local);
- the keyboard matrix is complete;
- BBC BASIC's system disk boots Xtal DOS, loads BBC BASIC and runs `PRINT 42` (local);
- Starquake boots from a disk (local);
- two TOSEC 2025 games that used to stay blank (Chuckie Egg and Disco Dan) reach XtalDOS and run from its
  prompt to their title screens (local);
- BBC BASIC saves `10 PRINT 123` to the disk, `MediaBay::written` returns the machine's extended DSK, and a
  fresh Einstein loads and runs it from that image (local);
- a second drive is a sync setting (one or two drives);
- a disk goes into a drive and comes out again (local);
- a hidden screenshot tool (`[.einsteinshot]`).

The new shared device has `src/devices/io/z80pio/tests/z80pio_tests.cpp`, tag `[z80pio]`: the four modes, the
ready/strobe handshake, the daisy chain's vector and RETI, and the control register.

Results (2026-12-14, win-msvc-debug): `[einstein]` 11 cases, 181 assertions, all pass; `[z80pio]` 4 cases, 23
assertions, all pass; `[allcores]` (to be rerun on the final build).

## 10. Open items

- The TC-01's 80-column card is not built.
- The Einstein 256's cassette port is not built: its master disk has a TAPE.COM, but no tape of its software is known.
  Its mouse and its printer aren't either.
- The 8251 is not a working serial port (registers and status only); the Centronics printer port is not built
  (the PIO's port A is latched but nothing prints).
- Tape: the TC-01's cassette interface is not built.
- Ctrl-Break is not a separate trigger: the ROM boots a disk at power-on (the MOS probes the drive). The monitor's
  banner tells the user to press Ctrl-Break to reload; the keyboard interrupt that would carry that key
  combination is masked by this MOS and the combination is not modelled specially. Note it as a difference from
  the machine until a use is found.
- Game coverage: Starquake, System 80, BBC BASIC, Chuckie Egg and Disco Dan boot. The blank screens of Chuckie
  Egg and Alice and the March Hare were traced to the I/O port decode aliasing unmapped ports onto the VDP
  (above); after the fix Chuckie Egg boots XtalDOS and runs, and Alice reaches XtalDOS too (its TOSEC directory
  entries are marked deleted, so it reports "No File" rather than auto-running). The other TOSEC games still
  need a full survey; some may only be loadable by typing a command at XtalDOS's prompt.
- `XtalDOS (1984)(Tatung).dsk` is not a bootable system disk (it stays on the monitor); BBC BASIC's disk is the
  Xtal DOS system disk used by the test.
- `SoundChipLog` is not implemented (the AY is emulated and audible; only the debugger's chip-write log is missing).

## 11. Decisions

- **Model vs MOS:** `model` is the machine; `mos` chooses MOS 1.2 or 1.21, because they are the
  same hardware and the same disk software.
- **Clocks:** the 10.738635 MHz crystal, the CPU at 4 MHz, the VDP dot at half the crystal, and no CPU wait
  states (as MAME). The VDP's access slots are its own wait.
- **The 3" drive spins up in 400 ms:** the MOS waits for the index pulse for a bounded number of polls, which a
  1-second spin-up (the generic 3" profile) misses; the Teac FD-30A class drive reaches speed in about 400 ms and
  the boot then works. The profile lives in the core, not in the shared `kEme150`.
- **Keyboard scan:** a 50 Hz periodic scan as MAME has it; the plain daisy devices (keyboard, ADC, fire) follow
  MAME's `z80daisy_generic` (a request line, a mask, a vector), and the PIO and CTC keep their own in-service
  state.
- **The 8251** is modelled only as far as polling it terminates; it is not claimed as serial support.
- **Images:** extended/plain CPC DSK read by the shared `flux_from_cpc_dsk`, written back with `edsk_from_flux`;
  the disk is a true FluxDisk in a WD1770. BBC BASIC's `SAVE` now exercises the write-back and a fresh machine
  reloads the written extended DSK.
- **I/O port decode:** MAME's `einstein_io` mirror masks are followed exactly (A3-A7 blocks, A2-A0 mirrors,
  upper address byte ignored, unmapped addresses returning &FF/ignored). The previous three-bit block decode
  aliased ports with A6/A7 set (such as the boot code's &48/&49) onto the VDP, writing &60 to its registers and
  blanking the screen.
- **Key holds:** the MOS monitor debounces quickly (a few frames); XtalDOS needs a key held longer (the tests hold
  the keys ~14 frames to type `BBCBASIC` and `PRINT 42`). This is the two systems' own scan code, not an emulation
  difference.
