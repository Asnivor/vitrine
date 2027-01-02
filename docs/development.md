<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Developing Vitrine

A cross-platform, multi-system emulator written in **C++20**. It re-implements a focused subset of
[BizHawk](https://github.com/TASEmulators/BizHawk) natively: the shared emulation components; movies, savestates and rewind; remote
control and automation.

Unlike BizHawk, the user **chooses a core first** and inserts media afterwards.

**Vitrine is not a TAS tool.** Savestates, rewind and movie recording are important, because they
let a play session be recorded and reproduced exactly for longplay A/V dumps. **Do not build TAS
tooling** (TAStudio, greenzone, branches, multitrack, input display, subtitles) unless that is agreed
first. Audio and video fidelity are the product.

---

## Hard rules

1. **Licence: GPL-3.0-or-later.** Read [`licensing.md`](licensing.md) before porting or
   vendoring anything. Specifically:
   - Every source file carries an SPDX header.
   - Ported code keeps its original notice plus a `Derived from:` line.
   - Every third-party origin goes into `THIRD-PARTY-NOTICES.md` in the same commit.
   - **Never** bring in GPL-2.0-only, non-commercial or unlicensed code.
2. **No ROMs, disks, tapes or other copyrighted media** in the repository, in issues, or as links to them. Name a file by its
   SHA-1.

---

## Documentation

**All working documents go in `docs/`.** That includes design notes, plans, analysis and
research. Don't scatter them elsewhere in the tree.
- [`docs/README.md`](README.md) is the index. **Add every new document to it.**
- Record settled decisions in its decisions log.

**What is open lives in the GitHub issue tracker** ([`docs/issues.md`](issues.md)), not in documents. Check an item against the code before
opening it, label it (`core: <id>`, `area: …`, its kind), name it in the commit that settles it ("Fixes #12"), and comment on it as work goes on.

---

## Architecture

| Layer | Contents |
|---|---|
| `common` | Utilities: serializer, hashing, zip/zstd, paths |
| `emu` | The core contract (`Core`, services, `ControllerDefinition`, `StateArchive`, settings schema) |
| `devices` | Shared components (Z80, AY, beeper, blip_buf, tape, floppy) |
| `cores/*` | One directory per system. `testcore` is the permanent host fixture. |
| `host` | `Session`: UI-free. Owns core lifecycle, the input chain, movies, states, rewind and A/V dump. |
| `automation` | One API exposed three ways: C++ (tests), Lua 5.4, and the inbound TCP protocol |
| `frontend` | The `vitrine` GUI: SDL3 + SDL_GPU, with an RmlUi shell (launcher, menus, settings, firmware) and Dear ImGui for dev tools. The whole UI is drawn in-window and must look polished. |
| `cli` | `vitrine-cli`, the headless runner |

**Every GUI feature must be reachable headlessly through `host::Session`.** Never put emulator logic
in `frontend/`.

---

## Core-authoring rules

**Performance**
- **No virtual calls in per-cycle code.** Virtual dispatch belongs only at the per-frame `Core`
  boundary. Inside a core, devices are concrete types or template parameters (e.g. `Z80<Link>`).
- **No exceptions, heap allocation or I/O inside `run_frame`.**

**Determinism**

Movies depend on this.
- No wall clock, uninitialised memory or `std::random_device` in a core.
- No threads in a core either, but for `common/ordered_worker.h` where the maintainer has agreed to it (so far the Saturn's picture, its sound and its sprites, and the N64's drawing). Such
  a thread has its own copy of the memory, or a device that nobody else touches meanwhile. It knows only the orders that it is given, and what
  it gives back is taken when it has been waited for, at points that the emulation alone decides. The core runs without it too, by itself on a computer
  with too few processors, and a test compares pictures, sound and states of both.
- Power-on RAM is a fixed pattern or is seeded from SyncSettings.
- Every RNG is seeded and saved in the state.
- Frame, lag count and is-lag are part of the state. `reset_counters()` zeroes them.
- Lag means "the machine did not poll input this frame".
- No platform-dependent floating point in state-affecting paths. Movies must sync across OSes.

**Settings**
- **SyncSettings** (they affect emulation) are fixed per instance and stored in movies and states.
- **Settings** are cosmetic and may change at runtime. Never blur the two.

**Porting from ZXHawk and CPCHawk**
- Keep control names **verbatim** ("Key Caps Shift", "P1 Up", "Play Tape"…), along with their
  ordering. A movie's input log names them.
- **Every key of a machine has a default key on the PC**, in the same change that adds it. F keys go on the PC's (the host adds
  F1 to "Key F1" by itself where the core names it). Only keys that restart the machine have none; Reset, Power and the
  buttons of drives have none either. The `[osk]` test names what is missing and what shares a key.
