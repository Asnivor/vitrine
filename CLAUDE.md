# Vitrine

A cross-platform, multi-system emulator written in **C++20**. Its reference design is **AIHawk**
(`D:\Repos\AIHawk`), a private BizHawk fork. Vitrine re-implements a focused subset of
BizHawk/AIHawk natively:
- the shared emulation components;
- movies, savestates and rewind;
- remote control and automation.

It will host native ports of ZXHawk (ZX Spectrum) and CPCHawk (Amstrad CPC), then new systems.

Unlike BizHawk, the user **chooses a core first** and inserts media afterwards.

**Vitrine is not a TAS tool.** Savestates, rewind and movie recording are important, because they
let a play session be recorded and reproduced exactly for longplay A/V dumps. **Do not build TAS
tooling** (TAStudio, greenzone, branches, multitrack, input display, subtitles) unless explicitly
asked. Audio and video fidelity are the product.

---

## Hard rules

1. **AIHawk is read-only.** Never modify, build in, commit to, or run git write commands in
   `D:\Repos\AIHawk`. Read it as reference only.
2. **Nothing goes to the `TASEmulators` org or BizHawk upstream.** That covers any remote, PR,
   patch or issue. The same embargo applies here as in AIHawk.
3. **Licence: GPL-3.0-or-later.** Read [`docs/licensing.md`](docs/licensing.md) before porting or
   vendoring anything. Specifically:
   - Every source file carries an SPDX header.
   - Ported code keeps its original notice plus a `Derived from:` line.
   - Every third-party origin goes into `THIRD-PARTY-NOTICES.md` in the same commit.
   - **Never** bring in GPL-2.0-only, non-commercial or unlicensed code.
4. **The repo is local only for now.** Don't add a remote unless asked.

---

## Documentation

**All working documents go in [`docs/`](docs/).** That includes design notes, plans, analysis and
research. Don't leave them only in chat or scatter them elsewhere in the tree.
- [`docs/README.md`](docs/README.md) is the index. **Add every new document to it.**
- Record settled decisions in its decisions log.
- [`docs/implementation-plan.md`](docs/implementation-plan.md) is the master plan.

Docs that cite AIHawk `file:line` anchors will drift. Treat them as starting points.

---

## Architecture (summary; the full version is in the plan)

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
- No wall clock, threads, uninitialised memory or `std::random_device` in a core.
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
  ordering. Movie input logs must stay exchangeable with AIHawk for differential testing.
- Every core gets a determinism test: save at N/2, run to N, reload, replay, compare frame hashes.

**Firmware**
- Cores *declare* their firmware (id, known SHA-1s, status) and the host's firmware manager resolves
  it.
- Never compile ROMs into the binary. Redistributable ROMs ship as files under `firmware/`, each
  with its permission recorded.

**The Z80**
- Vitrine's Z80 is **our own rewrite of AIHawk's managed `Z80AOpt`** (`src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/`).
  It keeps every accuracy fix: Q, MEMPTR, block-repeat flags, BUSRQ/MEMRQ contention and CPC I/O timing.
- **Do not use MSXHawk's `Z80A.cpp`.**

---

## Environment

- Windows 11; PowerShell is the primary shell, and Git Bash is available.
- **VS 2026 Professional** (MSVC 14.51) is installed. CMake, Ninja and vcpkg are **not yet**
  installed; that is phase 0 of the plan.
- WSL2 Ubuntu 24.04 is available as the Linux build and test target.

## Build and test

_Not yet set up. Phase 0 will add CMake presets. Fill this section in when it exists._
