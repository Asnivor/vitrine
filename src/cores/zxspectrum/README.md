# ZX Spectrum core

The Sinclair ZX Spectrum 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion
ZS-256, Timex's TC2048, TC2068 and TS2068, and the 48K clones (Microdigital's TK90X and TK95, the Inves Spectrum+ and
the Didaktik Gama), the Didaktik M and Kompakt, the Hobbit, the ATM Turbos, the Elwro 800 Junior and ICE Felix's HCs: a port of ZXHawk
(BizHawk's Spectrum core, `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/`) onto Vitrine's
shared devices (`src/devices/`). MIT (BizHawk team) for the original; GPL-3.0-or-later for the
changes.

| File | What | ZXHawk origin |
|---|---|---|
| `zx_spectrum.*` | the core: settings, the controller, media slots, memory domains, registers, state | `ZXSpectrum*.cs` |
| `machine/spectrum_base.*` | the machine: CPU and contention (CPUMonitor), frame loop, input poll, resets, ports shared by all models, state | `Machine/SpectrumBase*.cs`, `Machine/CPUMonitor.cs` |
| `machine/models.cpp` | the models' memory maps and port decoding | `Machine/ZXSpectrum16K`, `48K`, `128K`, `128KPlus2`, `128KPlus2a`, `128KPlus3`, `Pentagon128K` |
| `machine/ula.*` | the ULA: render table, contention table, interrupt, floating bus, border cropping, gigascreen blend | `Machine/ULA.cs`, the models' `*.Screen.cs` |
| `machine/timex.*` | Timex's machines: the SCLD's ports, the HOME, DOCK and EXROM banks, the 2068s' AY and joysticks (docs/zxspectrum.md) | new; ported from Fuse's `machines/tc2068.c`, `tc2048.c` and `peripherals/scld.c` (GPL-2.0-or-later) |
| `machine/clones.*` | The 48K clones: the TK90X and TK95, the Inves Spectrum+ with its gate array's bugs, the Didaktik Gama's second 32K and 8255 (docs/zxspectrum.md) | new; ported from ZEsarUX (GPL-3.0-or-later) |
| `machine/didaktik_m.*` | The Didaktik M's T34VG1 gate array and the Kompakt's 8255 | new |
| `machine/hobbit.*` | The Hobbit: its ROM banks, shadow system, extra keys and second screen | new; ported from ajfa's Hobbit driver for MAME (BSD-3-Clause) |
| `machine/atm_turbo.*` | MicroART's ATM Turbo, Turbo 2 and 2+: memory manager, pictures, palette, IDE, the 2+'s keyboard controller | new; the Turbo 2 ported from MAME's `sinclair/atm.cpp` (BSD-3-Clause) |
| `machine/elwro.*` | The Elwro 800 Junior: its ROMs and RAM below &4000, second screen, 74 keys, 8255 and 8251 | new; ported from MAME's `sinclair/elwro800.cpp` (BSD-3-Clause) |
| `machine/hc.*` | ICE Felix's HC-85, HC-90, HC-91 and HC-2000: CP/M's configuration port and memory (docs/zxspectrum.md). The HC-91+ is in `models.cpp` | new; ported from Alex Badea's `machines/hc2000.c` for Fuse (GPL-2.0-or-later) |
| `machine/pevm_byte.*` | The Byte: its synthesizer, correcting PROMs, extra keys and video timing (docs/zxspectrum.md) | new; the synthesizer's and PROMs' places ported from MAME's `sinclair/byte.cpp` (BSD-3-Clause) |
| `machine/leningrad.*` | The Leningrad: its port decoding and waits | new |
| `machine/cobra.*` | The CoBra: its memory maps by the R register, its wide picture and its interrupts (docs/zxspectrum.md) | new; after Alex Badea's `machines/cobra.c` for Fuse (GPL-2.0-or-later) |
| `machine/profi.*` | The Profi: its wide picture, palette, memory, clock and hard disk, and the PC's keyboard | Xpeccy, Karabas-Pro (MIT) |
| `machine/kay.*` | The KAY-1024: its 1 MB, ports and ROM pages | new |
| `hardware/cobra_disk.*` | the CoBra's 8272, two drives and Z80 CTC | new; after `peripherals/cobra_fdc.c` of Alex Badea's Fuse (GPL-2.0-or-later) |
| `hardware/hc_disk.*` | the 8272 and two drives of the HCs' disk interface | new; after `peripherals/if1_fdc.c` of the same (GPL-2.0-or-later) |
| `hardware/timex_dock.*` | `.dck` images of Timex Command Cartridges | new |
| `hardware/input.h` | keyboard matrix, Kempston, Sinclair and Cursor joysticks; the Fuller Box's joystick (port &7F, active low, bits as Fuse's `joystick.c`) | `Hardware/Input/` (Fuller: new) |
| `hardware/datacorder.*` | the tape connection: EAR/MIC, tape noise, auto play/stop | `Hardware/Datacorder/DatacorderDevice.cs` |
| `hardware/disk_controllers.*` | the +3's uPD765, the Pentagon's Beta 128, and the Elwro's uPD765 with two drives | `Hardware/Disk/` |
| `hardware/zxc_cartridge.*` | Paul Farrow's ZXC2, ZXC3 and ZXC4 banked Interface 2 cartridges (docs/zxc-cartridges.md) | new |
| `hardware/mgt_interfaces.*` | MGT's +D and DISCiPLE, the Opus Discovery, and the Didaktik 80 (MDOS, and MDOS 2's board with its WD37C65B) | new |
| `hardware/interface1.*` | Sinclair's Interface 1 and its Microdrives (MDR cartridges) | new; ported from Fuse's `peripherals/if1.c` (GPL-2.0-or-later) |
| `hardware/multiface.*` | Romantic Robot's Multiface One, 128 and 3 (docs/multiface.md) | new; ported from Fuse's `peripherals/multiface.c` (GPL-2.0-or-later) |
| `hardware/currah.*` | Currah's MicroSpeech: its ROM paged at the interrupt, the SP0256-AL2 (docs/currah-microspeech.md) | new; ported from MAME's `bus/spectrum/uspeech.cpp` (BSD-3-Clause) |
| `devices/printer/zx_printer/` | Sinclair's ZX Printer: port &FB (A2 low), Fuse's timing, rows of dots (docs/zx-printer.md) | new; ported from Fuse's `printer.c` (GPL-2.0-or-later) |
| `media/snapshot.*` | `.sna` (48K and 128K), `.z80` (v1, v2, v3; compressed) and `.szx` (zx-state, as Fuse writes it) snapshots | new (ZXHawk loads none) |