- Every core gets a determinism test: save at N/2, run to N, reload, replay, compare frame hashes.

**Shared components layout**
- `src/devices/` is organised by **function, then component, one folder per component**, e.g.
  `devices/sound/ay3891x/` and `devices/storage/floppy/controllers/upd765/`.
- **Never** put every component of a type in one flat folder, MAME-style.
- Each component folder holds its sources, tests and a README recording where it was ported from. Every other folder of
  sources has one too: what it is for, and what each file holds. A `[catalogue]` test names those without.
- Each core's folder has a README too: what each file holds, the devices it is built from, where its parts come from, and a
  link to its document in `docs/`. The site links every machine to it, and a `[catalogue]` test fails for
  any folder of sources without one.

**Model cards**
- Every model a core offers gets its launcher card, `ui/models/<core id>/<model value>.png`, in the same change
  that adds the model.
- Each card is a freely licensed photograph (Wikimedia Commons), cut out and scaled to 480 pixels wide, credited
  in `ui/models/README.md`.
- Where no free photograph of a model exists, a sibling with the same case stands in, and the README says so.
- Cut cards out from the full-size photograph along the case's edges by hand-placed polygons, not by GrabCut or a flood
  fill alone, which eat pale cases. Look at each on dark and on magenta, and run `python tools/cards/check_cards.py`
  before committing (steps in `ui/models/README.md`).

**Media that start**
- Every kind of file that a core takes has a known way to start, in the same change that adds the core, slot or extension: a
  script in `src/host/typing/loading.cpp`, tried with a real file, or a line in `tests/media/starts.txt` that says the machine
  starts it itself or why it can't. The `[starts]` test fails for one that is missing (`docs/game-shelf.md`).

**Model parts**
- Every model says what it is built from (`CoreFactory::parts()`: processor, video, sound, memory, media), in the same
  change that adds the model. The start screen shows and searches them ("6502"), and a test checks that none is missing. A model
  whose screen is no tube says so in `CoreFactory::flat_screen()`, so that no tube is drawn on it.

**The documentation site** (`docs/site.md`)
- A change to a core's models, media, keys, settings or firmware brings `site/catalogue.json` and `docs/machines.md` up to
  date in the same change: `vitrine-cli catalogue site/catalogue.json`, then `python tools/site/build.py --machines`. The
  `[catalogue]` test fails otherwise.
- A new core brings its screens (`tools/site/shots.py --core <id>`), and `site/machines/<core id>.md` where its user needs to
  know something: which model, how to load by hand. It is written for users, in plain words, and says nothing about the code.
- Text for users (the site, `CHANGELOG.md`, the README) is in plain UK English.

**Test ROMs**
- Every core has test ROMs of our own, which stand in for the machine's firmware, so its tests run anywhere without anyone's
  ROMs (`docs/ci.md`, "Tests without firmware"). They are written or extended **in the same change that adds or updates a core**:
  a new model, chip or behaviour gets its part in the ROM and in the pinned digests.
- They are our own code, source beside the binary, GPL like the rest. Never cut one out of a real ROM.
- Tests with the real firmware and software stay as well: they alone show that real programs run.

