<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CI and dev builds

Everything runs on GitHub's machines, which cost nothing for a public repository. While the repository is private their minutes are
billed, so the workflows that start by themselves do nothing then.

| Workflow | When | What |
|---|---|---|
| `tests.yml` | each push to `develop` and `main`, each pull request, by hand | builds and runs the test suite on Windows (MSVC), Linux (GCC, Clang) and macOS |
| `nightly.yml` | each night | starts `dev-build.yml` if `develop` has changed |
| `dev-build.yml` | from `nightly.yml`, by hand | publishes `develop` as `v0.1.0-dev.<number>` with the commits since the dev build before |
| `release.yml` | by hand | makes a release from `main`, or a trial of one ([releases.md](releases.md)) |
| `packages.yml` | from the two above | the packages for Windows, Linux and macOS, each started on a fresh machine |
| `site.yml` | by hand | the website ([site.md](site.md)) |

No machine of ours is a runner of this repository: a pull request from a stranger could run its own commands there.

## GitHub's machines

`.github/actions/build-machine` prepares one: compiler, Ninja, vcpkg at the manifest's `builtin-baseline`, ccache. **The first run is
slow, the later ones are not**, because two things are kept in the repository's Actions cache:

- vcpkg's built packages, until `vcpkg.json` changes. They are saved straight after configuring, which builds them.
- every compiled file (ccache, up to 1.5 GB for each system). They are saved after the build, a failed one too.

Both are saved as soon as they exist: a first run cancelled at 20 minutes (2026-10-14) had kept nothing. GitHub lets a run see the
caches of its own branch and of `main`, drops those unused for a week, and keeps 10 GB in all. So:

- the dev builds run **from `main`** and check `develop` out, which leaves their compiled files where a release finds them;
- after a quiet time `nightly.yml` starts one every fifth day that isn't published, so that nothing goes unused for a week;
- a run that has saved its compiled files drops the older ones of its kind and branch, of which nothing would be read again.

GitHub stops schedules in a public repository after 60 days without any activity in it, and says so by mail; then the nightly workflow
has to be switched on again under Actions.

## Tests without firmware (decided 2026-12-24)

GitHub's machines can never have the original firmware and media, and nothing of it is to be uploaded anywhere for them. So
there are three layers:

1. **All tests that need no local file**, in every run of `tests.yml`.
2. **Our own test ROMs, in the same runs.** For each core and each model that differs, a small program of ours in the
   firmware's place exercises memory and banking, video modes, sound, interrupts, timers and the keyboard. After a fixed number of
   frames the digests of picture, sound and memory are compared with pinned ones, the same on MSVC, GCC, Clang and AppleClang. Free
   firmware that ships with Vitrine (EmuTOS and others in `firmware/`) serves too. **Adding or updating a core includes its test ROM.**
3. **The full suite with real firmware and software**, by hand on a maintainer's machine: at every merge, and before each release.
   Those files go into `tests/data/local`, which is never committed. A test whose file is missing skips, and says which one it is.

The harness is `host/testrom`, `vitrine-cli test-rom` and `tools/testrom/asm.py` (`tests/roms/README.md`). `tests/roms/missing.txt`
lists a core without a ROM, and a test fails for a core that is in neither place.

### What the test ROMs leave out

Every core has a test ROM since 27 December 2026. These parts of the machines are tried only by tests that need the real firmware
or software, or by unit tests:

| Machines | Not tried by our ROMs |
|---|---|
| All | Loading from tapes and disks in general, and printers |
| Commodore | The C128's second SID, the MAX Machine, the Amiga 1000's clock digits, the Amiga's SCSI, A570, WHDLoad and a Kickstart disk |
| Apple | The Quadra 700's caches, the 8*24 card, the IIcx, the LC's keys and clock, the IIGS's large memory cards and its ROM with eight languages |
| Atari | The Falcon's IDE and SCSI and the TT's SCSI beyond their registers |
| NEC | The PC-98's hard disk interfaces, its 5 MHz GDC and 31.5 kHz; the PC-88VA's V1 and V2 modes and 200 lines; the PC-6001's cartridge, calendar and IC17 option |
| Fujitsu | The FM-7's kanji ROM, the FM77AV's own keyboard codes, the FM Towns's CD, SCSI and floppy beyond their status, and over 6 MB |
| Sharp | The X1's cartridge, fast PCG and SIO; the MZ-800's other monitors, the MZ-1E14 and Quick Disk; the MZ-2500's SIO, mouse and clock interrupt |
| Tandy and its clones | The LNW80's high speed, the Genie's second cassette, the Meritum's NMI and printer, the MAX-80's clock, SIO and disk latch, the Genie III's banks, clock, serial chip and drawn characters |
| Sinclair and SAM | The QL's Microdrives; the SAM's DACs, MIDI in, printer, mouse, NMI and attribute port; the Sprinter's other BIOSes, Covox modes, second IDE, ISA and the interrupts of its SIO, PIO and CTC |
| Acorn | The Archimedes's other sets of ROMs |
| Others | Applix (the video latch), UKNC cartridges, the bare ELF II, Exeltel, the HX-20's option ROMs, a real HD6301, the RX-78's key interrupt, the Sorcerer's ROM-PAC, the Super-80's palettes and BIOSes, the Pasopia's PIO interrupts, the 9512's daisywheel ROM, the CPC's light guns, the ADAM's tapes and disks, the jukebox's tracker modules |

## macOS

Clang joins a multiply and an add into one rounding on ARM64, so sound differed there: every compiler but MSVC gets
`-ffp-contract=off`. vcpkg needs `pkgconf` from Homebrew.

The shaders: shadercross needs Microsoft's DXC, which vcpkg has for Windows and x64 Linux only, so macOS takes their Metal version from
`shaders/msl/`. After changing a shader, build the target `vitrine_msl` on Windows or Linux and commit it; the configure step says when
one is out of date.
