<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Electron core: the Acorn Electron, with its Plus 1 and Plus 3

Core id `electron`. Built overnight 2026-12-12 (branch `night2/electron`).

## 1. Status

- **Models:** the Electron (OS 1.00), and the Electron 64: Slogger's Master RAM Board (32K of 2 MHz RAM and its
  OS 3.00), in its Normal, Turbo or 64K (shadow) mode.
- **Boots** to BASIC with every combination of its expansions (bare; Plus 1; Plus 3 with ADFS; Plus 3 with ADFS
  and the 1770 DFS), and takes typing through the GUI's default bindings.
- **The ULA** as ElectronFpga rebuilt it from the chip: the screen modes 0-6 (and "mode 7", which is mode 4's),
  the 640-pixel lines with their 1 MHz or 2 MHz fetches, the text modes' 10-line rows, the hardware scrolling's
  wrap into each mode's area, the 312/313-line interlaced fields (50 Hz exactly), HSYNC and VSYNC where the ULA
  puts them, the display-end and RTC interrupts on their lines, the palette registers' odd wiring, the sound
  counter, the paged-ROM register (and its "8-11 give way only to 8-15" rule), the cassette receiver and
  transmitter, and the CPU's clock: ROM at 2 MHz, RAM and I/O on the 1 MHz edge, and RAM held while the screen is
  fetched in modes 0-3.
- **Tapes:** UEF, CSW and WAV, through the ULA's receiver; the motor relay starts and stops the deck; recording
  through the transmitter (CSW written back). **Loader acceleration** for the OS's tape filing system (on by
  default): Chuckie Egg (20 blocks) loads in about a fifth of its real time, the bytes the same.
