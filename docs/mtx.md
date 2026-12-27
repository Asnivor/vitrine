# Memotech MTX

The Memotech MTX500, MTX512 and RS128: core id `mtx`. Vitrine's own core, with two new shared devices,
the **Z80 CTC** (`src/devices/io/z80ctc`) and the **TMS9918A family** (`src/devices/video/tms9918`).

## 1. Status

Built (2026-12-11, overnight):
- All three models boot their ROMs (local) to MTX BASIC's "Ready"; BASIC runs what is typed.
- The Z80 at 4 MHz in IM 2 through the CTC's daisy chain (the CTC is the machine's only interrupt source),
  RETI seen on the bus. The TMS9929A on its own 10.6875 MHz crystal (frames of 342 x 313 dots, 49.92 Hz),
  drawn a column at a time with the borders, its interrupt counted by CTC channel 0, its VRAM accesses at its
  own access slots.
- The memory map (port 0) for 32K to 512K, ROM and CP/M modes, the ROM board's subpages.
- The SN76489A through the port 6 latch and the port 3 strobe; the floating bus port 3 reads.
- The keyboard (8 x 10 matrix, its own legends), the country links, both joystick ports, the reset keys.
- Tapes: .MTX files played as a stream (MEMU's way: each record with its leader as the motor starts), through
  the ROM's own CTC-timed loader; loader acceleration (on by default: a 30-second load in about 3 seconds of
  frames) and flash loading (off by default); WAV, CSW and TZX recordings on the deck; the motor (port &1F);
  SAVE onto a blank tape (kept as a CSW), which LOADs back.