**Movies** use a Vitrine-specific extension, `.vtm`, never `.bk2`.

**Firmware**
- Cores *declare* their firmware (id, known SHA-1s, status) and the host's firmware manager resolves
  it.
- Never compile ROMs into the binary. Redistributable ROMs ship as files under `firmware/`, each
  with its permission recorded.

**The Z80**
- Vitrine's Z80 is **our own rewrite of BizHawk's managed Z80A**.
  It keeps every accuracy fix: Q, MEMPTR, block-repeat flags, BUSRQ/MEMRQ contention and CPC I/O timing.
- **Do not use MSXHawk's `Z80A.cpp`.**

---

## Code layout and conventions

- **Layout:** `src/<component>/` with headers next to their `.cpp` files.
  - Includes are rooted at `src/`, e.g. `#include "common/rational.h"`.
  - Tests mirror that tree under `tests/unit/<component>/`.
- **CMake:**
  - Each component is one target named `vitrine_<component>`, with the alias `vitrine::<component>`.
  - Call `vitrine_target_defaults(<target>)` on every Vitrine-owned target, never on third-party ones.
- **Namespace:** `vitrine`. Common basics live directly in it (`vitrine::Rational`); larger
  components get a sub-namespace (`vitrine::host`, `vitrine::emu`, …).
- **Formatting:** `.clang-format` (LLVM base, 2-space indent, 120 columns).
- **Line endings:** LF everywhere (`.gitattributes`); `*.ps1`/`*.bat` keep CRLF.
- **Every file** starts with its SPDX header (see `licensing.md`).

## Build and test

Dependencies come from `vcpkg.json` (manifest mode, pinned by `builtin-baseline`). The first
configure builds them, which is slow; after that they are cached. Run long builds in a background
shell.

**Windows.** MSVC + Ninja needs the VS developer environment, and the script enters it:

```powershell
./scripts/build.ps1                              # win-msvc-debug: configure + build + test
./scripts/build.ps1 -Preset win-msvc-release
./scripts/build.ps1 -NoTest
```

**Linux and macOS:**

```bash
cmake --preset linux-gcc-debug && cmake --build --preset linux-gcc-debug && ctest --preset linux-gcc-debug
```

**Presets:**
- `win-msvc-{debug,release}`
- `linux-{gcc,clang}-{debug,release}`
- `macos-release`

Builds go to `build/<preset>/`. Tests are Catch2 and are registered with CTest.

`./scripts/build.ps1 -Target vitrine` builds one target (useful while a long test run holds the test
executable open).

**Packages.** A build folder is **not portable**: it reads `ui/`, `sounds/` and
`firmware/` from the source tree, so a copy of it fails on another machine. For a copy that runs
anywhere:
- `./scripts/package.ps1 [-NoTest] [-NoZip]` makes `dist/vitrine-<version>-windows-amd64/`, a
  ready-to-copy folder: the programs with `ui/`, `sounds/`, `firmware/`, the MSVC runtime DLLs and the
  licences beside them. It also zips that into `build/win-msvc-release/packages/`.
- `scripts/package.sh [--no-test] [preset]` does the same on Linux: `dist/<name>/` with `bin/` and
  `share/vitrine/`, plus a `.tar.gz`.
- Re-running keeps any `userdata/` in the dist folder. `dist/` is gitignored.
- **Screen artwork** ([`docs/screen-artwork.md`](screen-artwork.md)) is the user's, as firmware is: a core lists its games in
  `CoreFactory::artwork()`, and `scripts/pack-artwork.ps1` makes `dist/vitrine-artwork.zip` of the local copies. Never commit any.
- **System media go in the firmware zip too**: a card or disk that a machine can't start as itself without (the
  Spectrum Next's system card) is a line in `tests/media/system-media.txt`, and the pack puts it under
  `system-media/<core>/`. Add the line in the same change that adds such a machine.

