# CI and dev builds

**Status:** 2026-12-30. The repository is private for now and will be made public later. Until then every workflow is started by hand.

| Workflow | Where | What |
|---|---|---|
| `tests.yml` | the owner's own machines (two VMs, a Mac) | builds and runs the whole test suite |
| `release.yml` | GitHub's | makes a release from `main`, or a trial of one ([releases.md](releases.md)) |
| `dev-build.yml` | GitHub's | publishes `develop` as `v0.1.0-dev.<number>` with the commits since the dev build before |
| `packages.yml` | GitHub's | what the two above share: the packages for Windows, Linux and macOS, each started on a fresh machine |
| `site.yml` | GitHub's | the website ([site.md](site.md)) |

## GitHub's machines

On a private repository their minutes come out of a monthly allowance: a Windows minute counts twice, a macOS minute ten times. Once
the repository is public they are free.

`.github/actions/build-machine` prepares one: compiler, Ninja, vcpkg at the manifest's `builtin-baseline`, ccache. **The first run is
slow, the later ones are not**, because two things are kept in the repository's Actions cache:

- vcpkg's built packages, until `vcpkg.json` changes. They are saved straight after configuring, which builds them.
- every compiled file (ccache, up to 1.5 GB for each system). They are saved after the build, a failed one too.

Both are saved as soon as they exist: a first run cancelled at 20 minutes (2026-10-14) had kept nothing. GitHub lets a run see the
caches of its own branch and of `main`, drops those unused for a week, and keeps 10 GB in all.

## The VMs: the manual test workflow (2026-11-04)

The user's two build VMs (on ESXi, shared with another project's runners) each carry a runner for
vitrine, and **`.github/workflows/tests.yml` ("Tests")** builds and runs the suite on them. It is
**manual only** (the user, 2026-11-04): run it from the Actions tab, choosing the build type
(release by default) and which of Windows MSVC, Linux GCC and Linux Clang to run. Self-hosted runners
cost no Actions minutes; manual-only keeps the shared VMs free for the other project.

This takes the heavy verification off the laptop, where WSL builds and full suites were repeatedly
stopped for low memory. The user still tests from the laptop's own `build/win-msvc-release`, so that
build stays local; run the debug suite locally before committing as before, and use the workflow for
the Linux builds and a second Windows run.

| | Windows VM | Linux VM |
|---|---|---|
| Host | `githubrunner` (10.0.20.135, user `admin`) | `githublinuxrunner` (10.0.20.137, user `administrator`, password-less sudo) |
| Machine | 8 vCPU, 16 GB; VS Build Tools 2026 (with its Ninja), CMake 4.4, Git, Python 3.12 | Ubuntu 24.04, 8 vCPU, 16 GB; GCC 13, Clang 18, CMake 3.28, Ninja, SDL's X11/Wayland/audio dev packages |
| Runner | `vm-vitrine`, labels `self-hosted, X64, vm`; `C:\runners\vitrine`; service `actions.runner.Asnivor-vitrine.vm-vitrine` as `.\ghrunner` | `vm-vitrine-linux`, labels `self-hosted, Linux, X64, vm-linux`; `/opt/actions-runner-vitrine`; service `actions.runner.Asnivor-vitrine.vm-vitrine-linux` as `ghrunner` |
| vcpkg | `C:\vcpkg`, binary cache `C:\vcpkg-cache` | `/opt/vitrine/vcpkg`, binary cache `/opt/vitrine/vcpkg-cache` (owned by `ghrunner`) |
| Test data | `C:\vitrine-testdata\local` | `/opt/vitrine-testdata/local` (owned by `administrator`) |

Each runner's `.env` sets `VCPKG_ROOT`, `VCPKG_DEFAULT_BINARY_CACHE` and `VITRINE_TEST_DATA`.

**Test data.** The VMs hold a copy of `tests/data/local` (the local-only firmware, disks, tapes and
suites; never committed), so the local tests run there instead of skipping. Each job links it in as
`tests/data/local` (a symlink; on Windows a junction), and unlinks it at the end, even after a
failure. The copy is read-only to the runner's account, and the checkout is never cleaned with the
link in place (`clean: false`, then a `git clean -ffdx` that excludes it), so a clean can't follow it
into the data. To refresh it after adding local data, from the laptop's Git Bash:

```bash
cd tests/data/local
tar cf - . | ssh githublinuxrunner 'tar xf - -C /opt/vitrine-testdata/local && chmod -R a+rX,go-w /opt/vitrine-testdata/local'
tar cf - . | ssh githubrunner 'tar -xf - -C C:/vitrine-testdata/local'
```

