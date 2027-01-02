<p align="center">
  <img src="branding/vitrine-logo.png" alt="Vitrine" width="520">
</p>

<p align="center">
  <strong>An emulator for over 1,300 computers, consoles and handhelds, the oldest from 1972</strong>
</p>

<p align="center">
  <a href="https://vitrine-emulator.net"><strong>vitrine-emulator.net</strong></a> ·
  <a href="docs/machines.md">Machines</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#the-media-tool">Media tool</a> ·
  <a href="#building-from-source">Building</a> ·
  <a href="docs/firmware.md">Firmware</a> ·
  <a href="docs/README.md">Documentation</a> ·
  <a href="#licence">Licence</a>
</p>

<p align="center">
  <a href="https://github.com/Asnivor/vitrine/actions/workflows/tests.yml"><img src="https://github.com/Asnivor/vitrine/actions/workflows/tests.yml/badge.svg?branch=develop" alt="Tests"></a>
  <a href="https://github.com/Asnivor/vitrine/actions/workflows/dev-build.yml"><img src="https://github.com/Asnivor/vitrine/actions/workflows/dev-build.yml/badge.svg?branch=main" alt="Nightly build"></a>
  <a href="https://github.com/Asnivor/vitrine/releases/latest"><img src="https://img.shields.io/github/v/release/Asnivor/vitrine?label=release" alt="Newest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-GPL--3.0--or--later-blue" alt="Licence: GPL-3.0-or-later"></a>
</p>

<p align="center">
  <img src="docs/images/screenshot-zx-spectrum.png" alt="Vitrine running the ZX Spectrum +3, its boot menu on the portable TV bezel" width="800">
</p>

Vitrine is a free emulator for Windows, Linux and macOS. It covers 311 systems in nearly 1,400 models, from the Magnavox
Odyssey to the PlayStation, and you choose the machine first: a 48K Spectrum with an Interface 1, say, or an Amiga 1200
with a hard disk. Then you put a tape, disk, cartridge or CD in it.