The install rules are in `cmake/VitrinePackaging.cmake`; the programs look for `ui/`, `sounds/` and
`firmware/` beside themselves, then in `../share/vitrine`.

**Branches and releases** ([`docs/releases.md`](releases.md)): work goes into `develop`. `main` is what was last released, and
changes only by a pull request from `develop`, when the maintainer asks for a release. What users will notice goes into
`CHANGELOG.md` in the same change.

**CI** ([`docs/ci.md`](ci.md)): GitHub's machines build and test every push and pull request, and make the packages.

**Headless runner** (`build/<preset>/src/cli/vitrine-cli`):

```
vitrine-cli list-cores                                   # cores and every setting with allowed values
vitrine-cli run --core testcore --frames 600 --input-seed 1 [--sync k=v] [--record run.json] [--state-text s.txt]
vitrine-cli run ... --speed-from N [--rewind]            # how fast frames run from N on; `python tools/perf/speed.py` tries every machine
vitrine-cli verify-determinism --core testcore [--sync k=v] [--frames N]
vitrine-cli disk-info <image>                          # tracks, sectors, catalogue, protection
vitrine-cli disassemble --core X --from A --to B [--frames N] [--trace out.txt]  # a listing of the CPU's view (hex addresses)
vitrine-cli media identify|list|extract|convert|create|add|delete|rename ...  # images and the files on them (docs/media-library.md)
vitrine-cli tape-to-disk <tape> [out.dsk]              # a bootable +3 disk from a ROM-loading tape
vitrine-cli snapshot-to-disk <snap> [out.dsk]          # a +3 disk that restores a .z80/.sna/.szx (run ... --save-snapshot f.z80 takes one)
vitrine-cli run ... --dump f.mkv [--dump-type W --dump-set k=v]  # a video dump; `dump-settings` lists BizHawk's writers, formats and settings (docs/video-dump-parity.md)
vitrine-cli run|play ... --dump f.mkv --film monitor|monitor4k|case|sharp4k|vertical|clean  # the picture filmed on its monitor (docs/re-shoot.md)
vitrine-cli shelf <folder>... ; run --game <file>      # games in folders with their machines; run one, which loads by itself (docs/game-shelf.md)
vitrine-cli run ... --type '~100LOAD "A"\n{Play}'        # keys typed at the start: ~N waits, {Key}, {A+B} (src/host/typing/typist.h)
vitrine-cli syncless-export|get-ffmpeg                 # a syncless recording into one video; download ffmpeg into userdata
vitrine-cli jukebox list|render|rip ...                 # .ay music (docs/jukebox.md): list songs, render to WAV/FLAC, rip a game's AY music to .ay (a C64's SID music to .sid)
```

Exit codes: 0 ok, 1 check failed, 2 usage, 3 runtime error, 4 watchdog.

**Automation.** There is one API, `automation::Api`, exposed two ways:
- **Lua 5.4**, with BizHawk-style names (`emu`, `memory`, `joypad`, `savestate`, `client`, `media`,
  `tape`, `rzx`, `event`, `userdata`):
  - `vitrine-cli run --core X --script s.lua [--userdata k=v]` runs it in lockstep; `client.exit(n)`
    sets the exit code.
  - `vitrine --lua s.lua` runs it alongside the GUI.
- **Remote:** `vitrine-cli serve --core X --port 0` prints `listening addr:port`. Frames only run on
  request.
  - Protocol: `u32 len | u8 kind | payload`. JSON requests and responses, plus binary attachments.
  - Methods are listed in `src/automation/remote/dispatch.h`.
  - Python client: `tools/vitrine_client` (`python -m vitrine_client <vitrine-cli>` runs its smoke
    test).

Use `--watchdog <s>` on unattended runs.

**GUI** (`build/<preset>/src/frontend/vitrine`):