(this adds and updates files; delete removed ones by hand). On Windows, new files take their access
from `C:\vitrine-testdata`, which alone carries the grants (Administrators and SYSTEM full, Users read):
don't run `icacls /inheritance:r` with `/T` over the files, which leaves each with no access at all
(2026-11-04: the first Windows run's local tests all failed so). To repair: `icacls C:\vitrine-testdata\* /reset /T`.

**Builds are incremental:** `build/` survives between runs, and vcpkg's packages come from the VM's
binary cache, so only the first run (or one after `vcpkg.json` changes) builds them. LTO is off in this
workflow (`-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF`): the release presets turn it on, and it makes
every link slow for no difference the tests can see. The Windows release preset has it off too since 2026-12-22
(decision 55 in [README.md](README.md)). Builds and tests
run 4 jobs at a time (`CMAKE_BUILD_PARALLEL_LEVEL`, `CTEST_PARALLEL_LEVEL`), leaving room for the other
project. The two Linux jobs share one runner and run one after the other. Tests that write temporary
files name them per process (`tests/support/temp_path.h`), as CTest runs several test processes at once.

**Don't touch the other project's setup** on the VMs: its runners, `C:\runners\hexbleep`,
`/opt/actions-runner` and their services. Coordinate changes there through the owner.

**When the repository goes public** (the owner's plan: move to GitHub's runners), in the same change:
- switch `tests.yml` to GitHub's machines with `.github/actions/build-machine`, as `packages.yml` has it (the local test data won't be
  there, so those tests skip);
- remove `vm-vitrine`, `vm-vitrine-linux` and the Mac from the repository's runner settings.

On a public repository a pull request from a fork could otherwise run its code on a self-hosted runner
inside the owner's network.

**Shared with HexBleep:** both VMs sit on one 8-core host (2x E5-2609, no hyper-threading, 64 GB), so a
vitrine run alongside a HexBleep one slows both; dispatch when HexBleep has nothing in progress unless
it's urgent. The Windows VM's Defender excludes `C:\runners`, `C:\vcpkg`, `C:\vcpkg-cache`, the build tools
and `C:\vitrine-testdata` (added 2026-11-04).

## Tests without firmware (the user's decision, 2026-12-24)

GitHub's runners can never have the local-only firmware and media, and nothing of it is to be uploaded anywhere for them.
So there are three layers:

1. **On every push, once the repository is public:** all tests that need no local file, about 2,160 of 3,360 at the time.
2. **Our own test ROMs, in the same runs** (backlog 51). For each core and each model that differs, a small program of ours in the
   firmware's place exercises memory and banking, video modes, sound, interrupts, timers and the keyboard. After a fixed number of
   frames the digests of picture, sound and memory are compared with pinned ones, the same on MSVC, GCC, Clang and AppleClang. Free
   firmware that ships with Vitrine (EmuTOS and others in `firmware/`) serves too. **Adding or updating a core includes its test ROM.**
3. **The full suite with real firmware and software**, on the user's own machines: at every merge, and before each release on the
   Linux VM (and the Mac while it is there).

A skipped test must not look like a passed one: CI counts the tests skipped for a missing file and fails if there are more than
expected, and a release needs a recent run of layer 3 on the same commit. Once the repository is public the user's machines must never
run other people's pull requests; layer 3 then runs locally or from a private repository.

State: the harness is there (`host/testrom`, `vitrine-cli test-rom`, `tools/testrom/asm.py`, `tests/roms/README.md`), and since 27 December 2026
every core has its ROM. `tests/roms/missing.txt` would list a core without one, and a test fails for a core that is in neither place.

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

## The Mac (2026-12-24)

`tests.yml` has a macOS job too, off unless ticked. It is for a runner of its own (label `vitrine-mac`) on an M4 MacBook Air
that the user has on loan and that another project's runner shares. So it is started by hand, uses four jobs at most, and
**gets no copy of `tests/data/local`**: the tests that need local firmware or media skip. (Once it builds, the files the tests use may be copied there for a full run or two, and deleted before
the Mac goes back: the user, 2026-12-24.) GitHub's runners will never have them either: backlog 51. The runner needs somebody logged in at
the Mac's desktop, and the Mac is not always on. State: the runner `mac-vitrine` is
there since 2026-12-24 (macOS 15.8, Apple clang 17, CMake 4.5, Command Line Tools only). It needs `pkgconf` from Homebrew for vcpkg.

First pass: 2026-12-24, commit 590233b, 3,595 tests in 4.5 minutes, of which 1,361 skip because the Mac has no original ROMs or media.
What the first runs found: Clang joins a multiply and an add into one rounding on ARM64, so sound differed (`-ffp-contract=off` for
every compiler but MSVC); vAmiga opens the Mac's MIDI ports (left out); 21 tests failed instead of skipping without firmware.

The shaders: shadercross needs Microsoft's DXC, which vcpkg has for Windows and x64 Linux only, so macOS takes their Metal version from
`shaders/msl/`. After changing a shader, build the target `vitrine_msl` on Windows or Linux and commit it; the configure step says when
one is out of date.

## Once public

- **Push and pull-request CI:** Windows (MSVC), Linux (GCC and Clang) and macOS, each building and
  running the suite, with the golden-digest test catching any platform drift.
- **A nightly dev build** of `develop`, if it has changed, with the commits since the last night's.
