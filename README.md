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
  <a href="docs/README.md">Documentation</a> ·
  <a href="#licence">Licence</a>
</p>

<p align="center">
  <img src="docs/images/screenshot-zx-spectrum.png" alt="Vitrine running the ZX Spectrum +3, its boot menu on the portable TV bezel" width="800">
</p>

---

Vitrine is a personal project: a cross-platform, multi-system emulator written in C++20, and a home
for the computers I want to implement. It builds on [BizHawk](https://github.com/TASEmulators/BizHawk)'s
emulation, re-implemented natively. BizHawk centres on tool-assisted speedrunning, with tooling
shared across its systems; Vitrine instead has room for what's particular to each machine. For the ZX Spectrum, that means things like:

- a tape-to-+3-disk converter;
- RZX recording and playback;
- a live tape and disk view;
- the machine's own keyboard on screen;
- the TV it was plugged into.

You choose a machine, then put media into it, as with the real thing. Savestates, rewind, movies
and A/V dumps come with every system.

## Features

- **ZX Spectrum:** the 16K, 48K, 128K, +2, +2A and +3, the Pentagon 128 and the Scorpion ZS-256,
  each chosen from a picker with its photograph.
  - **Accuracy:** the Z80 passes the FUSE and Patrik Rak test suites. The ULA's timing, snow and
    Issue 2/3 board differences were checked against Ferranti's own drawings of the chip.
  - **Media:**
    - tapes (TZX, TAP, PZX, CSW, WAV) on a working datacorder, with fast loading that every loader
      survives;
    - +3 and TR-DOS disks (DSK, TRD, SCL, UDI, FDI), including IPF, SCP, HFE and KryoFlux flux
      images;
    - snapshots (SNA, Z80, SZX);
    - zip archives, and a queue per drive for multi-tape and multi-disk games.
  - **RZX input recordings,** played and recorded, compatible with Fuse, Spectaculator and SPIN.
  - **ULAplus,** the 64-colour palette, for the games and demos written for it.
  - **Tape to +3 disk:** turns a tape into a disk image that boots on a +3.
- **The jukebox:** Spectrum and Amstrad CPC music.
  - **Playing:** plays `.ay` files and tracker modules: ProTracker 3 (`.pt3`, also from Vortex
    Tracker II), ProTracker 2 (`.pt2`) and compiled Sound Tracker (`.stc`), with a screen showing each AY channel's note and level. Each channel, and the beeper, can be
    muted or turned up or down.
  - **Finding music in games:** opens a game's tape, disk or snapshot and finds the music in it.
    Vitrine plays the game on a Spectrum of its own, listens for the music, and keeps each tune
    that plays back exactly as it did in the game. That covers AY music from the interrupt or the
    main loop, and beeper music too. A two-sided tape is played through side by side, each side is
    also scanned alone, and a tune found twice is kept once.
  - **Saving:** found tunes are saved as `.ay` files that play in any `.ay` player.
  - **Playlists:** songs from any files, saved as one `.ay` or exported as one recording.
  - **Export:** to WAV, FLAC, MP3 or Ogg.
- **Exact reproduction:**
  - savestates and rewind;
  - movies that replay a session frame for frame on any platform;
  - A/V dumps through ffmpeg.
- **Automation:**
  - Lua 5.4 scripting (BizHawk-style API);
  - a TCP remote-control protocol with a Python client;
  - a headless runner, `vitrine-cli`.
- **A polished interface:**
  - CRT picture styles and drawn TV and monitor bezels;
  - an on-screen keyboard;
  - tape and disk panels;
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
vitrine-cli jukebox rip game.tzx music.ay            # find a game's music and save it as .ay
vitrine-cli jukebox render music.ay --dump out.flac  # play a music file into an audio file
```

The ZX Spectrum's ROMs, which Amstrad allows emulators to distribute, ship in `firmware/`. ROMs that
can't be redistributed (the Pentagon 128's, the Scorpion ZS-256's) can be dropped onto the launcher.
Exporting to anything but WAV needs [ffmpeg](https://ffmpeg.org) on the PATH.

## Documentation

The documentation index is [docs/README.md](docs/README.md). It covers the implementation plan,
the design notes (the jukebox, RZX, the tape-to-disk tool, media queues, ULAplus, branding),
research (Ferranti's ULA archive, the FDC test suites), and the decisions log.

## Status

Vitrine is a hobby project in active development, built around the machines I want to emulate. The
ZX Spectrum is the first; the Amstrad CPC comes next.

## Licence

Vitrine is free software under the [GNU General Public License, version 3 or later](LICENSE).
Third-party code and assets, and their licences, are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

The icon and logo are Vitrine's own (`branding/`). The wordmark is set in
[Inter](https://rsms.me/inter/), under the SIL Open Font License.

Vitrine builds on [BizHawk](https://github.com/TASEmulators/BizHawk)'s emulation cores and designs.