**Kept from ZXHawk:**
- the control names, which movies and Lua scripts refer to;
- the SyncSettings values (`machine=ZXSpectrum48` and so on);
- the class structure, so fixes can be carried across in either direction.

ROMs come from the firmware manager. The Amstrad ROMs ship in `firmware/zxspectrum/`; the
Pentagon and TR-DOS ROMs are supplied by the user.

## Differences from ZXHawk

- **Rendering and sound always run.** The machine always renders and always makes its sound, which
  ZXHawk only does with deterministic emulation on. The frame buffer and the sound generators are
  part of the state, so they must not depend on whether the host wanted a picture this frame.
- **One synth for all sound.** The beeper, tape noise and AY add band-limited steps to one
  `StereoSynth` in CPU T-states (see `src/devices/sound/README.md`). ZXHawk instead mixes three
  44.1 kHz buffers, truncated to 882 samples per frame.
- **+2A/+3 paging fix.** In special paging configuration 0, the +2A/+3 now reads bank 2 at &8000.
  ZXHawk read bank 0 there while writing bank 2.
- **More state saved:**
  - the ULA's FLASH counter (ZXHawk lost the flash phase on a load);
  - the Kempston line;
  - edge detection for the tape and power buttons.
- **ZX Interface 2 cartridges** (2026-10-31): an "Interface 2 cartridge" slot (`.rom` or `.bin`, 8K or 16K) on the 16K,
  48K, 128 and +2 (the +2A's and +3's port doesn't let one hold its ROMs off). Its ROM takes the place of the
  machine's (on the 128 of both its ROMs, as the cartridge's ROMCS holds them off; an 8K ROM shows twice), and the
  machine is switched off and on, as putting one in did; taking it out brings the machine's own ROM back the same
  way. Which cartridge is in is in the state (section `media` version 4). The Interface 2's joysticks are Sinclair 1
  and 2, which the joystick settings have already. Not in ZXHawk. **Tested with 110 real ROMs** (the dumps on
  fruitcake.plus.com, local only in `tests/data/local/zx/if2`): Sinclair's ten (G9R-G30R), the eight unreleased
  prototypes, the System Test and +2 Test cartridges, Paul Farrow's RAM and ROM testers and RS232 ROM, the third-party
  ROMs (Clock, Death Star, Globe, Microman, Snakes, Wall) and 81 game conversions; every one starts and draws its own
  screen (`[zx][local]`). As on the real thing, the ROM Tester can only read the cartridge itself on a plain Interface 2
  (which hides both ROMs: "Unknown/Corrupt ROM"). On a ZXC2 board (the setting below), which pages the cartridge out,
  it reads and names the machine's ROM ("UK Spectrum 16K/48K/+ ROM" on a 48K; checked 2026-11-03). The RAM Tester
  pages the 128's banks only on a 128 or +2. Paul Farrow's ZXC2, ZXC3 and ZXC4 banked cartridges are emulated
  (2026-11-03): the sync setting "Interface 2 cartridge board" chooses the board (docs/zxc-cartridges.md). His ZX80, ZX81 and
  TS1500 emulators for the Spectrum 128 (plain 16K ROMs, `zxc/S128_*`) reach their menus and run the machine (the
  ZX81's K cursor checked by hand), tested on a 128 (`[zx][local]`).
- **Locking 7FFD keeps the shadow screen** (2026-10-31): bit 5 only locks the latch, so a write selecting the shadow
  screen and locking in one go (&2F, as the ZX81 cartridge does) leaves bank 7 showing, as in Fuse. ZXHawk dropped
  to bank 5 (logged in the backport log).
- **Cheetah's SpecDrum** (2026-10-31; the setting "SpecDrum", with its volume): an 8-bit DAC written at port &DF,
  the byte a level with &80 the middle (Fuse's), through `devices/sound/dac` into the machine's synth at the cycle it
  is written. A cosmetic setting, as it only makes sound; its level is in the state. Not in ZXHawk.
- **The Covox and the Soundrive** (2026-10-31; the setting "Covox", with its volume): the Russian clones' sample
  DACs, for the Pentagon's MOD players and demos. The Covox is mono at port #FB; the Soundrive is four channels, #0F
  and #1F on the left, #4F and #5F on the right (two stereo DACs, mixed). Cosmetic, as they only make sound; their
  levels are in the state (`ZXMachine` version 6). Any model may have one.
- **TurboSound** (2026-10-31; the sync setting "TurboSound", on the models with their own AY): NedoPC's second AY
  (or YM, as the "Sound chip" setting says). Writing &FF to &FFFD chooses the first chip and &FE the second; the
  ports' other writes and reads reach the chosen one. Both play, panned alike, into the synth; both are in the state
  (`ZXMachine` version 5). Snapshots and the VGM log keep to the first chip. The jukebox plays TurboSound PT3 files
  too (`cores/jukebox`).
- **An AY on the 16K and 48K** (2026-10-31; the sync setting "AY interface"): the Melodik (and the other
  128-compatible add-ons) at the 128's ports &FFFD and &BFFD, at half the CPU clock; or the Fuller Box, its register
  selected and read at &3F and written at &5F, at 1.6375 MHz (Fuse's). The "Sound chip" setting's YM2149F applies to
  it too. Not in ZXHawk.
- **The Fuller Box's joystick** (2026-11-03): the joystick type "Fuller (port &7F)" for any of the three joystick
  settings. Port &7F (the low byte) reads up, down, left, right and fire on bits 0, 1, 2, 3 and 7, active low, the
  rest high (Fuse's `joystick.c` and `fuller.c`). It answers whether or not the Fuller Box's AY is chosen as the "AY
  interface". Not in ZXHawk.
- **The ZX Printer** (2026-11-03; the sync setting "ZX Printer"): on the 16K, 48K, 128 and +2, not with the +D,
  DISCiPLE or Didaktik 80. The printout is a PNG and a recognised text file (emu::Printer's rows of dots).
  See docs/zx-printer.md. Not in ZXHawk.
- **A Kempston mouse** (2026-10-31; the sync setting "Kempston mouse", off by default): its counters at &FBDF
  (X, up to the right) and &FFDF (Y, up as the mouse moves up) and its buttons at &FADF (0 pressed: bit 1 left,
  bit 0 right, bit 2 middle), decoded by the low byte &DF and A8/A10 (Fuse's decode within that byte, kept off the
  Kempston joystick's &1F). The controls "Mouse X"/"Mouse Y" (relative) and "Mouse Left/Right/Middle", bound to the
  host's; a click on the running picture captures the host's mouse for it. The counters are in the state. Not in
  ZXHawk.
- **The +2A's and +3's printer port** (2026-11-01; the sync setting "Printer", off by default): a printer on the
  Centronics port prints to a file through the shared `emu::Printer` service (the GUI's
  `userdata/printer/zxspectrum-<date>-<time>.prn`, `vitrine-cli run --printer FILE`), with the +D's and DISCiPLE's
  printer ports. BUSY reads low at &0FFD (A1, A12-A15 low; Fuse's 0) and the data is written there; ROM 1 &20AC
  toggles &1FFD bit 4 (BANK678) until it is set, so every byte ends with the bit rising, and the next paging write
  clears it: the printer takes the latch as it rises (on a fall, CR was lost to the LF written after it). Without
  a printer the port is unchanged (the floating bus). `tests/centronics_tests.cpp`: `LPRINT "hi"` in +3 BASIC
  prints "hi", CR, LF.
- **The 128's and +2's RS232 printer** (2026-11-01; the same setting): a serial printer
  (`devices/printer/serial_printer`) on the AY's port A. Its DTR reads ready (bit 6 low) and ROM 0 &08AB
  bit-bangs TXD on bit 3, eight data bits and two stop bits at 9600 baud (BAUD's default); the receiver samples
  each bit in its middle from the writes' T-states. The +2A and +3 have it too. The same test prints `LPRINT "hi"`
  from 128 BASIC on the 128 and +2.
- **The 128's extra keys work.** BREAK, EDIT, GRAPH, EXTEND, TRUE/INV VIDEO, CAPS LOCK and the
  punctuation keys are wired as the 128/+2 keyboards wire them. ZXHawk declared these controls but
  only handled DELETE and the cursors.
- **Gigascreen blending survives savestate loads.** The blend's reference frame is restored on load.
- **Snapshots load.** `.sna`, `.z80` and `.szx` files go into a "Snapshot" slot. The snapshot is applied
  over a freshly reset machine, and movies record it as a media event. A 48K snapshot on a
  128K-family model runs with 48 BASIC paged and paging locked.
- **The drive light is held.** It stays lit for a few frames after the disk controller was seen busy,
  so short commands show. ZXHawk sampled it once a frame, which rarely caught a command. The light
  is not part of the state.
- **Debugging and the on-screen keyboard.** The core offers a disassembler, a CPU trace in
  ZXHawk's format, execute hooks for breakpoints, and the keyboard of each model with its legends as
  printed (`hardware/keyboards.*`, from photographs): the 16K/48K's rubber keys with the case's
  coloured legends and block graphics; the Spectrum+ and 128K's black keys with every legend on the
  key; the grey +2's and the black +2A/+3's plain keys. The Keyboard setting (display only) can show
  any of them on any model: a 48K with the Spectrum+ keyboard is the 48K+.
- **Media queues** (docs/media-queue.md). The tape and disk slots each hold a queue of media, as
  ZXHawk's media lists do, but filled after boot: from the media screen, a dropped zip, or
  `--media` repeated. "Insert Next/Previous Tape/Disk" move through the queue, wrapping round. A
  double-sided image on the +3 is two entries, side A and side B, as in ZXHawk. Every disk keeps
  what the machine wrote to it while it is out, and savestates hold the writes of every disk in
  the queue.
- **Disk formats.** As well as DSK/EDSK, TRD, SCL, UDI and FDI, the disk slots take the flux-level
  formats: IPF, CT Raw, HFE, SCP, and KryoFlux or HxC stream dumps (a zip of the track files).

## Not ported (yet)

- **Turbo tape loading.** It is not deterministic; ZXHawk only offers it with determinism off.
- **ZXHawk's SZX export** (loading `.szx` is supported).
- **Tracing, code-data logging and the disassembler service.**
- **Some disk formats:** the copy-protection display, and the flux-level formats (IPF, SCP and so on;
  see the floppy README).

## Verified by hand

- **Pentagon 128** (2026-10-13, with the user's ROMs): boots to its menu, TR-DOS 6.04 lists an
  `.scl` disk and `RUN "F.D.M."` loads 1st Division Manager; `verify-determinism` passes.
- **The Pentagon starts in TR-DOS** (2026-10-31, backlog 11): /RESET sets the Beta interface's DOS flip-flop, so
  power-on and both resets leave TR-DOS paged in (`dos_at_reset()`), as Fuse's Pentagon does; TR-DOS sets itself up
  and goes on to the 128 ROM, reaching the same menu about 20 frames later. Paging stays Fuse's rule (in at &3Dxx
  with the 48 BASIC ROM selected, out on running above &3FFF). Tried with TR-DOS 6.04 (the declared dump, MAME's
  `trd604`), ZEsarUX's 5.03 (`trd503,a`), the Scorpion's 5.03 and MiSTer's 5.04T build: each reaches the menu.
  A clean 5.04T (MAME's `trd504t`, SHA-1 745e9caf...) was not found to download.
- **The magic button** (2026-11-02): "Snapshot Button" on the Pentagon, the Scorpion and a Beta 128. The NMI pages
  TR-DOS in as the CPU takes it (`SpectrumBase::on_nmi`, Fuse's `z80_nmi`); the Scorpion pages in ROM 2, its service
  monitor. See [docs/beta128.md](../../../docs/beta128.md).

## Tests (`tests/zx_tests.cpp`)

- Each Sinclair model boots to its ROM's screen.
- Goldens for the 48K and 128K boot frames.
- Determinism across savestates on the 48K, 128 and +3.
- Snapshots: `.sna`, compressed `.z80` v1, a 128K `.z80` v3 with paging, and `.szx` 48K (a zlib page) and 128K (synthetic images).
- `[local]`: a savestate in the middle of a real tape load continues identically, and refuses a
  session without that tape.