- .RUN programs (put in once BASIC has started, as MEMU does); a ROM board in ROM slot 2 (8K or subpaged).
- The SDX disk system: the WD1793-family FDC at &10-&14 (the shared `Wd1772` as a WD1793, at the drive's own speed), two 5.25" 80-track drives,
  .mfloppy (type 07 and 03) and extended DSK images, written disks kept as .mfloppy; MTX BASIC's USER commands
  (its ROM in slot 5). CP/M: the CP/M boot ROM in slot 4 boots CP/M 2.2 from drive A onto the 80-column board
  (2K + 2K of RAM, its 6845, MEMU's drawing of the character PROM or a dump), shown on its own monitor.
- The CFX (Martin Allcorn's CompactFlash interface: an 82C55 at &6C-&6F onto the shared ATA device, its ROM in
  slots 4 and 5): `disk_system=CFX` with a card image (raw or HDF) in the CompactFlash slot; its USER commands
  list and load the card's files. The Silicon Disc (&50-&53, 512K or 8M, empty at power-on).
- The printer port (status and strobe) to a file.
- The RS128's RS232 board: a Z80 DART (new shared device `src/devices/io/z80dart`) at &0C-&0F, after the CTC on
  the daisy chain, its channels clocked by CTC channels 1 and 2.
- The jukebox rips an MTX game's music as a VGM log (`vitrine-cli jukebox rip game.mtx out.vgz`).
- Debug services: memory domains (RAM, the system bus, VRAM, the three ROMs), registers (with the IOBYTE),
  disassembly, tracing, exec/step/port/RAM hooks; drive activity and disk information with the SDX.
- The launcher: maker "Memotech", photographs of the MTX500 and MTX512 (the RS128 shares the MTX512's case).
  No box art: libretro has no Memotech thumbnail set.

A survey of GameBase's 96 .MTX games (flash-loaded, the picture after 14 seconds): every one loads; about 80
reach their title or game, the rest stop at "Ready" (BASIC programs that are RUN by hand, or loaders that ask
for the next file) or need their second part. Duckybod is "MTX500 only" and runs on the MTX500 model. The
four .RUN programs (Pac-Man, SMG, Toado, Murder) run.

Open: see §10.

## 2. The machines

| Model | RAM | Notes |
|---|---|---|
| MTX500 | 32K | (1983) 32K of RAM at &8000-&FFFF in ROM mode; MTX512 board, the I2H4L link high |
| MTX512 | 64K | (1983) the usual machine |
| RS128 | 128K | (1984) an MTX512 board with 128K and the RS232 board (a Z80 DART at &0C-&0F, on the daisy chain after the CTC) |

All have the same ROMs (8K OS, 8K BASIC as ROM 0, 8K ASSEM as ROM 1), a Z80A at 4 MHz, a TMS9929A with 16K
of VRAM, an SN76489A, a Z80 CTC, a cassette interface, a Centronics printer port, two joystick ports and the
same aluminium case and keyboard. Memory expansion boards took the machines to 512K (Memotech's own and
others'), paged by the same port.

Peripherals (later work, §10): the FDX (Memotech's floppy and CP/M system: its own box with 8" or 5.25"
drives, an FD1791 at &40-&47, and the 80-column board at &30-&39), the SDX (a floppy controller on the
expansion connector: a WD2793/MB8877 at &10-&14 with its ROM in ROM slot 3), the CFX (CompactFlash), and the
HRX/MFX boards.

## 3. The hardware, as emulated

### Clocks and the frame
- CPU: 4 MHz (its own crystal). VDP: 10.6875 MHz / 2 = 5.34375 MHz dots, 342 to a line, 313 lines: a frame is
  107,046 dots, 80,126.7 CPU cycles (171 dots for every 128 cycles: the core counts the frame in dots and the
  CPU runs to the frame's last dot). 49.92 Hz.
- No wait states: the VDP is on I/O ports, the RAM is not shared with the video.

### Ports (MAME's `mtx_io`, MEMU's `InZ80`/`OutZ80`, the service manual)
| Port | Write | Read |
|---|---|---|
| &00 | IOBYTE: RAM page (0-3), ROM (4-6), CP/M mode (7) | printer strobe (raised) |
| &01 | VDP data | VDP data |
| &02 | VDP control | VDP status |
| &03 | cassette out (bit 0) | the SN76489A's strobe; nothing drives the bus (the last byte on it is read) |
| &04 | printer data | printer status (BUSY, /ERROR, PE, SLCT); the strobe falls and the byte goes |
| &05 | keyboard drive (rows, active low) | keyboard columns 0-7 |
| &06 | the sound latch | keyboard columns 8-9; bits 2-3 the country links |
| &08-&0B | CTC | CTC |
| &0C-&0F | (RS128) DART | (RS128) DART |
| &1F | cassette motor: &AA on, &55 off | |

### The memory map (port 0)
ROM mode (bit 7 clear): &0000-&1FFF the OS ROM (a write there sets the ROM board's subpage), &2000-&3FFF ROM
R (bits 4-6: 0 BASIC, 1 ASSEM, 2 the ROM board, 3 the SDX...), &4000-&7FFF and &8000-&BFFF RAM page P (bits 0-3)
as 16K blocks 2P+2 and 2P+1. CP/M mode (bit 7 set): blocks 3, 2, 1 (page 0) or 3P+1, 3P+2, 3P+3 at
&0000-&BFFF. &C000-&FFFF is always block 0. A block not fitted reads &FF and ignores writes. (The Operators
Manual's rules, as MEMU implements them.)

### Interrupts: the CTC
The CTC (vector &F0, I = &FF, IM 2) is the only interrupt source:
- channel 0: CLK/TRG is the VDP's /INT (a frame interrupt counted when a program uses counter mode). MTX
  BASIC runs it as a timer, prescaler 256, constant 125: a 125 Hz interrupt (keyboard, sound, the clock).
- channels 1 and 2: CLK/TRG is 4 MHz / 13 (the DART's baud clock). The tape's SAVE times its output with
  channel 1 in counter mode on it.
- channel 3: CLK/TRG pulses at each edge of the cassette input (the tape's LOAD counts them, constant 1).
RETI is seen as the CPU fetches ED 4D (the daisy chain's way).

### The cassette
The ROM's own code (OS ROM &0A57-&0B3F) was read for the format: every interrupt period P (CTC channel 1, 13 x 64
= 832 cycles at the ROM's default speed) the output may change; a record is 1500 cycles of P low and P high,
the leader's last high half a period longer, 3P low, then the bytes, least significant bit first, each bit P
high and P low (0) or 2P and 2P (1). The loader (interrupt-driven: the handler only flips the carry) needs 256
short half-cycles, then times every half until a long one (the leader's long last half), then times one half of
each bit against 80 passes of its 14-cycle loop. While loading, each edge toggles the SN76489's tone 1 volume
(the loading noise). The motor (port &1F) runs only while a record is read or written.

A **.MTX file** (MEMU's and MAME's) is what SAVE wrote, its records joined, the name record cut to the 18 bytes
LOAD reads (SAVE writes 20). LOAD works out each record's length as it goes (the name, the system variables, the
program, then the variables page by page), so the file can't be cut into records beforehand. It plays as MEMU
plays it: each time the motor starts, a record begins (a leader, the sync) with the next byte not yet read
(`mtx::MtxTapeStream`). Flash loading takes the bytes straight from the file at the ROM's record reader (&0AAE).

### Video: the TMS9929A
See `src/devices/video/tms9918/README.md`: all four modes and the mixed ones, sprites with their limits and
flags, the frame flag's moment, the CPU's VRAM accesses at the chip's access slots (a program writing faster than
the chip allows loses bytes: "Real" timing, the default; "Ideal" serves them at once), the palettes.

### Sound: the SN76489A
The byte written to port 6 is latched; reading port 3 strobes it into the chip (MAME's wiring; MEMU writes the
chip at port 6 directly). The chip runs on the 4 MHz clock / 16. The SN76489A's noise register is the
SN76489's with its output two stages on (MAME), the same sequence: the shared SN76489 device as the BBC's.

### Keyboard and joysticks
The 8 x 10 matrix (MAME's input map, MEMU's kbd2.c): port 5 drives the rows, columns 0-7 read at port 5 and 8-9
at port 6 bits 0-1. The two blank keys either side of the space bar are the reset: both together reset the CPU,
the CTC and the memory map. The right joystick port reads as the cursor keys and HOME (fire) in column 7 of rows
2-6; the left one in row 7 (left 0, right 1, up 2, down 3, fire 8).

## 4. References and their licences

| Reference | Licence | Use |
|---|---|---|
| MTX500/512 Service Manual (archive.org) | (documentation) | the hardware, the ports |
| MEMU (github.com/Memotech-Bill/MEMU), Andy Key and Bill Brendling | public domain (Unlicense) for MEMU's own code; its Z80 (Marat Fayzullin) is not | read for behaviour (memory, keyboard, tape stream, printer, floating bus); its palette |
| MAME `src/mame/memotech/mtx*.cpp`, `src/devices/bus/mtx/*` | BSD-3-Clause | ports, keyboard matrix, SDX/CFX |
| MAME `tms9928a.cpp`, `z80ctc.cpp` | BSD-3-Clause | the VDP's undocumented modes; the CTC's corner cases |
| openMSX `VDPAccessSlots.cc` | GPL | the measured TMS9918 access slots (data only) |
| TI TMS9918A/28A/29A data manual; Zilog Z80 CTC manual | (documentation) | the chips |

## 5. Firmware (local only, `tests/data/local/firmware/mtx`)

| Id | What | SHA-1 | Source |
|---|---|---|---|
| `mtx.os` | OS ROM (mtx1a.9h, UK) | 3804503a58f0bcdea96bb6488833782ebd03976d | TOSEC "Memotech MTX - Firmware" (archive.org `pack-roms-memotech-mtx`) |
| `mtx.basic` | BASIC ROM, ROM 0 (mtx1b.8h) | c49782a82a7f068c1195cd967882ba9edd546eaf | the same |
| `mtx.assem` | ASSEM ROM, ROM 1 (mtx1c.10h) | d1882c4ea61a68b1715bd634ded5603e18a99c5f | the same |

| `mtx.sdx` | SDX ROM, type 07 (MEMU's) | 96482bf5ef318d45aa7d329c6cfb27306c817f94 | MEMU's `run_time/roms/sdx-type07.rom` |
| `mtx.cpm` | CP/M boot ROM, type 07 (MEMU's) | 1f2b9aa2178c937a357fc28b31a617ad47c8fee0 | MEMU's `boot-type07.rom` |
| `mtx.fdx` | FDX boot PROM, FDX01-V03 6/4/84 (checksum C91E); FDX02-V03 (E435) also known | 0e83561dec5cdd6ca51d6b0854e29b4adeb545d8 | primrosebank.net's MTX ROMs page (`mtx512roms.htm`: `FDX_CPM_C91E.zip`, `FDX_CPM_E435.zip`) |
| `mtx.fdxbas` | The single-drive FDX's BASIC ROM, checksum 7E63 (16K: two 8K builds three bytes apart; the first goes in slot 5) | e631ae09828ee61a46698548dee109bf8be06029 | primrosebank's ROMs page (`FDXsingle.zip`) |
| `mtx.cfx` | CFX ROM (MEMU's) | 704c67929ba44e878662db51cd34d49dd5c1d3be | MEMU's `CFX.rom` |
| `mtx.80col` | 80-column board's character PROMs (optional): primrosebank's 8K dump of both, the graphics PROM then the alpha (checksum 0743); MAME's 4K alpha (80z_7a) also known | ff94cd006de82ec501647eb0bcc2fe36ec1b03bb | primrosebank's ROMs page (`80char_0743.zip`, Intel HEX: converted to an 8K binary); without it MEMU's drawing (public domain) |

MAME's dumps of the SDX and CP/M ROMs (sdxbas07, sdxbas03, sdxcpm07) and of the CFX (several builds) are
declared too. So are primrosebank's (`mtx512roms.htm`):
- the German MTX500's OS and BASIC (MTX2A, MTX2B; accepted, the UK ones preferred);
- Memotech's own SDX BASIC type 07 (checksum 1F97; MEMU's has Andy Key's fixes);
- the SDX CP/M ROM (98E7, the same as sdxcpm07).

Kept locally as ROM-board software rather than firmware: NewWord, HiSoft Pascal 1.4 and the Node Ring ROM. The
Video Wall's ROMs (Reflex, DDFS) are password-protected on the site. Media: TOSEC's "Memotech MTX" pack and GameBase MTX 2013 (archive.org), MEMU's sample tapes and
disks, the BAS games disk (archive.org `bas-games-disk-sdx-fdx-type-07`) and the CFX sample card
(`instructions_202403`), all in `tests/data/local/mtx`.

## 6. Controls

The keys by their legends ("Key RET", "Key EOL", "Key BRK", "Key Line Feed", "Key Alpha Lock", "Key F1".."Key
F8"...), "P1 Up/Down/Left/Right/Button" (the right port), "P2 ..." (the left port), the tape's controls, "Reset"
(the two reset keys) and "Power". Default bindings: the PC's keyboard by position, the editing pad on the PC's
keypad and its editing keys and arrows; F1-F8 unbound (the host's hotkeys).

## 7. Settings

Sync: `model` (MTX500, MTX512, RS128), `ram` (32K-512K, per model), `country`, `joysticks`, `vdp_timing`
(Real, Ideal), `disk_system` (SDX by default: BASIC starts as without it, and the drives are there for USER DIR, USER LOAD and the rest; None when its ROM is missing; None, SDX with CP/M and the 80-column board, FDX, FDX without CP/M, CFX), `disk_drives` (1, 2),
`silicon_disc` (None, 512K, 8M),
`auto_tape`, `accelerate_loaders`, `flash_load`, `printer`. Cosmetic: `screen` (Auto, TV, the 80-column
monitor), `signal` (Clean, or PAL composite: the TMS9929A's Y, R-Y and B-Y levels on the subcarrier through the
shared `tv_decoder`, as a TV shows the MTX's RF), `palette` (the data manual's, MEMU's, black and white), the
sound's volume and each channel's level.

## 8. Media

| Slot | Extensions |
|---|---|
| Tape | `.mtx` (a stream), `.wav`, `.csw`, `.tzx` |
| Drive A, Drive B (with a disk system) | `.mfloppy`, `.mfl`, `.img` (the same raw layout), `.dsk` (extended DSK) |
| ROM board (slot 2) | `.rom`, `.bin` (8K, or a multiple of 8K: subpages chosen by writes to &0000-&1FFF) |
| Program | `.run` (a 4-byte header, the address and the length, then the code) |
| CompactFlash (with the CFX) | `.img`, `.bin`, `.cf` (raw), `.hdf` |

## 9. Tests

`src/cores/mtx/tests/mtx_tests.cpp` (`[mtx]`, 10 cases; the ROMs and media local): every model boots to Ready;
BASIC; a run is deterministic and a savestate halfway replays it; Kilopede loads in real time (about 1,350
frames), accelerated (under 400) and flash-loaded (a few); SAVE to a blank tape LOADs back on another machine;
the SDX reads a disk's catalogue; CP/M boots onto the 80-column board and a state there replays; a .RUN program
runs. A hidden survey (`[.mtxgames]`, with `VITRINE_MTX_OUT`) loads every GameBase game and keeps its picture.
The devices' own: `[z80ctc]` (10 cases), `[tms9918]` (11 cases), `[z80dart]` (3 cases).

## 10. Open items

- **The FDX: done, with these left.**
  - **Booting a type 07 disk.** The FDX01-V03 PROM boots type 03 (40-track) disks ("Boot B03"). A type 07 disk
    stops after the BIOS's sign-on, as it would on the machine, unless ZMON's `B<d>07` is typed. Two ways on:
    the monitor reached from the GUI, or a type 07 PROM if one turns up.
  - **The 80-column character PROMs: done.** primrosebank's `80char_0743.hex` holds both of the board's PROMs.
    - Its first 4K is the graphics PROM (MAME: NO_DUMP). It matches the 2 x 4 blocks worked out from the code,
      to the bit, in every glyph's ten rows.
    - Its second 4K is the alpha PROM: 32 symbols, ASCII, line drawing, and an alternate set with £, ½, ¼ and
      arrows.
    - It differs from MEMU's drawing (made from a printed scan) in 26 glyphs, and from MAME's 80z_7a by its
      hash, which can't be compared without that file.
    - `Crt80::set_font` takes either the 8K dump or a 4K alpha-only dump.
  - **Writing by DMA** has only run under the PROM's own boot. Formatting and CP/M saves on the FDX are untried.
  - **8" drives** (configs 10-13) aren't emulated: the 8" chain's READY stays low.
- The RS128's serial ports go nowhere yet: the DART sends into the void and nothing arrives (a host serial
  link or a file could be wired to it).
- The Silicon Disc's other three drives (&54-&5F): one is fitted.
- The CFX-II and the MFX/HRX boards; the CFX's CP/M (its ROM's own start is reached; CP/M from the card not
  yet tried).
- Writing a recorded tape back as a .MTX (it is kept as a CSW, which every MTX emulator reads as audio).
- The TMS9918's 4K/16K address remapping (register 1 bit 7) and external video.
- VDP test programs written for the MTX (none found; the device's tests stand in).
- Box art (no libretro set).

## 11. Decisions

- **.MTX tapes play as a stream** (MEMU's way), not as a deck's fixed records: LOAD works out each record's
  length from what it has read, so the file can't be cut beforehand; each motor start begins a record at the
  next unread byte.
- **CP/M on the SDX's hardware** (`disk_system=CPM`, as MEMU does it): the SDX's controller, its CP/M boot ROM
  and the 80-column board.
- **The FDX as it was** (`disk_system=FDX`, 2026-12-12): the FDCX1 board as Memotech's *MTX-FDX Technical
  Manual* describes it, run by the FDX's own boot PROM (primrosebank's dumps).
  - The FD1791 sits at &40-&43, the status/control byte at &44, DRIVE SELECT CHANGE at &45, and the DMA
    address at &46/&47.
  - Data moves by DMA into the memory the CPU sees, a byte whenever the 1791 raises DRQ.
  - Its READY bits follow the PROM, not the manual: bit 7 for the 5.25" chain.
  - It shares the drives and the controller with the SDX (`mtx::Sdx`, `Wiring::Fdcx1`).
  - The board inverts the 1791's data bus: the PROM writes the plain command values (&80, &D0).
- **The SDX's ROM in slot 5** (MEMU's), with the CP/M boot ROM in slot 4; MAME puts the SDX's in slot 3 (the ROM
  finds its own slot, so either works).
- **"Real" VDP access timing by default**: the survey's pictures (every GameBase game, 14 seconds after loading)
  are identical with Real and Ideal timing: MTX software keeps to the chip's access windows, as Memotech told
  its programmers to.