| Topic | Details |
|---|---|
| Dev options | `--core <id>` skips the launcher; `--pause-at <frame>` opens the pause menu at that frame; `--pause-screen settings[:<tab index>]` (View, Speed, Vitrine, Recording, Hotkeys), `machine[:<page>[:<section>]]` (the machine's own sheet: `sync`, `core`, `devices`, `controls`, `hotkeys`; scrolled to a section, from 0), `view`, `media` (`media:recent:<slot>` with that slot's Recent dropdown open), `viewer` (the box art enlarged), `tapedisk` (the tape-to-disk tool; `tapedisk:capture` also presses Capture now, `tapedisk:load` Capture as it loads), `states:save` or `states:load` opens that screen on top; `menu:<name>` opens a menu bar dropdown (`machine`, `states`, `movie`, `video`, `keys`, `core`: the running system's own menu); `reset:<what>` does what the settings' reset buttons do (`hotkeys`, `machine`, `machines`, `everything`). `--drag-window <id>:<dx>,<dy>` (`tape`, `disk`, `cartridge`, `keyboard`, `art`) pauses at the `--pause-at` frame and drags that floating window by its bar, through RmlUi's own input (not the system's), to test dragging and the saved place. `--click-keys <frame>:<control>|<control>...` clicks those on-screen keys from that frame, one every 12 frames, through RmlUi's own input; the log says what each click landed on (a document over the keyboard shows up as its `body#...`). `--show-bar 1` keeps the menu bar showing while running (as after a mouse move). `--search <text>` types that into the launcher's search box. `--tab <n>` presses Tab so often, through RmlUi's own input, before `--capture`. `--bezel <id>` draws that bezel (`frontend/bezel.h`) round any machine. `vitrine-cli run ... --save-state <file>` writes a state file, e.g. to fill slots. Use these to drive the GUI into a state for screenshots. **Never send synthetic keypresses**: they reach the user's other windows. |
| Config | Portable: `userdata/config.json` next to the exe, with states, movies, videos, user firmware and the artwork cache beside it; the per-user folder (`%APPDATA%\Vitrine\Vitrine`) only when the exe's folder is read-only. `VITRINE_CONFIG=<file>` overrides it; use that for automated runs so the user's real config is untouched. |
| Audio in automated runs | Set `SDL_AUDIO_DRIVER=dummy`. |
| Logs | Go to stderr (`SDL_Log`). Audio underruns are counted and logged on exit. |
| Default hotkeys | F-keys, because ZX and CPC need the rest of the keyboard: menu F12, rewind F4 (hold), toggle rewind Shift+F4, save state F5, next/previous slot F6/Shift+F6, load state F7, fast-forward F8 (hold), turbo Shift+F8 (hold), speed down/up F1/F2, toggle throttle F3, pause Pause/F9, frame advance F10, fullscreen F11/Alt+Enter, swap the joystick ports Shift+F1, the cursor keys as the joystick Shift+F2 (both remembered per game), a chapter in the movie being recorded Shift+F11. A more specific chord wins over the hotkeys it contains. A key that the machine has as well goes to whom the user chose for that machine (Keys in the menu bar; Vitrine first at the start; Shift+Scroll Lock changes it), so cores bind their F keys to the PC's. |
| UI | RmlUi documents in `ui/` (`.rml`/`.rcss`, read from the source tree in dev builds). RmlUi follows CSS stacking rules: positioned elements paint above in-flow ones. It does not clip to `border-radius`. |
| Shaders | HLSL in `shaders/` (`<name>.vert.hlsl` / `<name>.frag.hlsl`), compiled at build time by shadercross to SPIR-V, DXIL and MSL. SDL_GPU registers: vertex uniforms `b0, space1`; fragment textures/samplers `t0/s0, space2`; fragment uniforms `b0, space3`. |

**Golden digest.** `tests/integration/testcore_tests.cpp` pins testcore's 600-frame run digest. It
must be identical on MSVC, GCC and Clang.
- A failure on **one platform only** means something platform-dependent has leaked into emulation.
  Fix the cause; don't update the constant.
- Update the constant only when testcore is changed deliberately.
