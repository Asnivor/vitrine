<p align="center">
  <img src="branding/vitrine-logo.png" alt="Vitrine" width="560">
</p>

<p align="center"><em>A home computer emulator for longplays: what it records, it reproduces exactly.</em></p>

---

Vitrine is a cross-platform, multi-system emulator written in C++20. Its emulation follows
[BizHawk](https://github.com/TASEmulators/BizHawk)'s designs, re-implemented natively, with the
focus on audio and video fidelity.

You choose a machine first, then put media in it, as with the real thing.

## What it does

- **ZX Spectrum:** the 16K, 48K, 128K, +2, +2A and +3, and the Pentagon 128.
  - **Tapes:** TZX, TAP, PZX, CSW and WAV, played on a working datacorder.
  - **Disks:** the +3's DSK, with IPF, SCP, HFE and KryoFlux flux images, and TR-DOS images on the
    Pentagon.
  - **Snapshots:** SNA, Z80 and SZX.
  - **RZX:** input recordings, played and recorded, compatible with Fuse, Spectaculator and SPIN.
  - **Tape to +3 disk:** a tool that turns a tape into a disk image that boots on a +3.
- **Exact reproduction:**
  - savestates and rewind;
  - movies (`.vtm`) that replay a session frame for frame on any platform;
  - A/V dumps through ffmpeg.
- **Automation:** one API, from Lua 5.4 (BizHawk-style names), a TCP remote-control protocol (with a
  Python client), and a headless runner, `vitrine-cli`.
- **A polished GUI:** SDL3 and SDL_GPU, an RmlUi interface drawn in the window, CRT picture styles
  and drawn TV and monitor bezels, an on-screen keyboard, and tape and disk panels.

Amstrad CPC support is planned.

## Building

Vitrine builds with CMake presets and vcpkg (manifest mode): see `CMakePresets.json` and
`vcpkg.json`.

```powershell
./scripts/build.ps1                              # Windows: win-msvc-debug, configure + build + test
./scripts/build.ps1 -Preset win-msvc-release
```

```sh
cmake --preset linux-gcc-debug && cmake --build --preset linux-gcc-debug && ctest --preset linux-gcc-debug
```

`./scripts/package.ps1` (Windows) and `scripts/package.sh` (Linux) make a portable, ready-to-copy
build.

## Running

```
vitrine                                           # the GUI: choose a machine, then drop media onto it
vitrine-cli list-cores                            # the machines and every setting
vitrine-cli run --core zxspectrum --frames 600    # headless
```

The ZX Spectrum's ROMs (Amstrad's, which may be redistributed for emulators) ship in `firmware/`.

## Licence

Vitrine is free software under the **GNU General Public License, version 3 or later**
(`LICENSE`). Third-party code and assets, and their licences, are listed in
`THIRD-PARTY-NOTICES.md`. The icon and logo are Vitrine's own (`branding/`, made by
`tools/branding/make_branding.py`); the wordmark is set in Inter, under the SIL Open Font License.
