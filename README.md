<p align="center">
  <img src="branding/vitrine-logo.png" alt="Vitrine" width="520">
</p>

<p align="center">
  <strong>A passion project: the computers I want to emulate, with the extras each one deserves.</strong>
</p>

<p align="center">
  <a href="#features">Features</a> ·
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

Vitrine is a personal project: a cross-platform, multi-system emulator written in C++20, and a home
for the computers I want to implement. It began from [BizHawk](https://github.com/TASEmulators/BizHawk)'s
emulation, re-implemented natively, and now runs over thirty 8-bit computers. BizHawk centres on
tool-assisted speedrunning, with tooling shared across its systems; Vitrine instead has room for what's
particular to each machine: its own keyboard on screen, the TV or monitor it was plugged into, its disk
drives and interfaces, and the tools its owners would have wanted.

You choose a machine, then put media into it, as with the real thing. Savestates, rewind, movies
and A/V dumps come with every system.

## Machines

| Maker | Machines |
|---|---|
| Acorn | Atom (and its disk pack), Electron, BBC Micro (A, B, B+, Master 128, Master Compact, Olivetti PC 128 S) |
| Amstrad | CPC 464, 664 and 6128, the 464 Plus, 6128 Plus and GX4000; PCW 8256, 8512, 9512, 9256 and 9512+; PcW16 |
| Apple | Apple II, II+, IIe, enhanced IIe and IIc |
| Atari | 400, 800, 600XL, 800XL, 1200XL, 65XE, 130XE, 800XE and XEGS |
| Camputers | Lynx 48K, 96K and 128K |
| Commodore | PET 2001 to 8296, SuperPET, VIC-20, C64 (PAL, NTSC, C64C, SX-64, C64GS), C16, C116 and Plus/4, C128 and C128D, C65 (the prototype) |
| Dragon Data and Tandy | Dragon 32 and 64; TRS-80 Color Computer and CoCo 3 |
| Electronics Australia | DREAM 6800 |
| EACA | Colour Genie EG2000 (European and New Zealand) |
| Enterprise | Enterprise 64 and 128 |
| Epson | QX-10 and QX-16 |
| Exidy | Sorcerer and Sorcerer II |
| Jupiter Cantab | Jupiter Ace, with its RAM packs |
| Kaypro | Kaypro II, 4, 10 and 2X |
| Bit Corporation | Bit 90 |
| Elektronmash, NPO Mikroprotsessor (Kiev) | Poisk, Elektronika MS 1502 |
| Frank van den Hoef | Aquarius+ and Aquarius+ Mini |
| Mattel | Aquarius and Aquarius II |
| Memotech | MTX500, MTX512 and RS128 |
| MSX | MSX (European, US and Japanese) and MSX2 machines (Philips NMS 8245, Sony HB-F1XD and HB-F1XV, Panasonic FS-A1 and FS-A1WX), and C-BIOS |
| Olivetti | M20, with or without its 8086 card |
| Osborne | Osborne 1, Executive, Vixen |
| Oric | Oric-1, Atmos and the Pravetz 8D |
| SAM | SAM Coupé (256K, 512K and the Elite) |
| Digital | Rainbow 100, Rainbow 100-B, Rainbow 190 |
| Southwest Technical Products | SWTPC 6800 |
| MITS | Altair 680b |
| North Star | Horizon |
| Texas Instruments | Compact Computer 40 (CC-40) |
| Texas Instruments | TI-74 BASICALC, TI-95 PROCALC |
| Uzebox | Alec Bourque’s ATmega644 games console |
| Gigatron | Gigatron TTL microcomputer |
| Cromemco | Single Card Computers: MCB-216, CB-308 |
| PolyMorphic Systems | Poly-88 |
| Heathkit | ET-3400, ET-3400A (trainers) |
| Mikroelektronika | Pyldin-601, Pyldin-601A |
| Sanyo | MBC-550, MBC-555, MBC-555-2, MBC-555-3 |
| Sharp | MZ-80K, MZ-80A and MZ-700; the PC-1500 pocket computer |
| Sinclair, Timex and clones | ZX80, ZX81 (and the Timex TS1000 and TS1500), ZX Spectrum 16K, 48K, 128K, +2, +2A and +3, Pentagon 128, Scorpion ZS-256 |
| Sord | M5 |
| Spectravideo | SVI-318 and SVI-328 |
| Tandy | TRS-80 Model I (Level I and II) and Model III |
| Tatung | Einstein TC-01 |
| Telcon | Zorba |
| Bondwell | Bondwell 2, 12, 14 |
| Otrona | Attache |
| Visual Technology | Visual 1050 |
| LSI Computers | Octopus |
| NedoPC | ZX Evolution with the TS-Configuration |
| Ampro | Little Board and Little Board/Plus |
| Iskra Delta | Partner WF/G and 2F/G |
| Regnecentralen | RC702 Piccolo (5.25- and 8-inch), RC703 |
| Texas Instruments | TI-99/4A (and the QI) |
| Thomson | TO7, TO7/70, MO5 and MO5E |
| VTech and Dick Smith | Laser 110, 200, 210 and 310, VZ-200 |

Each machine's models are chosen from a picker with their photographs. Every core has a determinism
test, so a movie recorded on one platform replays frame for frame on another.

## Features

- **Media, as the machines had it:**
  - tapes in each system's own formats and as WAV or CSW, played through the machine's own loader on a
    working deck, with fast loading that leaves memory exactly as a real-time load would;
  - **recording to tape** (Record Tape onto a blank tape, saved as CSW) on the cores that have it so far;
  - disk drives at the controller level (the WD177x/179x, uPD765, 8271, Disk II, the 1541/1571/1581 and
    others), with flux images (IPF, SCP, HFE, KryoFlux, G64) where the system used them, the
    period disk interfaces (+D, DISCiPLE, Opus, Beta 128, EXDOS, Deep Thought, Larken, Mitsumi's Quick Disk...)
    and, if you turn it on, changed disks written back to their files;
  - cartridges, snapshots, zip archives, and a queue per drive for multi-tape and multi-disk games.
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
- **Exact reproduction:**
  - savestates and rewind;
  - movies (`.vtm`) that replay a session frame for frame on any platform;
  - A/V dumps through ffmpeg.
- **For tinkering:** a debugger with disassembly and breakpoints, RAM Watch, memory domains for every
  machine, and disk and tape analysis (`vitrine-cli disk-info`).
- **Automation:**
  - Lua 5.4 scripting (BizHawk-style API);
  - a TCP remote-control protocol with a Python client;
  - a headless runner, `vitrine-cli`.
- **A polished interface:**
  - CRT picture styles and drawn TV and monitor bezels for each machine;
  - each machine's keyboard on screen, in its own rows and colours;
  - tape and disk panels, drive lights and sounds;
  - box art from ZXInfo.

## Getting started

### Build from source

You need CMake 3.28 or later, Ninja, a C++20 compiler (MSVC 2022 or later, GCC 13, Clang 18) and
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

The packaged folder runs from anywhere and keeps its settings in a `userdata/` folder beside the
program.

## Usage

```sh
vitrine                                              # choose a machine, then drop media onto it
vitrine-cli list-cores                               # the machines and every setting
vitrine-cli run --core zxspectrum --frames 600       # headless
vitrine-cli run --core zxspectrum --script game.lua  # scripted, in lockstep
vitrine-cli verify-determinism --core c64            # save, run, reload and replay: the frames must match
vitrine-cli disk-info game.dsk                       # a disk's tracks, sectors, catalogue and protection
vitrine-cli jukebox rip game.tzx music.ay            # find a game's music and save it as .ay
vitrine-cli jukebox render music.ay --dump out.flac  # play a music file into an audio file
```

Firmware that may be redistributed ships in `firmware/`: the ZX Spectrum's and Amstrad CPC's ROMs (Amstrad
allows emulators to distribute them), the SAM Coupé's ROM, the free Altirra OS and BASIC for the Atari, the
Open ROMs for the C64, and C-BIOS for MSX. Other machines' ROMs can't be redistributed: drop them onto the
launcher, and its firmware screen shows what each machine needs and what it has found. Every file each machine
can use, required or optional, is listed in [docs/firmware.md](docs/firmware.md). Exporting to anything
but WAV needs [ffmpeg](https://ffmpeg.org) on the PATH.

## Documentation

The documentation index is [docs/README.md](docs/README.md): a document for each machine (its models,
hardware, firmware, tests and open items), the design notes (the jukebox, RZX, the tape-to-disk tool, media
queues, ULAplus, branding), research (Ferranti's ULA archive, the FDC test suites), the register of
[open items](docs/open-items.md) across the cores, and the decisions log.

## Status

Vitrine is a hobby project in active development, built around the machines I want to emulate. The ZX
Spectrum came first, and the rest followed; each machine's document says what works and what is still open.

## Licence

Vitrine is free software under the [GNU General Public License, version 3 or later](LICENSE).
Third-party code and assets, and their licences, are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

The icon and logo are Vitrine's own (`branding/`).

Vitrine builds on [BizHawk](https://github.com/TASEmulators/BizHawk)'s emulation cores and designs.
