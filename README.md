<p align="center">
  <img src="branding/vitrine-logo.png" alt="Vitrine" width="520">
</p>

<p align="center">
  <strong>An emulator for over 220 computers, consoles and handhelds, from the Magnavox Odyssey of 1972 to the Amiga 4000.</strong>
</p>

<p align="center">
  <a href="#machines">Machines</a> ·
  <a href="#features">Features</a> ·
  <a href="#the-media-tool">Media tool</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#usage">Usage</a> ·
  <a href="docs/firmware.md">Firmware</a> ·
  <a href="docs/README.md">Documentation</a> ·
  <a href="#licence">Licence</a>
</p>

<p align="center">
  <img src="docs/images/screenshot-zx-spectrum.png" alt="Vitrine running the ZX Spectrum +3, its boot menu on the portable TV bezel" width="800">
</p>

---

Vitrine is a personal project, a cross-platform emulator written in C++20 for the machines I want to
emulate. It started as a native rewrite of parts of [BizHawk](https://github.com/TASEmulators/BizHawk) and now
covers over 220 systems in some 760 models, up to the Amiga 4000, the X68030 and the 486 PC. BizHawk centres
on tool-assisted speedruns and shares its tools between systems. Vitrine gives more room to each machine's own
equipment: its keyboard on screen, the TV or monitor it was used with, its disk drives and its interfaces.

You choose a machine first and then put a tape, disk or cartridge into it. Every system has savestates, rewind,
movies and video dumps.

## Machines

These are some of them. [docs/machines.md](docs/machines.md) lists every machine and model.

| | |
|---|---|
| **British micros** | ZX80, ZX81, ZX Spectrum (16K to +3, and its clones from Brazil to Russia), Spectrum Next, QL; BBC Micro, Master, Electron, Atom, Archimedes, Risc PC; Amstrad CPC, Plus, PCW and NC; Dragon, Oric, SAM Coupé, Jupiter Ace, Memotech MTX, Einstein, Enterprise, Camputers Lynx, NewBrain, Nascom, Apricot, RM 380Z, 480Z and Nimbus |
| **Commodore** | KIM-1, PET and CBM-II, VIC-20, C64, C16 and Plus/4, C128, the C65 prototype and the MEGA65; the Amiga 500 to 4000, CDTV and CD32 |
| **Atari** | 400, 800, XL and XE; ST, STE, Mega, TT030 and Falcon030 |
| **Apple** | Apple 1, Apple II family, Apple III, IIGS, Lisa, Macintosh 128K to Quadra 700 |
| **Tandy, Texas Instruments and other American machines** | TRS-80 Models I to 4P and II, Color Computers, Model 100; TI-99/4A and its relatives; Adam, Osborne, Kaypro, Altair, IMSAI, Sol-20, Heathkit H8 and H89, Compucolor, Victor 9000, DEC Rainbow |
| **PC and its rivals** | IBM PC, XT, PCjr, AT and clones up to the 486, Tandy 1000, Amstrad PC1512 and PC1640; NEC PC-98, FM Towns |
| **Japanese micros** | MSX and MSX2, PC-8001 and PC-8801, PC-6001, FM-7 and FM-11, Sharp MZ, X1 and X68000, Basic Master, SC-3000, M5 |
| **European micros** | Thomson MO and TO, Hector, EXL 100, Alice, Philips P2000, ABC 80 to 1600, Compis, Robotron KC, PMD 85, Galaksija, TVC, Primo |
| **Soviet and Bulgarian machines** | BK, DVK, UKNC, Agat, Vector-06C, Korvet, Radio-86RK, Pravetz, Pyldin |
| **Pocket and portable** | Psion Organiser, Series 3, 3a, 3c, Siena and Workabout, Cambridge Z88, Epson HX-20, PX-4 and PX-8, Sharp PC-1500, Husky, Watara Supervision, Bit Corporation Gamate |
| **Trainers and kits** | MK14, Acorn System 1, AIM 65, SYM-1, COSMAC VIP, ELF II, Micro-Professor, ET-3400 |
| **NEC consoles** | [PC Engine and TurboGrafx-16](docs/pcengine.md), CoreGrafx, Shuttle, SuperGrafx, GT, TurboExpress, LT, CD-ROM², Super CD-ROM² and Duo |
| **Sony consoles** | [PlayStation and PS one](docs/psx.md), including Net Yaroze and debugging stations |
| **Recent designs** | Commander X16, Agon Light, Neo6502, CERBERUS 2080 and 2100, Aquarius+, Gigatron, Uzebox |
| **Early consoles** | Magnavox Odyssey, ITT Odyssee and Overkal; Coleco Telstar and the General Instrument AY-3-8500/8550 home sets: six-game, colour (AY-3-8515) and two-axis |

Each machine's models are chosen from a picker with their photographs, which can be searched by name, maker
or chip ("6502", "SID"). Every core has a determinism test, so a movie recorded on one platform replays
frame for frame on another.

## Features

- **Tapes, disks and other media:**
  - tapes in each system's own formats and as WAV or CSW, played through the machine's own loader on a
    working deck, with fast loading that leaves memory exactly as a real-time load would;
  - **recording to tape** (Record Tape onto a blank tape, saved as CSW) on the cores that have it so far;
  - disk drives at the controller level (the WD177x/179x, uPD765, 8271, Disk II, the 1541/1571/1581 and
    others), with flux images (IPF, SCP, HFE, KryoFlux, MAME's MFI, G64) on nearly every system with a drive, the
    period disk interfaces (+D, DISCiPLE, Opus, Beta 128, EXDOS, Deep Thought, Larken, Mitsumi's Quick Disk...)
    and, if you turn it on, changed disks written back to their files;
  - hard disks, CDs and memory cards, cartridges, snapshots, zip, 7z and RAR archives, and a queue per drive for
    multi-tape and multi-disk games;
  - **media that start by themselves:** open a tape, disk, card or program, and Vitrine picks the machine and
    types whatever is needed to load it ([docs/game-shelf.md](docs/game-shelf.md)).
- **The ZX Spectrum's extras:**
  - **Accuracy:** the Z80 passes the FUSE and Patrik Rak test suites. The ULA's timing, snow and
    Issue 2/3 board differences were checked against Ferranti's own drawings of the chip;
  - **RZX input recordings,** played and recorded, compatible with Fuse, Spectaculator and SPIN;
  - **ULAplus,** the 64-colour palette;
  - **tape to +3 disk:** turns a tape into a disk image that boots on a +3.
- **The jukebox:** music for every sound chip Vitrine has.
  - **Playing:** `.ay` and `.sid` files, tracker modules (ProTracker 2 and 3, Sound Tracker) and VGM logs,
    for the AY-3-8910, SAA 1099, SN76489 and SID, with a screen showing each channel's note and level.
    Each channel can be muted or turned up or down.
  - **Finding music in games:** opens a game's tape, disk or snapshot, plays it on a machine of its own,
    and keeps each tune exactly as it played in the game, saved as `.ay` (Spectrum and CPC) or `.sid`
    (C64).
  - **Playlists and export:** to WAV, FLAC, MP3 or Ogg.
- **States, movies and video:**
  - savestates and rewind;
  - movies (`.vtm`) that replay a session frame for frame on any platform;
  - A/V dumps through ffmpeg, with all of BizHawk's writers and settings, and dumps filmed on the machine's
    own monitor in 4K ([docs/re-shoot.md](docs/re-shoot.md)).
- **Debugging:** a debugger with disassembly and breakpoints, RAM Watch, memory domains for every
  machine, and disk and tape analysis (`vitrine-cli disk-info`).
- **Automation:**
  - Lua 5.4 scripting (BizHawk-style API);
  - a TCP remote-control protocol with a Python client;
  - a headless runner, `vitrine-cli`.
- **The interface:**
  - CRT picture styles and drawn TV and monitor bezels for each machine;
  - each machine's keyboard on screen, in its own rows and colours;
  - tape and disk panels, drive lights and sounds;
  - box art from ZXInfo.

## The media tool

<p align="center">
  <img src="docs/images/screenshot-media-tool.png" alt="The media tool with a Commodore 64 disk and an Amiga disk side by side" width="800">
</p>

Vitrine comes with a tool for the disks, tapes, hard disks and CDs of all these machines. It's in Vitrine
itself (**Media tool** on the start screen or in the Machine menu), a program of its own that runs without the
emulator (`vitrine-media`), and a command line (`vitrine-cli media`).

- **Look inside:** what an image is and how sure that is, and the files on it. It reads over twenty-five
  filing systems, among them Commodore DOS, AmigaDOS, FAT, CP/M, TR-DOS, Acorn's DFS and ADFS, Apple DOS,
  ProDOS, HFS, Atari DOS, TRSDOS, Human68k and RT-11, and the tapes of some forty machines.
- **View files:** BASIC programs as listings, text, pictures and sounds, or the raw bytes.
- **Change images:** add, delete and rename files, with undo; two images side by side, and files dragged from
  one to the other, a Spectrum tape to a +3 disk or a C64 disk to an Amiga's. Every change is read back and
  checked before it's written.
- **Convert:** between formats, plain, flux and tape, after listing exactly what the new format can't hold.
- **Make new ones:** blank disks and tapes formatted as each machine does it, and partitioned PC, Amiga, ST
  and Apple II hard disks.
- **Low-level views:** a disk's tracks and sectors with protections and faults in colour, or drawn as the disk; a hex
  editor; search; a tape's blocks, its wave and what its pulses say.
- **Check and repair:** a damaged filing system, repaired in a copy; two disks compared; a whole folder of
  images checked, converted or unpacked with a report.

```sh
vitrine-media game.adf                                       # open an image, without the emulator
vitrine-cli media list game.d64                              # the files on it
vitrine-cli media extract game.dsk --to files/               # take them all off
vitrine-cli media convert game.adf game.hfe                  # for a Gotek drive; says what would be lost
vitrine-cli media copy tape.tzx --to disk.dsk                # from one machine's medium to another's
```

All of it is described in [docs/media-library.md](docs/media-library.md) and
[docs/vitrine-media.md](docs/vitrine-media.md).

## Getting started

### Build from source

You need CMake 3.28 or later, Ninja, a C++20 compiler (MSVC 2022 or later, GCC 13, Clang 18, Apple Clang 17) and
[vcpkg](https://vcpkg.io) with `VCPKG_ROOT` set. Dependencies install from `vcpkg.json` on the first
configure.

Windows:

```powershell
./scripts/build.ps1 -Preset win-msvc-release       # configure, build and test
./scripts/package.ps1                              # a portable folder and zip, in dist/
```

Linux:

```sh
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release
ctest --preset linux-gcc-release
scripts/package.sh                                 # a portable tree and tar.gz, in dist/
```

macOS, on Apple silicon (vcpkg needs `pkgconf`, which Homebrew has). There is no packaged app yet:

```sh
cmake --preset macos-release
cmake --build --preset macos-release
ctest --preset macos-release
build/macos-release/src/frontend/vitrine
```

The packaged folder runs from anywhere and keeps its settings in a `userdata/` folder beside the
program.

## Usage

```sh
vitrine                                              # choose a machine, then drop media onto it
vitrine-cli run --game "Elite.dsk"                   # find the game's machine and start it
vitrine-cli list-cores                               # the machines and every setting
vitrine-cli run --core zxspectrum --frames 600       # headless
vitrine-cli run --core zxspectrum --script game.lua  # scripted, in lockstep
vitrine-cli verify-determinism --core c64            # save, run, reload and replay: the frames must match
vitrine-cli disk-info game.dsk                       # a disk's tracks, sectors, catalogue and protection
vitrine-cli jukebox rip game.tzx music.ay            # find a game's music and save it as .ay
vitrine-cli jukebox render music.ay --dump out.flac  # play a music file into an audio file
```

Firmware that may be redistributed ships in `firmware/`: the ZX Spectrum's and Amstrad CPC's ROMs (Amstrad
allows emulators to distribute them), the SAM Coupé's ROM, the free Altirra OS and BASIC for the Atari 8-bits,
EmuTOS for the Atari ST, the Open ROMs for the C64 and the MEGA65, C-BIOS for MSX, and the Aquarius+'s boot ROM.
Other machines' ROMs can't be redistributed: drop them onto the launcher, and its firmware screen shows what
each machine needs and what it has found. Every file each machine
can use, required or optional, is listed in [docs/firmware.md](docs/firmware.md). Exporting to anything
but WAV needs [ffmpeg](https://ffmpeg.org) on the PATH.

## Documentation

The documentation index is [docs/README.md](docs/README.md): a document for each machine (its models,
hardware, firmware, tests and open items), the design notes (the jukebox, RZX, the tape-to-disk tool, media
queues, ULAplus, the media library, branding), research (Ferranti's ULA archive, the FDC test suites), the register of
[open items](docs/open-items.md) in the issue tracker, and the decisions log.

## Status

Vitrine is a hobby project in active development. The ZX Spectrum came first. Each machine's
document says what works and what is still open.

## Licence

Vitrine is free software under the [GNU General Public License, version 3 or later](LICENSE).
Third-party code and assets, and their licences, are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

The icon and logo are Vitrine's own (`branding/`).

Vitrine builds on [BizHawk](https://github.com/TASEmulators/BizHawk)'s emulation cores and designs.