- **The Plus 1:** two cartridge sockets (16K and 32K cartridges; TOSEC's `[lorom]`/`[uprom]` pairs put together),
  the analogue port's two joysticks (an ADC0844, a new shared device) and fire buttons, and the parallel printer.
  Acornsoft's Hopper and Starship Command start from their sockets.
- **First Byte's joystick interface** (a sync setting): an Atari-style joystick read at &FCC0, which many games
  offer (some, like Kissin' Kousins and Stix, only it).
- **The Plus 3:** the WD1770 (polled; it has no interrupt wiring) with its 3.5" drives, ADFS 1.00 (ADF/ADM/ADS/
  ADL) and ACP's 1770 DFS (SSD/DSD) running from sideways RAM; written discs are kept (decision 20). Camelot boots
  from its DFS disc with SHIFT+BREAK; a disc Vitrine builds boots under ADFS.
- **Debugging:** MemoryDomains (RAM, System Bus, OS ROM, BASIC ROM), Debuggable (the 6502's registers and the ULA's
  ISR, IER, ROM, MODE, screen start and line), Disassembler, Tracer, ExecHooks with the step hook and the data
  access hook; the `[allcores]` debugger test passes.
- **States and movies** replay exactly (the determinism test).
- The on-screen keyboard in the Electron's own look (cream keys, the FUNC keywords at their feet); the launcher's
  maker is Acorn, with a picture of the machine.

What is left is in §10.

## 2. The machines

The **Acorn Electron** (1983) is the BBC Micro cut down to one ULA (Ferranti's 12C021, the largest of its day), a
6502A, 32K of RAM in four 64Kx4 DRAMs and a 32K ROM (the OS 1.00 and BASIC II). The ULA does the BBC's video
(modes 0-6 but not the teletext mode 7), its sound (one square wave, no SN76489), its cassette (no 6850 or
Serial ULA: its own serial receiver and transmitter), the keyboard scan (by addresses, through a paged-ROM slot),
the interrupts and the paging. Being 4 bits wide, the RAM gives the CPU one access a microsecond at most, and none
at all while the ULA fetches the screen in the 20K modes (0-3): the Electron runs BBC software at a half to a third
of the BBC's speed. It was sold in the UK and Europe only: PAL, 50 Hz.

Acorn's expansions plug into the edge connector at the back:

- **Plus 1** (ALA11, 1984): two ROM cartridge sockets (each cartridge two ROMs, paged as ROMs 0/1 for the rear
  socket and 2/3 for the front), an analogue port with an ADC0844 for two joysticks (the BBC's), a Centronics
  printer port, and its own ROM (Expansion 1.00, paged as ROM 12) which adds ADVAL and the printer to the OS.
- **Plus 3** (ALA13, 1985): a WD1770 with a 3.5" double-density drive (a second could be fitted), ADFS 1.00
  in ROM 4. Its 1770 drives no interrupt: the filing systems poll its status. DFS came from others; ACP's
  Advanced 1770 DFS is the common one.

**Slogger's Master RAM Board** (1986; sold fitted as the Electron 64): 32K of static RAM beside the ULA's, which
the CPU reaches at 2 MHz in any mode, and a new OS (3.00). A switch on the board picks Normal, Turbo (the bottom 12K,
program and variables, in the fast RAM) or 64K (all of RAM in the fast RAM but for the OS's VDU drivers at
&C000-&DFFF, which see the ULA's screen RAM: BASIC gets 28K free in every mode, and runs at full speed). &FC7F bit 7
low maps it in (MAME's `electron.cpp`).

Other boards (Slogger's Turbo Driver, the sideways ROM/RAM boxes, Pres's Advanced Plus
range, the Mode 7 display unit) are open items (§10).

## 3. References and their licences

| Reference | Licence | Used for |
|---|---|---|
| ElectronFpga by David Banks (github.com/hoglet67/ElectronFpga), `src/common/ElectronULA.vhd` | GPL-3.0 | **Ported:** the ULA's video timing (the counters, HSYNC, VSYNC, the address generator and its wrap, the contention signal), the CPU clock generator (its "2 MHz with contention" mode, which matches the original Electron), the cassette receiver and transmitter, the sound counter, the registers. The VHDL was checked against logic-analyser captures of Ferranti and Synertek ULAs (its `timings/`). |
| Clock Signal by Thomas Harte (github.com/TomHarte/CLK), `Machines/Acorn/Electron` | MIT | **Ported:** the palette registers' wiring. Read: the machine's structure, its fast tape loading (patches of the OS, tried and replaced: §5.4). |
| MAME `src/mame/acorn/electron.cpp`, `electron_ula.cpp`, `src/devices/bus/electron/plus1.cpp`, `plus3.cpp` (Wilbert Pol, Nigel Barnes) | BSD-3-Clause | **Ported as data:** the keyboard matrix, the paged ROMs' map, the Plus 1's sockets, ADC, status register and printer, the Plus 3's control latch. Read: the sound's pitch (31,250 / (S + 1) Hz, confirmed against the OS's pitch table). |
| MAME `src/devices/machine/adc0844.cpp` (Dirk Best) | BSD-3-Clause | The ADC0844's multiplexer table. |
| Elkulator (github.com/stardot/elkulator) | "GPL" (no version) | **Read only:** the Plus 3's 1770 with no interrupts, and the DFS in sideways RAM (its `mem.c`). Its ROM set was the source of the firmware (§4). |
| The Acorn Electron Advanced User Guide; the Electron Plus 1 and Plus 3 user guides (archive.org) | - | The registers, the expansions. |

Every ported file keeps its notice and a `Derived from:` line; THIRD-PARTY-NOTICES has a row for each.

## 4. Firmware (local only, never committed)

In `tests/data/local/firmware/electron/` (and copied into each build's `userdata/firmware`). `electron.os` also
takes MAME's 32K chip dump (`os_basic.ic2`, `4a66c83a…`): BASIC then the OS, the BASIC used when no BASIC ROM is
found. The expansion cartridges' ROMs (§5.5): `electron.pegasus400`, `electron.ap_adfs`, `electron.ap_dfs`,
`electron.sndexp`, `electron.sndexp3`, `electron.cumana` (TOSEC's Expansion Carts) and `electron.abr_utils`
(optional, not local).

| Id | ROM | SHA-1 | Source |
|---|---|---|---|
| `electron.os` | OS 1.00 | `2863b45d…` (also `a48b8fa0…`, `9f110b21…`) | Elkulator 1.0's ROM set (elkulator.acornelectron.co.uk); TOSEC's "Operating Systems" set (archive.org, acorn-electron-games-uef) |
| `electron.basic` | BASIC II | `4a7393f3…` | Elkulator 1.0 (the BBC's BASIC II) |
| `electron.plus1` | Expansion 1.00 (4K) | `2de04ab7…` | Elkulator 1.0 (MAME's `plus1.rom`) |
| `electron.adfs` | ADFS 1.00 | `e7c7a109…` | Elkulator 1.0 (MAME's `adfs.rom`) |
| `electron.dfs` | ACP 1770 DFS 2.20 | `eaf340b6…` | Elkulator 1.0 |
| `electron.os300` | Slogger OS 3.00 (the Master RAM Board's) | `e759e77e…` (MAME's `165e42ff…` also accepted) | Elkulator 1.0 |
| `electron.pegasus400` | Slogger Pegasus 400 DFS 1.02 | `fb6c3adc…` | TOSEC's Acorn Electron Expansion Carts (= MAME's `peg400`) |
| `electron.ap_adfs` | P.R.E.S. ADFS 1.15 (Advanced Plus 3) | `32007425…` | TOSEC (= MAME's `ap3`) |
| `electron.ap_dfs` | ACP 1770 DFS (Advanced Plus 4) | MAME's `666f5dc7…`; TOSEC's `99449db0…` and Elkulator's `eaf340b6…` accepted | TOSEC, Elkulator 1.0 |
| `electron.sndexp` | Sound Expansion 1.00 (8K) | `9f570abb…` | TOSEC (= MAME's `sndexp`) |
| `electron.sndexp3` | Sound Expansion 3.0 | `2e409b92…` | TOSEC (= MAME's `sndexp3`) |

Every dump of the OS found differs from the others only at &3C00-&3EFF, the credits text, which sits under the I/O
pages (&FC00-&FEFF) and which no CPU can read: dumps made through a machine have it garbled or zeroed. All three
are accepted as Ideal (open question 19). MAME's chip dump (the OS and BASIC as one 32K ROM) is not among them.

Also local, not used yet: Cumana's DFS 1.00 (`cumana100.rom`, the Cumana Floppy Disc System's: a 1793 and an RTC).

## 5. Design

### 5.1 The clock

The machine runs in 2 MHz ticks, each eight pixels of the ULA's 16 MHz (`Machine::tick`): the video first (the
syncs, the interrupts, the address counters, the eight pixels into the CRT monitor), then the CPU, then the ULA's
counters (sound, the tape's edges, the transmitter). Ticks with an odd number in the line are the second half of a
1 MHz cycle (ElectronFpga's `clken_counter` 8-15).

**The CPU's clock** (ElectronFpga's clock generator, mode "01"): the 6502's access is decoded at the start of its
cycle (`M6502::decode`) and performed (`access`) when the ULA lets its clock run:

- ROM (the OS, BASIC, the paged ROMs, but not the keyboard's page): the tick it began in. 2 MHz.
- RAM and the I/O pages (&FC00-&FEFF, and the keyboard's paged ROM): the end of the first odd tick after the one it
  began in: 1 MHz, and an extra half cycle lost going from 2 MHz to 1 MHz half the time.
- RAM, besides, not while the screen is fetched in a mode of 80 bytes a line (0-3): in the 640 pixels of each line
  of the picture (256 lines; 250 in mode 3, and not in its blank rows), the clock stops until the line's fetches
  end. The first access let through is at pixel 648.

The test measures it: a loop in RAM runs 50,000 instructions in ten frames in MODE 4 and about 24,500 in MODE 0.

### 5.2 The video

- A line is 1,024 pixels (64 us): 640 of picture from pixel 0, HSYNC from 768 to 832.
- A field is 312 lines (VSYNC at line 281's start, 2.5 lines) then 313 (VSYNC half a line later): the ULA is always
  interlaced. ElectronFpga moves VSYNC up seven lines (its comment: its TVs lost the top line); Vitrine keeps the
  real ULA's 281 (open question 23). Frames end at VSYNC; the refresh rate is 50 Hz exactly (2 MHz / 40,000).
- The picture: 256 lines in the graphics modes, 250 in the text modes (25 rows of 10 lines, the last two of each
  blank). Row 0 starts at the screen start address (&FE02/3, a 64-byte boundary) latched at the field's end.
- The address: eight bytes a character cell. Each line goes back to its row's start at HSYNC; the last line of a row
  takes the next row's start from where its fetches ended. Past &7FFF the address wraps into the mode's own area
  (&3000, &4000, &5800 or &6000), as the OS's hardware scrolling needs.
- The pixels: 1, 2 or 4 bits a pixel through the 16-entry logical palette (&FE08-&FE0F, written inverted), whose
  wiring to the registers is the ULA's (Clock Signal's table, the same as ElectronFpga's).
- The monitor: the CRT monitor device with the Microvitec Cub's profile (the Electron's line and field are the
  BBC's, sync for sync), interlaced rows, frames blended by default; the bezel a TV or the Cub (the `display`
  setting).

### 5.3 The ULA's other parts

- **Interrupts** (&FE00 status, &FE00 enable, &FE05 clear): display end at HSYNC on the picture's last line; the
  RTC on line 99 (at its start in the first field, half way in the second); receive full, transmit empty and high
  tone from the cassette. Bit 1 is the power-on flag, cleared by the first read. BREAK resets the 6502 and the ULA
  but not that flag (a warm start).
- **Paging** (&FE05): ROMs 8 and 9 are the keyboard, 10 and 11 BASIC, the rest the expansion bus. With 8-11
  selected, only a write selecting 8-15 is taken (the OS selects 12 on the way to 0-7). The expansions keep their
  own copy of the ROM number from writes that clear no interrupt (MAME's).
- **The keyboard**: a read in the keyboard's page: each address line A0-A13 low selects a column; the keys down
  pull D0-D3 high.
- **Sound** (&FE07 bits 1-2 = 1, &FE06 the divider S): a square wave of 31,250 / (S + 1) Hz into the synth.
- **The cassette**: in the input mode with the motor on, each high half-cycle's length (in 16 MHz clocks) at its
  falling edge: under 5,000 a 2400 Hz half, over it 1200 Hz; ElectronFpga's state machine finds the tone (High Tone
  Detect), the start bit, eight data bits (a 1 is two short pulses) and the stop bit (Receive Full with the last
  data bit). In the output mode the transmitter sends a start bit, the byte and a stop bit every 832 us as a 1202
  Hz or 2404 Hz tone, into a recording deck; entering the output mode raises Receive Full (a quirk Southern Belle
  needs).

### 5.4 Loader acceleration

Every loader on the Electron, the OS's or a game's own, takes its bytes from the ULA's receiver: there is no other
way to read the tape. The OS 1.00's tape filing system does it in its interrupt handler, which reads the data
register at &F4FF (`LDY &FE04`) for every event and keeps its state in &C2: 1 waiting for the tone, 2 for a block's
sync byte, 3 the header, 4 the data, 5 the CRC.

With `accelerate_loaders` on, when that handler has read the register and returned (the next instruction with
interrupts enabled), and the OS is searching (1, 2) or storing a block's data (4), the tape runs at once, edge by
edge through the receiver, to its next event (a byte, or the tone again), the machine's time standing still.

The header's bytes go to the foreground one at a time: the handler stores each in &BD and sets &C0's top bit; the
foreground's loop (&F7E5) waits for it, clears &C0 (&F7EE) and reads &BD (&F7F0). Once it has read the byte (those
two instructions of the OS's, in that order), the tape runs on to the next (2026-12-12). Not after the header's last
two bytes (the filename to its zero, then 17 bytes): the OS readies the block's load in the tape's own time then.
The CRC's bytes and the gaps between blocks come in real time: accelerating the CRC's lost Robico's loaders a block
("Block?"), and saved a few frames only. Parky's Peril (11 blocks: §9) loads in 84 frames against 1,444 in real
time (176 before the header was accelerated), the memory the same. Only the OS's loading is accelerated; a game's
own loader runs in real time.

Clock Signal's approach was tried first: NOPs over the OS's four "LDA &0247: BEQ tape" branches so the OS reads the
tape as a ROM filing system, and service call 14 answered from the tape. It loses bytes: the OS's tape interrupt
(one of the branches made NOPs) reads a byte of its own through the service call whenever the receiver raises an
interrupt, and the ROM filing system path rejects the files ("Data?", "Bad ROM").

### 5.5 The expansions

- **Plus 1**: ROMs 0/1 the rear socket's cartridge, 2/3 the front's, 12 its own ROM (4K, repeated); &FC70 the
  ADC0844 (a write starts a conversion of the channel it names; 40 us), &FC71 the printer's data (each write a
  strobe; BUSY for 10 us), &FC72 the status: bit 7 BUSY, bit 6 the ADC's end of conversion (low), bits 4 and 5
  the fire buttons (low). Without a printer BUSY stays high.
- **Plus 3**: &FCC0 the drive control latch (bit 0 drive 0, bit 1 drive 1, bit 2 the side, bit 3 single density,
  bit 5 low resets the 1770), &FCC4-&FCC7 the WD1770 (the shared `Wd1772` device as a 1770). Its INTRQ and DRQ go
  nowhere: ADFS and the DFS poll (Elkulator wires none; ACP's DFS and ADFS both work so). ADFS 1.00 is ROM 4; ACP's
  DFS is ROM 7, in sideways RAM: it keeps its workspace at &B700 up in its own bank (Elkulator loads it into RAM
  for that reason). Being the higher ROM, the DFS is the filing system the machine starts in; `*ADFS` selects ADFS.

- **The Plus 1's rear socket** (sync setting `rear_socket`, 2026-12-12, after MAME's `bus/electron/cart`): a
  cartridge from Media, or one of the expansion cartridges, which then has the socket (ROMs 0 and 1; ROM 13 is the
  Plus 1's OE2, both sockets at once):
  - **Pegasus 400** (Slogger): the Plus 3's 1770 interface (the same latch at &FCC0, the chip at &FCC4) in a
    cartridge, its DFS in ROM 0 with 2K of RAM at &B800; its latch's bit 4 sends DRQ to the NMI, bit 5 is head load
    (not the chip's reset).
  - **Advanced Plus 3, 4, or 3 and 4** (P.R.E.S., ACP): the same interface, ADFS 1.15 in ROM 1, ACP's 1770 DFS in
    ROM 0 with 4K of RAM at &B000, or both (ADFS is then the filing system it starts in; `*DISC` for the DFS).
  - **Sound Expansion v1 / v3**: an SN76489 (the shared device, at 16 MHz / 4: a tick every 4 us), its byte at
    &FC84 (&FC98) written as bit 0 of &FC85 (&FC99) rises; 8K of ROM and 8K of RAM as ROM 13. The chip starts silent.
  - **ABR**: 32K of RAM as ROMs 0 and 1, each write-protected by &FCDD/&FCDF and freed by &FCDC/&FCDE. It keeps its
    contents through the machine's power-ons (a battery), not yet between sessions.
  - **AQR**: 256K of RAM in 16K pages (&FCFC) as ROMs 0 and 1.
  A disc interface and the Plus 3 can't both be fitted (the same addresses); the drives are the Plus 3's two (as
  3.5" drives: the images read the same).

- **The Cumana Floppy Disc System** (rear socket, `Cumana`, after MAME's `cumana.cpp`): a 1793 (the shared
  `Wd1772` in its 1793 mode) at &FC90-&FC93, its latch at &FC94 (bit 0 the side, 1 and 2 the drives, 3 single
  density, 4 the motors), an MC146818 at &FC98/&FC9C; its DFS in ROM 0 with 2K of battery RAM at &B800 (zeroed as
  MAME has it: its byte &BE18 picks the drive). Its DFS reads double density only: an Acorn (single-density) DFS
  disc isn't read; it waits, retrying, until ESCAPE. With no disc in, it waits for the drive's index pulses at
  power-on. Tested reading an MFM disc's title; the rest of its catalogue's layout isn't known.
- **Banked cartridges** (either socket, recognised by their ROM's SHA-1 in MAME's list, or by name and size; MAME's
  `mgc.cpp`, `click.cpp`, `sp64.cpp`, `romp144.cpp`): the Mega Games Cartridge (4M), Slogger's Click (paged ROM and
  battery RAM, an MC146818), Stop Press 64 (paged ROM, 8K RAM) and JAFA's ROMPlus-144 (8K ROM, 32K RAM; its ROM
  sockets are empty). The Mega Games Cartridge's flash takes writes as RAM (MAME's model) and keeps them in states,
  not back to its file.
- **ABR and the Cumana keep their battery RAM** between sessions (the GUI's save RAM, `Electron-ABR`,
  `Electron-Cumana`) and through a cartridge change; ABR starts with its utilities (optional firmware
  `electron.abr_utils`, MAME's `pres-abr-utils`).
- **A sideways ROM/RAM board** (sync `sideways`): ROM sockets 4-7 (media slots ROM 4-7), each empty one 16K of RAM,
  as the Advanced Plus 6 and the Rombox Plus have them. The Plus 3's ROMs (4, and 7 with the DFS) come first.
- **Slogger's Turbo-Driver** (model `ElectronTurbo`): the Master RAM Board's turbo mode on the Acorn OS, the bottom
  12K in static RAM at 2 MHz in every mode.
- **Millsgrade's Voxbox** (sync `voxbox`, MAME's `voxbox.cpp`): an SP0256-AL2 (the shared `Sp0256Clocked`, at
  16 MHz / 4) on the expansion bus: a write to &C000-&C03F gives it the allophone in the address's low six bits; its
  load request is the NMI. Needs the AL2's ROM (`electron.sp0256al2`, the same file as the CPC's and the Currah's).
- **Joysticks**: the Power Software interface reads as First Byte's (&FCC0, the same bits; MAME's `pwrjoy.cpp`):
  choose First Byte. Its utility ROM (ROM 15) isn't among the firmware.

### 5.6 Determinism and states

The power-on RAM is zero. The machine's state (its section `electron_machine`) has the CPU, the ULA's registers
and counters, the receiver, the transmitter, the deck, the ADC, the 1770 and its drives, the DFS's RAM, the
monitor and the synth. Media are in the core's queues (by hash); discs' writes are kept with them.

## 6. Controls

The keyboard as named buttons (`Key ESCAPE`, `Key 1`... `Key Minus`, `Key Left`, `Key Right`, `Key BREAK`, `Key CAPS
LK` (the CAPS LK/FUNC key), `Key Q`..., `Key Up`, `Key Down`, `Key COPY`, `Key CTRL`, `Key SemiColon`, `Key Colon`,
`Key RETURN`, `Key SHIFT`, `Key Comma`, `Key Period`, `Key Slash`, `Key DELETE`, `Key SPACE`), BREAK on the reset
line. With a Plus 1, two joysticks (`P1 Up`... `P1 Fire`, `P2 ...`, and `P1 X`/`P1 Y` axes for an analogue stick).
`Power`, and the cassette deck's buttons.

Default bindings (a UK PC keyboard): the letters, digits and punctuation where they are; the cursor keys on the
PC's arrows and on the keys their symbols are on (= for ^ ~, \ for | \, [ for £ {, ] for _ }); FUNC on Tab, Caps
Lock and Left Alt; COPY on End; BREAK on Insert; ESCAPE on Escape. The function keys are FUNC with a digit.

## 7. Settings

Sync: `model` (the Electron, the Electron 64, or the Electron with the Turbo-Driver), `mrb_mode` (the Electron
64's switch: Normal, Turbo, 64K; 64K by default), `plus1` (on), `plus3` (None, ADFS, ADFS and DFS), `rear_socket`
(the Plus 1's rear socket: Cartridge, or an expansion cartridge, §5.5), `sideways` (off), `auto_tape` (on),
`voxbox` (off), `accelerate_loaders` (on), `printer` (off; with the Plus 1), `first_byte` (off).

Display: `volume`, `display` (a TV through the modulator, the default; or the Cub), `monitor_brightness`,
`blend_frames` (on: the interlaced fields steady).

## 8. Media

| Slot | Extensions | Notes |
|---|---|---|
| Tape | uef, csw, wav | Recording writes back a CSW |
| Cartridge (front), Cartridge (rear) | rom, bin | With the Plus 1 (the rear one when `rear_socket` is Cartridge). 8K (repeated), 16K (the lower ROM) or 32K (both); a `[uprom]` file put in after its `[lorom]` partner joins it; a zip of the two is merged; a banked cartridge (§5.5) by its ROM |
| ROM 4 - ROM 7 | rom, bin | With the sideways board: a ROM of 16K at most; empty, the socket is RAM |
| Drive 0, Drive 1 | adf, adl, adm, ads, ssd, dsd, fsd, hfe, scp, ipf, td0 | With the Plus 3 or a disc interface cartridge. ADFS images and DFS ones (the latter with a DFS); written back in their own format |

## 9. Tests and results

`src/cores/electron/tests/` (`[electron]`, the ROMs and media local; they skip without them), and
`src/devices/io/adc0844/tests` (`[adc0844]`).

- Boots to BASIC bare and with each expansion; typing through the default bindings (`PRINT 6*7`); the
  determinism test (bare, and with the Plus 1 and Plus 3); the field lengths (312 + 313 lines, 50 Hz); the debugger's
  services.
- Tape: Parky's Peril (11 blocks) loads with LOAD "" in real time and accelerated, the program the same, the
  accelerated load in under half the frames; Chuckie Egg loads with CHAIN "" (accelerated) and runs to its title.
- a BASIC `SAVE"T"` recording from a blank CSW loads back as `LOAD"T"` on a fresh Electron and `RUN` prints `42`.
- Plus 1: Hopper starts from its cartridge; Starship Command's two ROMs join into one cartridge; ADVAL reads the
  joystick held left, and VDU 2 prints to the printer.
- Plus 3: a disc built by the test (an ADFS M disc with a !BOOT) catalogues under ADFS and boots with SHIFT+BREAK
  (*OPT 4,3: its PRINT 6*7 runs); Camelot's DFS disc catalogues under the DFS.
- Sound: SOUND 1,-15,53 plays 262 Hz (middle C).
- Contention: a RAM loop runs about half as fast in MODE 0 as in MODE 4; on the Electron 64 in its 64K mode it runs
  at 2 MHz in MODE 0.

### 9.1 The tape and disc surveys

**2026-12-12, all of TOSEC** (`electron_survey_tests.cpp`, hidden: `vitrine_tests "[.electron-survey]"` and
`"[.electron-disc-survey]"`, writing `build/electron-survey.txt` and `build/electron-disc-survey.txt`; the media
local). Each UEF is loaded with CHAIN "" (`*RUN` when its first file is machine code or locked), accelerated, until
its tape has stopped for 30 s; each SSD is booted with SHIFT+BREAK under the Plus 3 with ACP's DFS and run 60 s. The
outcome is read from the screen (the loaders' and filing systems' error messages) and where the CPU is.

- **Tapes, 746 UEFs:** 736 load and run (46 of them by `*RUN`). Seven are TOSEC's disc images in UEF wrappers
  (chunks &0200/&0201, all `[a]` or `[b]`), refused as not tapes. Two Tynesoft tapes (Trek II, Warp 1) are still
  playing after a pause of over 30 s (a loader waiting, in mode 2). Bar Billiards' "Escape" is its instructions page.
- **Discs, 117 SSDs:** 113 boot and run. League Challenge runs out of room (the DFS's PAGE), Mineshaft calls a star
  command the DFS hasn't got, Wetzone is a bad dump (`[b]`), and Joe Blade 2's "Bad" is a match on its graphics.

The surveys found two things to fix: a long TOSEC path (over 260 characters, relative) that couldn't be opened
(`long_path` now measures a relative path as the absolute one it resolves to), and the firmware manager's hash cache,
written by sessions on several threads at once (now guarded). Loader acceleration of the CRC was found to lose
Robico's blocks, and left out (§5.4).

Earlier (2026-12-11): forty UEFs spread across TOSEC's games, 38 reaching their title or game.

Seen running (screenshots, not in the tests): Chuckie Egg (tape, both ways), Hopper (cartridge), Camelot (disc,
booted with SHIFT+BREAK to its title).

## 10. Open items

- **Expansions still to do** (MAME's `bus/electron`, none of them with media or ROMs in TOSEC): the Plus 2 and the
  Rombox (more cartridge slots, ROM sockets, a VIA user port), the Sidewinder, the Mode 7 display unit (a 6845 and
  an SAA5050 whose picture replaces the ULA's), the M2105 (speech and a modem), the 68000 second processor, the
  ElkSD64/128 (SD cards), and the Advanced Plus 5, RS423, Tube and ElkSD cartridges. These need ROMs Vitrine doesn't
  have, or a second picture, or a second processor; their MAME models are local in
  `tests/data/local/electron/ref`.
- **The Cumana's own catalogue** (beyond its title) and an original Cumana disc to check against.
- **The ULA's fine timing** (2026-12-12): the RTC interrupt and VSYNC moved two ticks earlier, display end
  confirmed, against ElectronFpga's captures (§9). Still unchecked: the CPU's IRQ sampling against the stopped
  clock. ULA "snow" (none on the Electron, as far as is known) not modelled.
- The tape and disc surveys' failures (§9.1).