It is a hobby project and still in development. We have tried many more games on some machines than on others. Each one
has [a document of its own](docs/README.md) that says what works, and the faults we know of are in the
[issue tracker](https://github.com/Asnivor/vitrine/issues).

## Machines

The home computers are the largest group: Sinclair, Amstrad, Acorn, Commodore, Atari, Apple and Tandy, MSX, the Japanese
machines from NEC, Sharp and Fujitsu, and many from Czechoslovakia, Yugoslavia, Hungary, East Germany and the Soviet
Union that were hardly seen elsewhere. There are also PCs up to the 486, CP/M machines, pocket computers, single-board
trainers such as the KIM-1 and the MK14, and new designs such as the Commander X16 and the ZX Spectrum Next.

Consoles run from the Odyssey and the Pong games to the Saturn, Jaguar, PlayStation and Nintendo 64. The handhelds
include the Game Boy family, the Lynx, the WonderSwan, and electronic games with LED and LCD screens.

[docs/machines.md](docs/machines.md) lists all of them by maker.

## What it does

Most games start by themselves. Vitrine presses the keys that the owner would have pressed (`LOAD ""` on a Spectrum,
Shift and Break on a BBC Micro) and starts the tape if there is one. Add the folder where you keep your games, and it
lists them with the machine each one is for. Files can stay in their zip, 7z, RAR or LHA archives.

You can save a machine's state, rewind it, and record a session as a movie. A movie holds your key presses and joystick
moves, so it stays small and replays exactly the same on another computer. It can be turned into a video later, with or
without the monitor around the picture, in up to 4K ([docs/re-shoot.md](docs/re-shoot.md)).

The picture looks like the screen the machine had, a television, a monitor or a liquid crystal display, and many
machines have their own keyboard to click on. Disk drives are emulated down to the controller chip, so copy-protected
disks work from flux images (IPF, SCP, HFE, KryoFlux and others). You can hear the drives too, or turn them off.

The jukebox plays `.ay`, `.sid`, VGM and tracker music on the emulated sound chips, and can find the music in a game and
save it ([docs/jukebox.md](docs/jukebox.md)).

There is a debugger with breakpoints for every machine, a Lua API that follows BizHawk's names, and a program for the
command line, `vitrine-cli`, which runs machines without a window.

## The media tool

<p align="center">
  <img src="docs/images/screenshot-media-tool.png" alt="The media tool with a Commodore 64 disk and an Amiga disk side by side" width="800">
</p>

The media tool opens disk, tape, hard disk and CD images from any of these machines without running them. It lists and
extracts the files, shows BASIC programs as text, and copies files from one image to another, from a C64 disk to an
Amiga's if you like. It converts images for a Gotek or a flux writer, and says first what the new format can't hold. It
can also check a damaged disk and repair a copy of it.

You find it on the start screen. It is a program of its own as well, `vitrine-media`, and part of the command line:

```sh
vitrine-media game.adf                                # open an image
vitrine-cli media list game.d64                       # the files on it
vitrine-cli media extract game.dsk --to files/        # take them all off
vitrine-cli media convert game.adf game.hfe           # for a Gotek drive
vitrine-cli media copy tape.tzx --to disk.dsk         # from a tape to a disk
```

[docs/media-library.md](docs/media-library.md) has the formats and filing systems it knows.

## Getting started

Download the archive for your system from the [releases](https://github.com/Asnivor/vitrine/releases). Vitrine doesn't need
installing. Unpack the archive into a folder of its own and run `vitrine`. Settings, saved states
and firmware go into a `userdata` folder next to the program.

Pick a machine from the start screen and insert something from the **Media** menu, or drop a file onto the window. `Esc`
pauses and shows the menu, `F5` and `F7` save and load a state, and holding `F4` rewinds.

From the command line:

```sh
vitrine-cli list-cores                                # the machines and their settings
vitrine-cli run --game "Elite.dsk"                    # find the game's machine and start it
vitrine-cli run --core zxspectrum --script game.lua   # run a script
vitrine-cli verify-determinism --core c64             # save, run, reload and replay: the frames must match
vitrine-cli jukebox rip game.tzx music.ay             # find a game's music and save it
```

### Firmware

Most of these machines had a ROM with BASIC or an operating system in it, and the emulated machine needs a copy. Vitrine
includes those it is allowed to: the ZX Spectrum's, the Amstrad CPC's and the SAM Coupé's, and free replacements for the
Atari 8-bit machines, the Atari ST, C64, MEGA65 and MSX.

The rest are still under copyright. We can't supply them or tell you where to get them. Drop your own copies onto the
start screen, whatever the files are called: Vitrine knows them by their contents. [docs/firmware.md](docs/firmware.md)
lists every file with its size and checksums.

## Building from source

You need CMake 3.28, Ninja, [vcpkg](https://vcpkg.io) with `VCPKG_ROOT` set, and a C++20 compiler: Visual Studio 2022,
GCC 13, Clang 18, Apple Clang 17 or anything newer. The first build takes long, because vcpkg builds the libraries too.

Windows:

```powershell
./scripts/build.ps1 -Preset win-msvc-release       # configure, build and test
./scripts/package.ps1                              # a folder to run or copy, in dist/
```

Linux:

```sh
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release
ctest --preset linux-gcc-release
scripts/package.sh                                 # a folder to run or copy, in dist/
```

macOS, on Apple silicon (vcpkg needs `pkgconf`, which Homebrew has):

```sh
cmake --preset macos-release
cmake --build --preset macos-release
ctest --preset macos-release
build/macos-release/src/frontend/vitrine
```

The tests run without anyone's ROMs, because every machine has test ROMs of our own.

## Reporting a problem, and helping

Open an [issue](https://github.com/Asnivor/vitrine/issues/new/choose) and say which machine and model you used and what you
loaded. Please don't attach ROMs or games, or link to them. [CONTRIBUTING.md](CONTRIBUTING.md) says how else you can help, and
what a change to the code needs.

## Licence

Vitrine is free software under the [GNU General Public License, version 3 or later](LICENSE). It began as a native
rewrite of parts of [BizHawk](https://github.com/TASEmulators/BizHawk), and it also contains or learns from the work of
many other emulators, MAME, Mednafen, VICE and Fuse among them. [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) names
them all with their licences. The icon and logo are Vitrine's own.
