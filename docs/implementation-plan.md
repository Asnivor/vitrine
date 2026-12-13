# Vitrine: implementation plan

**Status (2026-10-31):** the cores are the ZX Spectrum, the SAM Coupé, the Amstrad CPC, the BBC Micro, the
Commodore 64 and the Jukebox, each with its own design document (docs/README.md); open questions for the user are
in [open-questions.md](open-questions.md). The plan's own status as it stood on 2026-10-14 follows.

**Status:** v1.3 (2026-10-14). **Phases 0-7 are complete** on Windows and Linux, and the **ZX Spectrum core** is ported (16K, 48K, 128K, +2, +2A, +3, Pentagon 128, and the Scorpion ZS-256, which BizHawk lacks; `src/cores/zxspectrum/`). Phase 7 means: the Z80 passes FUSE and Patrik Rak's z80test suite, plus sound, tape and floppy (`src/devices/`). The firmware manager is in, with its launcher page and CLI. Phases 8 (debug tools) and 9 (packaging and CI) are in progress. What the Spectrum has beyond the port is listed under "Progress" in section 16. Next: the queued items in section 16; later, the CPC, when CPCHawk settles.
**Scope:** The base application, plus everything a ported core needs. The ZX Spectrum and Amstrad CPC
cores are *not* ported in this plan. They are still being brought to readiness in AIHawk. This plan
gets Vitrine ready to receive them.

Research behind this plan, with AIHawk `file:line` anchors:
- [research/aihawk-core-contract-and-shared-components.md](research/aihawk-core-contract-and-shared-components.md)
- [research/aihawk-frontend-av-input-loop.md](research/aihawk-frontend-av-input-loop.md)
- [research/aihawk-movies-savestates-rewind.md](research/aihawk-movies-savestates-rewind.md)
- [research/aihawk-remote-control-and-testing.md](research/aihawk-remote-control-and-testing.md)

---

## 1. Goals and non-goals

### Goals
1. **A multi-system host in native code.** Shared components can be used by many cores, as
   BizHawk's `Emulation.Common` and `Emulation.Cores/{Sound,Tapes,Floppy,CPUs}` are.
2. **Cross-platform builds.** Windows (MSVC), Linux (GCC/Clang) and macOS (AppleClang) from a single
   build system.
3. **Core-first startup.** The user picks a *system or core* when Vitrine opens. The machine boots,
   and media (tape, disk, cartridge, snapshot) is inserted afterwards. This reverses BizHawk's
   "open a ROM, guess the system".
4. **Savestates, rewind and movie recording, as AIHawk has them.** Savestate slots, the
   Zwinder-style rewinder, and `.bk2`-structured movies. Movies are for faithfully recording and
   replaying a play session, especially for longplay A/V dumps. They are not for TASing.
5. **Remote drivability for testing.** AIHawk does this through Lua. Vitrine adds a headless runner
   and an inbound control protocol, which AIHawk never had.
6. **Longplay-grade A/V.** Accurate audio, audio-synced A/V dumping, and no crackle. This is the
   fork's stated priority (AIHawk README "Who it is for").

### Non-goals
- **TAS functionality.** No TAStudio, piano roll, branches, greenzone, multitrack, subtitles, input
  display, or frame-perfect editing tools. Movies exist to **record a play session and reproduce it
  exactly**, mainly so a longplay can be re-encoded later. Savestates and rewind are user comfort
  features. All three must be rock-solid, but none of them is TAS tooling.
- RAM search, cheats, hex-editor writes, and the full BizHawk tool suite. Basic debug tools are in §12.
- Libretro, waterbox, and running foreign cores.
- Network play.
- Compatibility with AIHawk's existing movies and savestates. A re-implemented core is a *different
  core* (see `aihawk-docs/cores/native-zxhawk-plan.md`), so states and movies can never sync across
  the two. §8.3 covers what *is* kept compatible.

---

## 2. Language: C++20

**Recommendation: C++20, written in a restrained style.**

| | C | C++20 |
|---|---|---|
| Porting from C# (classes, partial classes, generics) | Awkward. Hand-written vtables and no generics. | Direct. Classes map to classes, and generics become templates. |
| Zero-cost CPU↔machine coupling | Function pointers (an indirect call per bus access) or macros | `Z80<Link>` templates, the same shape as AIHawk's `Z80AOpt<TLink : IZ80ALink>`, fully inlined |
| Resource safety in the host (GPU, audio, files) | Manual | RAII |
| Ecosystem (SDL3, Dear ImGui, Lua bindings, JSON) | SDL and Lua are C; ImGui is C++ | All of it |
| Compile speed and ABI simplicity | Better | Acceptable with discipline |

**Restraint rules** (also written into CLAUDE.md):
- **No virtual calls in per-cycle code.** Virtual dispatch is allowed only at the per-frame core
  boundary and in host code. Inside a core, devices are concrete types or template parameters.
- **No exceptions inside `run_frame`.** Exceptions are fine for load, I/O and config errors.
- **No heap allocation in the frame loop** once a core is running.
- **No RTTI-dependent design.** Services are explicit (§5.2).
- Prefer `std::span`, `std::array` and plain structs. Avoid template metaprogramming unless it
  removes runtime cost.

Toolchain floor: MSVC 19.4x (VS 2022/2026), GCC 13, Clang 17 / Xcode 15. That floor is what makes
`std::format`, `std::span` and concepts usable everywhere.

---

## 3. Third-party stack

Every dependency is GPL-3.0-compatible (see [licensing.md](licensing.md)). They are fetched through
**vcpkg manifest mode**, except for small files vendored in `external/`.

| Need | Choice | Licence | Why |
|---|---|---|---|
| Window, events, gamepads, audio, GPU, file dialogs | **SDL3** | zlib | One library covers the whole platform layer. Its GPU API targets Vulkan, D3D12 and Metal. `SDL_AudioStream` makes push-model audio with queue introspection trivial. It has native open/save dialogs. |
| User-facing UI (launcher, menus, settings, firmware manager, notifications) | **RmlUi** (+ **FreeType**) | MIT (+ FTL, which is GPLv3-compatible) | HTML/CSS-style documents with animations, transitions, custom fonts and data binding. This is what makes the shell look *designed* rather than "tool window". Rendered in-window through our SDL_GPU presenter. See §9.1. |
| Developer tools (debugger, memory viewer, trace, Lua console) and Lua `gui.*` overlays | **Dear ImGui** (docking branch) | MIT | Immediate mode is ideal for dense tool windows. BizHawk *already* uses ImGui draw lists for its Lua overlays (`ImGui2DRenderer.cs`), so that design ports directly. |
| Shaders | HLSL source compiled at **build time** with **SDL_shadercross** to SPIR-V, DXIL and MSL | zlib | Write a shader once and ship all three formats. No runtime compiler. |
| Band-limited synthesis | **blip_buf** (vendored) | LGPL-2.1+ | The same primitive AIHawk uses: `BlipBuffer`, and the `BandLimitedSynth` clone. |
| Compression | **zstd** | BSD | Movie and state lumps, rewind compression, embedded ROMs. The same choice as AIHawk. |
| Zip container | **miniz** | MIT | Reads and writes `.bk2`/`.State` zips. "Stored" entries hold `.zst` lumps, as BizHawk does. |
| JSON | **nlohmann/json** | MIT | Config, settings, the remote protocol, run records. |
| Scripting | **Lua 5.4** + **sol2** | MIT / MIT | The same Lua version as AIHawk (NLua over Lua 5.4), so existing scripts port with little change. |
| PNG | **stb_image_write** / `stb_image` | PD/MIT | Screenshots, checkpoint PNGs, test fixtures. |
| Hashing | SHA-1 (vendored, small) + **xxHash** | PD / BSD | SHA-1 for firmware and media identity, matching BizHawk's FirmwareDatabase. xxh3 for fast frame hashes. |
| Networking | **standalone Asio** | BSL-1.0 | The TCP server for remote control. Header-only and portable. |
| Tests | **Catch2 v3** | BSL-1.0 | Unit and integration tests. |
| Video encoding | **external `ffmpeg` process**, fed through a pipe | (separate program) | Exactly BizHawk's approach (`FFmpegWriter.cs`). It avoids linking libav* and its licence and build burden. |

---

## 4. Architecture overview

```
 ┌───────────────────────────────────────────────────────────────────────────┐
 │  vitrine (GUI app)                    vitrine-cli (headless runner)       │
 │  SDL3 window · ImGui UI · presenter   no window · no audio device         │
 │  audio out (DRC) · host input         run records · batch / test driver   │
 └──────────────┬────────────────────────────────┬───────────────────────────┘
                │                                │
 ┌──────────────▼────────────────────────────────▼───────────────────────────┐
 │  vitrine::automation — ONE API, three faces:                              │
 │     C++ (in-process tests)  ·  Lua 5.4 scripts  ·  TCP remote protocol    │
 └──────────────┬────────────────────────────────────────────────────────────┘
 ┌──────────────▼────────────────────────────────────────────────────────────┐
 │  vitrine::host — Session (no SDL, no GPU, no threads of its own)          │
 │  core lifecycle · input adapter chain · movie session · savestates        │
 │  rewinder · A/V dump sync · media manager · firmware resolution · config  │
 └──────────────┬────────────────────────────────────────────────────────────┘
 ┌──────────────▼────────────────────────────────────────────────────────────┐
 │  vitrine::emu — the core contract (Core, services, ControllerDefinition,  │
 │  settings schema, state archive, memory domains, media slots)             │
 ├───────────────────────────────────────────────────────────────────────────┤
 │  vitrine::devices — shared components: cpu/z80, sound/{blip,beeper,ay,    │
 │  mixer,dcfilter}, tape/{deck,formats}, floppy/{flux,fdc,drives,formats}   │
 ├───────────────────────────────────────────────────────────────────────────┤
 │  cores/ — testcore (now) · zxspectrum, amstradcpc (later) · …             │
 └───────────────────────────────────────────────────────────────────────────┘
   vitrine::common — serializer, hashing, zip/zstd, logging, paths, result types
```

**The key structural decision is that `host::Session` is UI-free.** It is the whole emulator
minus the window. The GUI app and `vitrine-cli` are two thin shells around it. Tests construct it
directly.

This fixes AIHawk's biggest testing gap. AIHawk tests bypass EmuHawk entirely, so movie, input and
savestate logic was never under test, and Lua cannot run without a GUI window. In Vitrine, every
feature the GUI has is reachable headlessly by construction.

### Repository layout

```
vitrine/
  CMakeLists.txt  CMakePresets.json  vcpkg.json  .clang-format  .editorconfig
  cmake/                    toolchain helpers, warning flags, shader compile rules
  external/                 vendored single-file deps (blip_buf, sha1, imgui_memory_editor)
  src/
    common/                 vitrine::common
    emu/                    vitrine::emu       (core contract — header-heavy)
    devices/                vitrine::devices   (cpu/, sound/, tape/, floppy/, video/)
    cores/
      testcore/             synthetic core used to build and test the whole host (§6)
      zxspectrum/  amstradcpc/      (later)
      registry.cpp          explicit list of compiled-in cores
    host/                   vitrine::host      (Session, movie/, state/, rewind/, input/, avdump/)
    automation/             vitrine::automation (api, lua/, remote/)
    frontend/               vitrine GUI app (SDL3 + RmlUi shell + ImGui tools)
    cli/                    vitrine-cli
  ui/                       RmlUi documents and theme (.rml / .rcss), fonts, icons
  firmware/                 redistributable system ROMs, one folder per system, each with a README (§14.1)
  shaders/                  HLSL sources → compiled at build time
  tests/                    Catch2: unit/<component>/, integration/, golden/
  scripts/                  developer scripts (build.ps1 …)
  tools/                    python remote client, run-record diff, etc.
  docs/
```

Each component keeps **its headers next to its sources** (`src/common/hash.h` beside `hash.cpp`).
Includes are rooted at `src/`: `#include "common/hash.h"`. This is the usual layout for an
application whose libraries are internal; a per-library `include/` split only pays off for libraries
other projects install.

Cores are **compiled in and statically registered** through an explicit list in
`cores/registry.cpp`. This is deliberately not a list built by static initialisers, because static
libraries silently drop unreferenced objects. Dynamic plugin DLLs are not worth their cost at this
stage. The core contract is kept C-ABI-*friendly* (POD views, no STL across the per-frame call) in
case that changes later.

---

## 5. The core contract (`vitrine::emu`)

This is a C++ restatement of BizHawk's `IEmulator` plus services, keeping the semantics that movies
and tools depend on.

### 5.1 `Core`

```cpp
class Core {
public:
  virtual ~Core() = default;

  // identity / capabilities
  virtual const CoreInfo& info() const = 0;                 // id "Vitrine.ZXSpectrum", system, name, authors
  virtual const ControllerDefinition& controller() const = 0;  // fixed for the instance's lifetime

  // the frame
  virtual FrameResult run_frame(const InputFrame& in, RunFlags flags) = 0;
      // flags: render_video, render_audio. FrameResult: lagged, cycles_executed.
  virtual VideoView video() const = 0;      // XRGB8888 ptr, buffer w/h, pitch, virtual (display) w/h
  virtual AudioView audio() = 0;            // drains this frame's samples: s16 stereo @ kSystemRate
  virtual Rational refresh_rate() const = 0; // exact rational, e.g. 16'000'000 / (1024*312) for CPC

  // counters (part of state; see §8)
  virtual FrameCounters counters() const = 0;  // frame, lag_count, is_lag
  virtual void reset_counters() = 0;

  // state
  virtual void sync_state(StateArchive& ar) = 0;   // bidirectional, see §5.4

  // optional services
  virtual void* query_service(ServiceId id) { return nullptr; }
  template<class S> S* service() { return static_cast<S*>(query_service(S::kId)); }
};
```

- **Video.** XRGB8888 with an explicit pitch. BizHawk's virtual-vs-buffer size distinction is kept,
  because CPC needs 4:3 correction and its `VirtualHeight` scaling is already in the AIHawk code.
- **Audio.** There is **one sync mode only**. BizHawk's async mode exists for cores that can't
  produce per-frame audio. Every core we care about synthesises per frame through blip_buf, so async
  is dropped. The core produces stereo s16 at a fixed **system rate**, `kSystemRate` (48 kHz,
  decision D1). blip_buf resamples from the machine clock *directly* to that rate, so there
  is no second resampling stage inside the core.
- **`run_frame` must be deterministic** whenever the core was created with `deterministic = true`.
  All of §8.4 applies.

### 5.2 Optional services

These mirror BizHawk's service set. They are reached through `query_service`. The host and tools
degrade gracefully when a service is absent, as BizHawk requires.

| Service | Purpose | BizHawk origin |
|---|---|---|
| `MemoryDomains` | Named domains: size, endianness, peek/poke, bulk read/write. Includes a "System Bus" domain. | `IMemoryDomains` |
| `Debuggable` | Registers (name → value + bit width), set register, step, total cycles | `IDebuggable` |
| `MemoryCallbacks` | R/W/X hooks by address and domain. **Zero cost when none are registered.** | `IMemoryCallbackSystem` |
| `Disassembler` | `disassemble(domain, addr) → text, length` | `IDisassemblable` |
| `Tracer` | Per-instruction sink, enabled on demand | `ITraceable` |
| `MediaBay` | Media slots: insert, eject, list, write-protect (§7) | *new*. Replaces "everything is a ROM". |
| `DriveLights` | Activity indicators (tape motor, FDD) | `IDriveLight` |
| `SaveRam` | Persisted writes (disk-write overlays, as ZX/CPC do now) | `ISaveRam` |
| `InputPollCallbacks` | Fires on input poll (lag detection, Lua `oninputpoll`) | `IInputPollable.InputCallbacks` |

### 5.3 Controllers and input

- **`ControllerDefinition`** keeps BizHawk's model exactly:
  - named bool buttons plus named axes (with range, neutral and constraint)
  - the `P<n> ` player prefix
  - category labels for UI grouping
  - **axes before buttons within a group** (the `.bk2` LogKey rule)
- Keyboards are many bool buttons. ZX and CPC keep their AIHawk control names *verbatim*. That keeps
  movie input exchangeable (§8.3).
- **`InputFrame`** is what the core actually receives: a dense bitset of buttons plus an array of
  axis values, indexed by the position in the definition. Names are resolved to indices *once*,
  when the definition is bound.
  - This is the fast path AIHawk's MSXHawk achieved by packing bytes on the C# side.
  - It keeps the per-frame cost negligible even for a 90-key keyboard.
- **Meta-controls** (Play Tape, Insert Next Disk, Reset, Power) stay as ordinary named buttons, as in
  ZXHawk. That way they are recorded in movies and replayed deterministically.

### 5.4 State serialisation

- There is **one bidirectional `sync_state(StateArchive&)`** per component. This is the same idiom
  as BizHawk's `SyncState(Serializer)`, and it ports mechanically.
- The archive has three modes:
  - **Binary write** (positional, little-endian, fast; used by rewind)
  - **Binary read**
  - **Text write**, as `name value` lines for diffing states during debugging
- **One improvement over BizHawk.** Binary output is grouped into **tagged, versioned, length-prefixed
  sections**, using `ar.section("ula", /*version*/ 2, [&]{ ... })`.
  - Within a section the layout stays positional, so it is just as fast.
  - A loader can still reject a state cleanly, saying which section and why, instead of misreading it.
  - A core can migrate old sections if it chooses to.
  - Rewind uses the same format. The overhead is a few bytes per section.
- `StateArchive` writes into a caller-supplied growable buffer. Rewind and the run-ahead path pass a
  pre-sized buffer, so there is no allocation.

### 5.5 Settings: replacing .NET reflection

BizHawk builds its settings UI and JSON from `[DisplayName]/[Description]/[DefaultValue]` attributes
on POCOs. C++ has no reflection, so each core declares a **settings schema** at runtime
(`src/emu/settings.h`):

```cpp
SettingsSchema s;
s.add_enum("machine", "Machine", "Emulated model", "48k", {{"16k", "16K"}, {"48k", "48K"}, {"128k", "128K"}});
s.add_int("ram_kb", "RAM (KB)", "…", 64, 1, 16384);
s.add_bool("turbo_tape", "Turbo tape loading", "…", true);
```

A `SettingsValues` is always a complete, valid set of values for one schema. Cores read it once
at creation (`get_string("machine")`) and copy what they need into their own typed fields. This
was chosen over binding struct members through a macro: it is simpler, has no template machinery,
and adding a setting is one line.

From that one declaration the host gets:
- the generated settings UI;
- canonical JSON load and save;
- `--sync key=value` parsing in the CLI;
- defaults and validation;
- the movie's `SyncSettings.json`.

Any SyncSettings change requires a reboot by definition.

The **Settings / SyncSettings split is kept exactly**:
- **SyncSettings** are fixed per instance, written into movies and states, and compared on state
  load.
- **Settings** are cosmetic and can change at runtime.

### 5.6 Core lifecycle and core-first startup

```cpp
struct CoreFactory {
  CoreInfo info;                       // shown in the launcher
  SettingsSchema sync_schema, schema;
  std::vector<FirmwareRequirement> firmware;      // (id, description, known SHA-1s with status)
  std::unique_ptr<Core> (*create)(const CoreCreateParams&);   // params: sync settings, settings,
                                                              // firmware provider, messages, deterministic flag
};
```

**How the user starts a machine:**
1. **The launcher** is the first screen. It lists systems and cores from the registry with an icon
   and description, grouped under their makers, with a search box over them (decision 25). Picking one opens its **SyncSettings** (model, RAM, peripherals), defaulting to
   the last used values.
2. **Boot** creates the core **with no media**. A ZX shows BASIC and a CPC shows its BASIC banner.
3. **Media** goes in through the core's `MediaBay` slots (§7): menus, drag-and-drop onto the window,
   or the command line.
4. **Shortcuts.** "Recent machines", "recent media", and `vitrine --core zxspectrum --machine ZX128
   game.tzx` cover the quick-launch cases.
5. **Opening a media file with no core running** offers the systems whose `MediaBay` accepts that
   extension or signature. AIHawk's detection logic (TZX "starts with a Spectrum ROM block", SNA
   "MV - SNA" signature, `DSKIdentifier`) is used to pre-select the system. It is a convenience,
   not the primary path.

**Firmware handling:**
- Cores declare firmware requirements, and the host resolves them from a firmware directory by
  SHA-1, as BizHawk's `FirmwareDatabase`/`FirmwareManager` do.
- Missing required firmware is a **loud, specific error**: the UI offers a dialog, and the CLI exits
  with a code.
- **Nothing is embedded in the binary.** Redistributable system ROMs are *shipped* as separate files
  and resolved through the same firmware manager as user-supplied ones (§14.1, decision D8).

---

## 6. `testcore`: develop the host before any real core exists

ZX and CPC aren't ready to port, so the host is built and tested against a **synthetic core**. It is
small, deterministic, and exercises every contract point:
- **Video.** A moving test pattern whose content depends on input, the frame count and a state
  variable. It switches resolution and aspect on a setting, to test virtual-vs-buffer handling.
- **Audio.** A blip_buf square or sine tone whose pitch follows input. It can generate a
  **sample-accurate click train** for verifying A/V-sync and DRC.
- **Lag.** It polls input only on some frames, configurable, so lag handling can be tested.
- **Input.** A small keyboard plus a joypad plus one axis, so the controller definition, `InputFrame`,
  the movie LogKey and bindings are all exercised.
- **Services.** Memory domains, registers, a fake disassembler, and a `MediaBay` with a "tape" slot
  whose bytes change output.
- **State.** Multiple sections, a deliberately large RAM block (to stress rewind), and an
  RNG seeded from SyncSettings.
- A **"broken determinism" setting** that leaks wall-clock time, used to prove the determinism
  checker catches it.

`testcore` stays in the tree permanently as the host's regression fixture.

---

## 7. Media model (`MediaBay`)

BizHawk loads every tape and disk *at boot* and swaps them with "Insert Next Disk" buttons. Vitrine
inserts media *after* boot, which raises the question of how movies stay deterministic.

**Proposal:**
- A core exposes **slots**, each with a name, a kind, accepted formats and a write-protect flag. For
  example, CPC has `Tape`, `Drive A`, `Drive B` and `Cartridge`.
- **The session keeps a media library.** It is an ordered list of loaded images, each identified by
  SHA-1, filename and slot kind.
- **Insert and eject are session actions**, applied **only at frame boundaries**.
- **During movie recording**, an insert or eject is written to the movie as an event at that frame.
  This is a new `Media.txt` lump: `frame action slot sha1 filename`. The image's hash goes into the
  manifest. On playback the session replays those events from the library and asks the user to
  locate any image whose hash is missing.
- The ZXHawk-style **in-machine** media buttons (Play/Stop tape, next disk) remain ordinary controller
  inputs.

This keeps core-first startup *and* movie determinism. It is a deliberate extension of the `.bk2`
layout: an unknown lump is harmless to BizHawk-style readers. **Decision D3.**

---

## 8. Movies, savestates and rewind (`vitrine::host`)

Each feature below states what is kept from BizHawk and what changes.

### 8.1 Savestates

- **Container.** The same zip layout as BizHawk:
  - the `BizState 1.0` (`3`) and `BizVersion.txt` entries;
  - `Core.bin.zst` (the binary state, zstd, *stored* in the zip);
  - `Framebuffer.png` (PNG rather than BizHawk's BMP);
  - `SyncSettings.json`;
  - `Input Log.txt` when a movie is active (`Frame N` plus the **whole** log, as in BizHawk);
  - `UserData.json`;
  - `Media.txt`.
- **Load order** follows BizHawk:
  1. Version check.
  2. Exact SyncSettings compare. A mismatch rejects the load.
  3. Movie timeline check.
  4. Core load.
  5. Movie handling.
  6. Framebuffer.
- **Slots.** Ten quick slots per game per core per movie, using BizHawk's naming idea, plus
  save-as/load-from file. The previous file is kept as `.bak`.
- **Memory states.** In-RAM states (`memorysavestate` in Lua) use the same `StateArchive`, with no
  zip involved.

### 8.2 Rewind

Port the `ZwinderBuffer` design wholesale. It is simple and proven.

| Part | Design |
|---|---|
| Ring buffer | One power-of-two ring, in memory or file-backed, with a 16384-entry index of `{start, size, frame}`. States are serialised **directly into the ring** by a wrapping writer. The oldest states are evicted on overrun. |
| Capture interval | **Adaptive:** `ceil(target_frames / (buffer_size / last_state_size))`, aiming at about 600 frames of coverage. A fixed interval is optional. |
| Compression | Optional **zstd level 1** per state. |
| Delta mode | `ZeldaWinder`-style **reverse deltas**: keep the newest full state as the master, store word-run diffs of each older state, done on a worker thread. A ZX or CPC state is mostly RAM, so this is likely to be the default for 8-bit cores (decision deferred to measurement). |
| Loop integration | Capture *before* the frame. Rewind loads the newest state older than `frame-1`, then runs one frame to refresh video. Speed is scaled by the rewind frequency (5% floor). Audio during rewind follows the RWFF setting (muted by default). |
| Movie interaction | Rewinding while recording truncates the log at that point and recording carries on. This is the main way a longplay recorder fixes a mistake. Loading a state during a movie clears the rewinder. |
| Config defaults | Enabled; 512 MB; `target_frames` 600; delta and compression set per measurement. |

### 8.3 Movies

**File extension (user decision, 2026-10-12).** Vitrine movies do **not** use `.bk2`. A
Vitrine-specific extension makes it obvious the file is not a BizHawk movie and won't play in
BizHawk. The working proposal is **`.vtm`** (Vitrine movie), to be confirmed at phase 4. The
contents keep the BizHawk-structured layout described below.

**Purpose.** A movie records a play session from power-on, or from an anchor savestate, so it can be
replayed exactly. The main use is re-encoding a longplay at any later time and with any settings.
The workflow to support:

1. Pick a core and start recording.
2. Play. Mistakes are fixed by **loading a savestate or rewinding**, either of which truncates the
   recording at that point and carries on.
3. Stop.
4. Later, play the movie back, or `vitrine-cli play movie.bk2 --dump …` it to video.

The BizHawk machinery below is ported only as far as that workflow needs it. Read-only playback
with state-timeline checks stays, because it is how a long recording is resumed or inspected safely.
Rerecord counting stays as header metadata only.

- **Format.** `.bk2`-structured zip. Exact BizHawk layout and semantics:

  | Part | Contents |
  |---|---|
  | Header | `Header.txt` with BizHawk's keys, plus `Core = Vitrine.<System>` and `MovieVersion = Vitrine v1` |
  | Text lumps | `Comments.txt`, `Subtitles.txt` |
  | Settings | `SyncSettings.json`. Plain JSON with no .NET `$type`. |
  | Input | `Input Log.txt` with `[Input]`, `LogKey:` and `\|`-delimited frame lines. Axes are `%5d,`, and buttons are a mnemonic character or `.`. |
  | Optional | an anchor state, SaveRAM, `Media.txt` (§7) |

  The mnemonic table is ported from `Bk2MnemonicLookup.cs` for the systems we implement.
- **Session state machine.** Ported as-is:
  - Modes: `Inactive`, `Play`, `Record`, `Finished`.
  - Session-level read-only flag.
  - The log index is the **pre-advance frame**.
  - `MovieEndAction`: Pause (the default), Stop, Record or Finish.
  - Read-only state load does a timeline check, then switches to Play.
  - Read-write state load replaces the log, truncates it, and adds a rerecord. This is the "fix a
    mistake" path. BizHawk's `VBAStyle` deferred truncation is not ported.
  - Starting a movie reboots the core with `deterministic = true` and the movie's SyncSettings, then
    loads the anchor and resets counters.
- **Compatibility promise.** Vitrine does *not* promise that AIHawk movies sync. It promises that:
  1. the file structure and input log are BizHawk-readable;
  2. the ZX and CPC control names and LogKey order match ZXHawk and CPCHawk exactly.

  So a movie *input log* recorded in AIHawk can be replayed in Vitrine by a conversion tool that
  rewrites only the header and settings. That makes it a **cross-emulator differential test**:
  during the port, the same input on both should give matching frame hashes, once the cores agree.
- **Recording UI.** Record (from power-on or from the current state), play, stop, a read-only toggle,
  and an OSD recording indicator with the frame counter. There is no input display, subtitle editor,
  multitrack or `.tasproj`. Mnemonics are only ported for the systems Vitrine implements.
- **Safety for long sessions.** Movies can run for hours, so:
  - **Autosave** the movie periodically and when the core closes.
  - Keep the input log **append-friendly**, i.e. don't rewrite a 5-hour log on every save.
  - **Never** silently overwrite a movie on record. Back up the previous one.

### 8.4 Determinism rules (written into CLAUDE.md for core authors)

- No wall clock, threads, uninitialised memory or `std::random_device` inside a core.
- Power-on RAM is a fixed pattern or is seeded from SyncSettings. CPCHawk already does this.
- Every RNG is seeded deterministically and is part of the state.
- Counters (frame, lag count, is-lag) are part of the state. `reset_counters()` zeroes them.
- Lag means "the machine did not poll input this frame".
- No floating-point dependence across platforms in state-affecting paths, so a movie recorded on
  Windows syncs on Linux. Audio synthesis may use floats as long as it doesn't feed back into
  machine state.
- **These rules are enforced by tests.** Every core gets the AIHawk determinism check (save at
  frame N/2, run to N, reload, replay, compare hashes) plus a cross-platform golden-hash test.

---

## 9. Graphics output (frontend)

| Area | Design |
|---|---|
| Backend | **SDL_GPU only** (Vulkan / D3D12 / Metal; decision D5). No fallback presenter in v1. Any PC GPU from roughly the last decade with current drivers qualifies. The machines that don't are mainly old integrated GPUs and some VMs. A fallback would mean a second renderer for the emulator image, the UI *and* the shaders. Revisit only if a real user needs it. The headless CLI needs no GPU, so tests are unaffected. |
| Frame path | Core `VideoView` → upload into a streaming texture (only when `render_video` was set) → **filter chain** → swapchain. |
| Filter chain | Same order as BizHawk: source → padding/crop → **Lua "emu" overlay** (native res) → prescale → user shader preset → final presentation (scale, letterbox, filter) → **Lua "client" overlay** (window res) → OSD → ImGui UI. **The compiled chain is cached and rebuilt only when inputs change.** BizHawk rebuilds it every frame. |
| Scaling | Aspect modes: buffer / system (the core's virtual size) / custom size / custom ratio. **Integer scaling** uses BizHawk's per-axis search (`LetterboxingLogic`). Window "Nx" zoom. Fullscreen. Mouse coordinates are un-transformed back into core space (light guns, CPC Phazer). |
| Shaders | Built-ins: nearest, bilinear, sharp-bilinear, scanlines, and a CRT shader later. **Built (2026-10-13 on):** View > Picture style gives Sharp, Rounded corners and CRT (`shaders/crt.frag.hlsl`: curvature, scanlines, vignette, the phosphor mask), plus sharp-bilinear and the bezels; the preset format below is not built. A preset format of multi-pass with per-pass scale and filter, modelled on `.cgp`/`.slangp`. RetroArch *slang* preset import is a stretch goal. Cg is not supported. |
| Overlays | Lua `gui.*` draws into retained `ImDrawList`-based surfaces, which is exactly BizHawk's design. The OSD shows timed messages, frame/lag/rerecord counters, input display, FPS and drive lights. |
| Capture | Screenshot as the raw core buffer (default), or the full chain with or without OSD. |
| VSync | On by default, and forced off during fast-forward or turbo. The clock still drives the throttle (§10). |

### 9.1 The user interface: in-window, and designed to look good

**Goal (D2):** a slick, modern-looking app, the opposite of BizHawk's WinForms.

**Approach.** The entire UI is drawn **inside the SDL window, on the same GPU path as the emulator
image**. There are no native widget toolkits. This brings:
- **Freedom of design.** We control every pixel: custom fonts, blur and translucency over the running
  game, animated transitions, and a consistent look on Windows, Linux and macOS.
- **One render loop and one thread** (fits D7). No second toolkit owns the window or the event loop.
- **Usability away from the desk.** Full keyboard and gamepad navigation, with fullscreen and TV
  ("couch") use as first-class cases. These matter for longplay sessions.

**Two libraries, with clearly split jobs:**

| Layer | Library | Used for |
|---|---|---|
| The shell | **RmlUi** | Launcher (system cards, machine models, recent machines/media), the in-game overlay menu (pause, states, media, movie, settings), settings pages generated from the settings schema (§5.5), the firmware manager, notifications/toasts, the about page. It is written as `.rml`/`.rcss` documents (HTML/CSS-like), with a **theme** stylesheet and data binding to the host. |
| Tools | **Dear ImGui** | Debugger, memory viewer, trace logger, Lua console, and the Lua `gui.*` overlay surfaces. These are dense power-user windows where ImGui is the right tool. They get a matching dark theme, but they are not the showcase. |

**File dialogs** use the OS's native picker through SDL3 (`SDL_ShowOpenFileDialog`). There is no
custom file browser. **Drag-and-drop** of media onto the window is supported everywhere.

**Spike first.** Phase 2 opens with a 1–2 day spike:
- the launcher screen and the pause overlay in RmlUi, rendered over a running `testcore` via our
  SDL_GPU render interface;
- a check on DPI scaling, font quality and frame-time cost.

If it looks right, proceed. If not, the fallback is a heavily themed ImGui-only UI, which is still
far beyond WinForms.

**Why not Qt?** It is the usual choice for desktop emulator frontends (DuckStation, PCSX2, Dolphin),
and it does look good. But:
- It wants to own the window and the event loop, which pushes emulation onto its own thread
  immediately.
- It makes sharing the GPU device with SDL_GPU awkward.
- It is a very heavy dependency to build.
- It looks "native desktop app" rather than "designed".

Because the Session is UI-free, this choice is reversible if ever needed.

---

## 10. Sound output and timing (frontend)

| Area | Design |
|---|---|
| Host format | **48 kHz stereo s16**, equal to `kSystemRate` (decision D1). The A/V dump uses the same rate, so dumped audio needs no resampling. |
| Device | An `SDL_AudioStream` in push mode. `SDL_GetAudioStreamQueued` gives queue depth, which replaces BizHawk's `CalculateSamplesNeeded`. The default buffer is 100 ms, configurable. |
| Rate control | **Port BizHawk's `SoundOutputProvider` dynamic rate control** (details in the research note): the ±5 ms dead band, the soft linear resample spread over 240 frames from a 20–60 frame power-mean history, hard silence-insert or drop at the limits, learning the core's true samples-per-frame, and carrying the fractional remainder. It is proven, and it is what makes 50.08 Hz CPC on a 60 Hz display sound clean. |
| Throttle | **The wall clock is the default**, as in BizHawk. The `Throttle.cs` logic is ported: sleep the remaining frame time minus a margin, resync after too many missed frames, and auto frameskip via PID (skipped frames still run with `render_video = false`). Optional "audio throttle" mode blocks on queue depth, so audio paces the loop. On Windows the timer resolution is raised (`timeBeginPeriod` or a high-resolution waitable timer). |
| Mode behaviour | **Pause:** feed silence and keep the device alive. **Fast-forward / rewind:** volume set by `rwff_volume` or muted, and DRC hard-corrects. **Turbo:** `render_audio = false`. **Frame advance:** optional mute. All of this ports from BizHawk. |
| Threading | Emulation, presentation and UI run on the **main thread** in v1, as BizHawk does. SDL wants events on the main thread, and the 8-bit cores are cheap. Audio runs on SDL's own thread. The remote server and rewind delta compression run on worker threads that communicate by queues. Moving emulation to its own thread is a later optimisation, and the Session API doesn't preclude it. |

---

## 11. Input (frontend + host)

- **Host side.** SDL3 keyboard, mouse and gamepad events go into a per-loop event queue. Gamepad
  axes become virtual buttons with deadzones. This replaces BizHawk's 2 ms poll thread; SDL's event
  timestamps are sufficient.
- **Bindings** keep BizHawk's grammar: `"Z, J1 B1, Shift+X"`. `,` separates alternatives and `+`
  joins chords. Analog bindings carry axis, deadzone and multiplier. Bindings are stored per
  controller definition in config, with defaults per core (like `defctrl.json`).
- **Hotkeys** are a separate binding set with the same priority options (input / hotkey / both).
- **Keyboard machines.** A "keyboard capture" mode (on a hotkey) routes *all* host keys to the
  emulated keyboard, with positional or symbolic mapping. This matters far more for ZX and CPC than
  for BizHawk's console-centric UI.
- **The adapter chain lives in the host**, ported from `InputManager.SyncControls`/`RunControllerChain`:

```
host events → bindings → Active ∪ VirtualPad
                       → AutoFire
                       → Overrides (Lua/remote joypad.set — one frame)
             → UDLR policy → XOR sticky/autohold
             → MovieSession (user input, or the log line at the pre-advance frame)
             → InputFrame → core.run_frame
```

  The movie stage is last and outranks scripts, exactly as in BizHawk.
- **Remote and Lua input** enter at the `Overrides` stage. They go through the **real poll path**,
  which is the `CpcKeyboard` lesson from AIHawk's tests. There are also hold-for-N-frames and
  "type this string" helpers.

---

## 12. Remote control and automation (`vitrine::automation`)

AIHawk's automation is split three ways:
- MSTest code that bypasses the frontend;
- Lua that only runs with a GUI window open;
- an outbound-only, script-pumped `comm` library that its own tooling never used.

Vitrine unifies them: **one automation API, three faces.**

### 12.1 The API (C++)

Grouped like ApiHawk and the Lua libraries, so scripts translate easily:

| Group | Operations |
|---|---|
| `emu` | `frame_advance(n)`, `run_until(frame \| cycle \| pc \| predicate)`, `step_instruction`, `frame`, `lag`, `cycles`, registers get/set, disassemble |
| `client` | pause/unpause, speed mode, screenshot, open core + settings, reset/power, exit with code |
| `memory` | domains; read/write u8–u32 in LE/BE; bulk ranges; `hash_region` |
| `joypad` / `input` | set/get for next frame, hold for N frames, set axis, type text, upload input script, read the controller definition |
| `media` | list slots; insert/eject/swap; write-protect |
| `savestate` | save/load to path, slot, or **in-memory blob** |
| `movie` | play/record/stop, mode, read-only, input at frame, header |
| `video` / `audio` | raw frame (pixels + dims), PNG, **frame hash**, audio of the last frame (samples, peak, hash) |
| `events` | frame start/end, input poll, state loaded, bus read/write/exec (address + domain, payload `(addr, val, flags)`) |
| `test` | `verify_determinism(frames)`, run-record start/stop |

**Re-entrancy rule:** event callbacks cannot frame-advance, load or save states, or switch cores.
This is BizHawk's `PROHIBITED_MID_FRAME`, enforced the same way.

### 12.2 Face 1: Lua 5.4

- **Engine and libraries.** Embedded with sol2. Library and function names follow BizHawk where
  sensible: `emu.frameadvance()`, `memory.read_u8`, `joypad.set`, `savestate.save`, `client.screenshot`,
  `event.onframeend`, `gui.drawText`… That way the Cartographer-style scripts port with minimal edits.
- **Scheduling.** Each script is a coroutine. `emu.frameadvance()` yields until the next frame;
  `emu.yield()` resumes on the next loop tick. That is BizHawk's model.
- **Headless operation.** Scripts **run in `vitrine-cli` too.** No window is required. A Lua console
  window in the GUI is just a viewer.

### 12.3 Face 2: inbound TCP protocol

- **Enabling it.** `vitrine --remote 127.0.0.1:47800` or `vitrine-cli --remote …`. It **binds to
  localhost by default**; any other address must be given explicitly. It is off unless asked for.
- **Framing.** Each message is `u32 length (LE) | u8 kind | payload`, with JSON-RPC-style requests
  and responses as payload: `{"id":1,"method":"emu.frame_advance","params":{"n":60}}`. Bulk data
  (frames, memory, states) is sent as **binary attachment frames** that follow the JSON response and
  are referenced by index. This is the length-prefixed precedent from AIHawk's socket, fixed so the
  emulator is the *server*.
- **Threading.** Requests are queued to the main loop and executed at frame boundaries. In "driven"
  mode (`--paused --remote`) **the emulator never advances unless told to**, which gives
  deterministic lockstep for tests.
- **Push events.** Clients can subscribe to frame-end, breakpoint and console messages.
- **Clients.** A small **Python client** in `tools/vitrine_client/` makes test scripts trivial,
  e.g. `v.frame_advance(50); assert v.frame_hash() == ...`.

### 12.4 Face 3: in-process C++ and `vitrine-cli`

- **Tests.** Catch2 tests construct a `host::Session` directly. This is AIHawk's dominant and most
  successful pattern, but it now includes the movie, input chain and savestate layers.
- **`vitrine-cli`** is the headless runner. Examples:
  - `vitrine-cli run --core zxspectrum --sync machine=ZX128 --media tape=game.tzx --frames 3000 --script test.lua --record run.json`
  - `vitrine-cli play movie.bk2 --dump ffmpeg:out.mkv` (longplay encoding)
  - `vitrine-cli verify-determinism --core testcore --frames 2000`
  - Exit codes for pass, fail, missing firmware and timeout.
  - A `--watchdog <s>` option kills a frame that never ends. AIHawk needed an external PowerShell
    babysitter for this.
- **Run record.** A core-neutral JSON or CSV with:
  - per-frame video and audio hashes and the lag flag;
  - checkpoint PNGs;
  - fps;
  - the determinism verdict.

  This is the same idea AIHawk standardised across `JaguarRun` and `vjlr-runner`, so results can be
  diffed against reference emulators.

### 12.5 Debug tools (GUI, built on the same API)

These come in phases after the core infrastructure:
1. memory viewer (`imgui_memory_editor`, MIT);
2. registers and disassembly view with step and breakpoints;
3. trace logger to file;
4. media and drive-status panel (tape counter and block list, FDD track/sector);
5. a Lua console.

---

## 13. A/V dumping

Longplay is the use case that matters most:
- **`VideoWriter` interface:** `begin(fps_rational, w, h, sample_rate)`, `add_frame(VideoView)`,
  `add_audio(span<s16>)`, `end()`.
- **Writers:**
  - **ffmpeg pipe**: spawn `ffmpeg` and stream raw video and audio as NUT on stdin, as BizHawk does;
  - **PNG sequence + WAV**;
  - **WAV only**.
- **Sync:** port BizHawk's **VideoStretcher**, the default "audio sync" mode. Audio is written
  exactly as produced, and video frames are duplicated or dropped against the sample count. The
  **AudioStretcher** is the alternative, with exact samples-per-frame and the fractional remainder
  carried over.
- During a dump, the core always renders (frameskip is ignored), and what you hear is the dumped
  audio.
- It can be driven from the GUI, from `vitrine-cli play movie.bk2 --dump …`, or from the remote API.

---

## 14. Config, paths and persistence

- `config.json`, written with nlohmann. **Portable by default** (user decision, 2026-10-13): it and
  everything Vitrine keeps (states, movies, videos, user firmware, the artwork cache) live in
  `userdata/` next to the executable. Only if that folder cannot be written (an installed copy) is
  `SDL_GetPrefPath("Vitrine","Vitrine")` used; the first portable run copies a config found there. The file is versioned, and a
  corrupt one is backed up and regenerated.
- **Per-core settings and SyncSettings** come from the schema's JSON (§5.5), keyed by core ID.
- **Paths** for firmware, saves, states, movies, screenshots, dumps and scripts: a global entry plus
  per-system overrides, with `%exe%` and `%config%` tokens (BizHawk's `PathEntryCollection`, simplified).
- **Recent machines** (core plus sync settings), recent media, recent movies and recent scripts.

---

### 14.1 Firmware manager

This is a host service shared by every current and future core (D8).

**Declaration.** Each `CoreFactory` declares `FirmwareRequirement`s. Each requirement has:
- an id, e.g. `zx.rom48`
- a description
- required or optional
- the models that need it
- a list of **known good dumps**, each with SHA-1, size, a label and a status (`ideal`, `acceptable`
  or `bad`)

This is BizHawk's `FirmwareDatabase`, made per-core.

**Resolution order** for each requirement:
1. A user override: an explicit file chosen in the UI.
2. The **user firmware directory**, which is scanned and hashed. Only files whose size matches a
   known size are hashed, as BizHawk does.
3. The **bundled firmware directory** shipped with Vitrine (read-only).

The best status wins. A user-supplied dump beats a bundled one of the same status, so users can
substitute alternative ROMs.

**UI.** A firmware manager page in the shell:
- every core's requirements, with status (✔ ideal, ✔ acceptable, ⚠ unknown or bad hash,
  ✖ missing) and where each was resolved from
- **drag files in** to hash them and copy them into the user firmware directory
- a "scan folder" action

When a core is launched with a requirement missing, the launcher opens straight to that entry.

**Headless.** `vitrine-cli firmware check [--core X]` lists status and exits non-zero if anything
required is missing. Tests can point at a specific firmware directory. A missing firmware never
silently falls back.

**Shipped, not embedded.** Redistributable system ROMs (D8) go in a `firmware/` folder in the
distribution and the repo, with one subfolder per system and a `README` stating the redistribution
permission for each file. They are never compiled into the binary. The reasons:
- **One code path.** A bundled ROM and a user-supplied one are resolved identically, so there is
  no special case for embedded data.
- **Licensing hygiene.** The ROMs are not GPL. Shipped as separate data files they are mere
  aggregation alongside the GPL program, not part of it. That keeps the binary 100% GPL-clean, and a
  packager who can't ship the ROMs simply leaves the folder out.
- **Choice.** Users can supply alternative or modified ROMs (other languages, third-party ROMs)
  without a rebuild.

**Before shipping any ROM**, record the exact permission wording and its source in
`firmware/<system>/README` and in THIRD-PARTY-NOTICES. Amstrad has historically permitted
distribution of the Spectrum and CPC ROMs with emulators under conditions. Those conditions must be
reproduced, not paraphrased from memory.

## 15. Build, toolchain and quality

- **CMake ≥ 3.28 + Ninja + vcpkg (manifest mode)**, with `CMakePresets.json` presets
  `win-msvc-{debug,release}`, `linux-{gcc,clang}-{debug,release}` and `macos-release`.
  - **On this machine:** VS 2026 Professional with MSVC 14.51 is installed, but **CMake, Ninja and
    vcpkg are not**. Phase 0 installs them, either through the VS Installer's "C++ CMake tools"
    component (which bundles CMake, Ninja and vcpkg) or standalone.
  - **Why vcpkg (D9).** All the C++ libraries listed in §3 are fetched and built by a single
    `vcpkg.json` file. That file pins versions through a baseline commit, so every machine gets
    identical library builds. vcpkg is Microsoft-maintained, built into Visual Studio, works the
    same on Linux and macOS, and caches built binaries so rebuilds are fast. The alternative,
    CMake's `FetchContent`/CPM, compiles each library from source inside our build. That is simpler
    for one or two libraries but slow and fragile for a dozen. Anything vcpkg lacks (possibly
    `SDL_shadercross`) is pulled with `FetchContent` or vendored, case by case.
  - **Linux:** the existing WSL2 Ubuntu 24.04 (GCC 13 / Clang 18) is the Linux build and test target
    until CI exists.
- **Warnings and analysis:**
  - Warnings are `/W4 /permissive-` and `-Wall -Wextra -Wpedantic`, and are errors in CI.
  - Sanitizer presets (ASan/UBSan) for Clang and GCC.
  - `.clang-format` and `.clang-tidy`.
- **Release optimisation:** LTO in release. Cores and devices are built with `-O2`/`/O2` even in
  debug presets (a "debug host, fast cores" preset), because 8-bit cores are slow under `-O0`.
- **Shaders:** compiled by a CMake rule calling `shadercross`. The binaries are embedded.
- **CI** (GitHub Actions: Windows, Linux, macOS) comes when the repo gets a remote. **For now the
  repo is local only.**

---

## 16. Phased delivery

Each phase ends in something runnable and tested. Phases 1–7 are this plan's scope. The core ports
come after, once AIHawk's ZX and CPC are ready.

| # | Phase | Deliverables | Exit criteria |
|---|---|---|---|
| **0** | Bootstrap | Toolchain installed; CMake/vcpkg/presets skeleton; `common` lib; Catch2; clang-format; SPDX headers | Hello-world builds and tests pass on Windows MSVC **and** WSL GCC/Clang |
| **1** | Core contract + headless | `emu` contract; `StateArchive`; settings schema; `testcore`; `host::Session` (create core, run frames, states in memory); `vitrine-cli run` + run record + `verify-determinism` | `testcore` runs headlessly. The determinism check passes and fails correctly (using the "broken" setting). States round-trip. Golden hashes are identical on Windows and Linux. |
| **2** | GUI shell | **UI spike first (§9.1)**; SDL3 window; RmlUi shell with a launcher (core-first start); SDL_GPU presenter with aspect and integer scaling; firmware manager UI (§14.1); audio out with DRC; clock throttle, pause, frame advance and fast-forward; input bindings and the adapter chain; auto-generated settings UI; config persistence; OSD | You can pick `testcore`, play it with keyboard or pad at correct speed without crackle, change settings, and resize or fullscreen correctly |
| **3** | States + rewind | Savestate zip format, 10 slots, `.bak`; memory states; Zwinder ring + adaptive interval + zstd + reverse-delta option; rewind hotkey; RWFF audio | Rewind is smooth on `testcore`'s big-RAM setting. State load rejects mismatched SyncSettings with a clear message. |
| **4** | Movies | `.bk2` reader and writer; session state machine; read-only/read-write; end actions; `Media.txt`; autosave and backups; port the mnemonic table | Record, fix mistakes by state load or rewind, and play back in sync on `testcore`, including mid-movie media insertion. The movie zip opens and parses in BizHawk-style tooling. |
| **5** | Automation | Automation API; Lua 5.4 (+ GUI console); TCP remote server + Python client; `vitrine-cli --script/--remote/--watchdog` | A Python test drives `vitrine-cli` in lockstep (advance, input, memory, frame hash, states). A Lua script runs identically in GUI and CLI. |
| **6** | A/V dump | `VideoWriter`; ffmpeg pipe, PNG+WAV, WAV; VideoStretcher/AudioStretcher; CLI movie→video | A 30-minute `testcore` movie dumps with zero A/V drift (checked with the click-train generator) |
| **7** | Shared devices | `devices/sound` (blip_buf wrapper, beeper, **AY391x port**, mixer, DC filter); **`devices/cpu/z80`, a rewrite from AIHawk's `Z80AOpt`** keeping every accuracy fix (Q, MEMPTR, block-repeat flags, BUSRQ/MEMRQ contention, CPC I/O timing); `devices/tape` (deck + TZX/CDT unified converter, TAP, PZX, CSW, WAV); `devices/floppy` (FluxDisk, drives, uPD765, WD1793, image formats) | **Z80:** FUSE, z80doc/full/ccf/memptr/flags and zexall all pass, and a lockstep differential against AIHawk's managed Z80 traces is clean. **Tape and floppy:** AIHawk's existing unit tests are ported and pass. |
| 8 | Debug tools | Memory viewer, registers/disassembly/step/breakpoints, trace logger, media panel | — |
| 9 | Platform polish | macOS build, packaging (zip / AppImage / app bundle), CI | — |

**Progress (2026-10-14):**
- **Phases 0-7: done.**
- **Phase 7 notes:**
  - The Z80 is converted mechanically from Z80AOpt; zexdoc/zexall are run as long hidden tests.
  - Sound uses one band-limited `StereoSynth` per machine instead of a blip_buf wrapper and a mixer.
  - The tape and floppy formats were ported from the fork's current shared code.
- **ZX Spectrum core: ported.** It boots every Sinclair model, loads TZX/TAP and +3 DSK, and has its own determinism, golden and movie tests.
- **The Spectrum beyond the port** (what BizHawk doesn't have; each has its doc):
  - **Media:**
    - tapes (TZX, TAP, PZX, CSW, WAV);
    - +3 and TR-DOS disks, with flux images (IPF, SCP, HFE, KryoFlux, CT Raw);
    - snapshots (SNA, Z80, SZX);
    - zip archives;
    - a queue per drive (docs/media-queue.md);
    - a double-sided image split into its two sides on the +3's 3" drive, or kept whole with the
      3.5" drive option.
  - **Panels** (docs/tape-disk-panels-and-tape-to-disk.md):
    - the tape transport, with programs, blocks and jumps logged in movies;
    - the disk information panel, with tracks, the catalogue, protection, the head, and a switcher
      for the drive's disks (a disk's sides).
  - **Tape to +3 disk:**
    - the file-copy route;
    - the snapshot route, with live capture or capture as the tape loads;
    - the loading screen from the tape;
    - multi-loads that load through the ROM.
  - **The Scorpion ZS-256** (2026-10-16), a 256K clone with TR-DOS, built on the Pentagon's Beta 128
    disk and modelled after Fuse: 48K frame timing, no contention, M1 on even T-states, port &1FFD
    (upper 128K, RAM at &0000, the service-monitor ROM), and its 64K ROM v2.94 (not
    distributable: `zx.romscorpion`, kept in `tests/data/local/firmware`).
  - **RZX** recording and playback, following Fuse's rules, with take-over (docs/rzx.md).
  - **ULAplus** (docs/ulaplus.md): the 64-colour palette, a sync setting.
  - **Box art and media scans** from ZXInfo; an on-screen keyboard per model, with zoom.
  - **The core menu:** the system's name at the left of the menu bar opens what only it has: its
    recordings and tools, its panels shown or hidden, and its own settings sheet (Machine, Picture &
    sound, Devices, Controls, Panel keys), each shown only where the machine has the device. The
    generic Settings keep only what every machine has (View, Speed, Vitrine, Hotkeys); decision 10.
  - **Presentation:**
    - drawn TV and monitor bezels (docs/research/bezels-and-overlays.md);
    - CRT picture styles;
    - drive sounds (the 3" drive);
    - an animated datacorder.
  - **Floating windows:** the tape, disk, keyboard and box art panels can float. They stack, drag
    and stay inside the window, and their places are saved.
  - **The icon and logo** (docs/branding.md).
- **Phase 7 exit criteria:** FUSE, z80doc/full/ccf/memptr/flags, zexdoc and zexall all pass
  (2026-10-13). The lockstep differential against the fork's managed Z80 is not done.
- **Phase 8 (debug tools), in progress:**
  - Core services: `Disassembler`, `Tracer` and `ExecHooks` (BizHawk's IDisassemblable, ITraceable
    and execute callbacks); the ZX, CPC, C64, BBC and SAM cores have all three (the SAM since 2026-11-03). The Z80 disassembler and trace lines keep
    BizHawk's format, so traces can be diffed against BizHawk's.
  - `vitrine-cli run/play --trace PATH`; Lua `emu.disassemble`.
  - GUI (Dear ImGui, Shift+F12 or `--panel debug`): CPU (registers, editable while paused;
    disassembly following PC; breakpoints), Memory (hex view per domain, poke while paused) and
    Trace logger windows.
  - **2026-12-11: the debugger stops mid-frame on every core** ([debugger.md](debugger.md)): it replays the frame
    from its start state to the n-th instruction (determinism), so stepping, stepping over and out, Run to
    cursor and Execute/Change/Read/Write breakpoints need nothing from the cores but their execute hook and
    memory-access report. RAM Watch, RAM Search and `vitrine-cli disassemble` came with it.
  - The media panel is the pause menu's media screen (done earlier).
- **Phase 9 (platform polish), in progress:** CPack packages: a portable ZIP on Windows and a
  `.tar.gz` (bin/, share/vitrine/) on Linux, both smoke-tested from a clean unpack (`scripts/package.*`).
  Not done: macOS (no Mac to build on), an AppImage (needs linuxdeploy).
  CI (docs/ci.md): the repository is private on GitHub. A manual dev-build workflow publishes a
  dated Windows release. While the repository is private, it runs on the user's laptop as a
  self-hosted runner; GitHub's own runners wait until it's public.
- **2026-10-15:** floating windows move while paused; over a cassette scan, the window shows the
  tape winding from spool to spool; the Media screen's recent files drop down from Recent; an
  80-track image makes the +3's 3" drive A a 3.5" drive while it is in; a disk write-protect tab
  (Media, `Session::set_write_protected`, Lua `media.protect`, remote `media.protect`, logged by
  movies).
- **Next:**
  - Tape to +3 disk:
    - World Class Leader Board's later loads (refused for now; see the design note);
    - Karateka's wait for the tape's signal before its second load.
    ("Capture as it loads" is fast since 2026-10-14: flash loading plus fast tape loading,
    decision 11. The banked routine brought in four of the seven "no room" games.)
  - Work through the FDC suites' failure groups (docs/fdc-suites.md).
  - The CPC, once CPCHawk settles.
| — | *Then* | **ZX Spectrum port**, then **Amstrad CPC port**, each with a differential harness against AIHawk via shared input logs (§8.3) | (separate plans) |

**Source layout for phase 7 (user decision, 2026-10-12).** Shared components are organised by
**function, then component, one folder per component**, never MAME-style with every component of a
type in a single folder. Each component's folder holds its sources, its own tests and a README that
records where it was ported from:

```
src/devices/
  cpu/z80/                         z80.h, z80_ops.cpp, z80_disasm.cpp, ...
  sound/blip/  sound/beeper/  sound/ay3891x/  sound/mixer/  sound/dc_filter/
  storage/tape/deck/               transport, pulse blocks, EAR signal
  storage/tape/formats/tzx/  .../tap/  .../pzx/  .../csw/  .../wav/
  storage/floppy/flux/             FluxDisk, MFM tracks
  storage/floppy/drives/           EME-150/156, 3.5" profiles
  storage/floppy/controllers/upd765/  .../wd1793/
  storage/floppy/formats/dsk/  .../ipf/  .../hfe/  .../scp/  ...
  storage/floppy/protection/
```

**Timing note for phase 7.** Its sub-parts track AIHawk's stability. The Z80 (`Z80AOpt`) is mature
and can go first. Tape and floppy should be ported from a pinned AIHawk commit, recorded in
THIRD-PARTY-NOTICES, once their AIHawk churn settles.

---

## 17. Risks

| Risk | Mitigation |
|---|---|
| SDL_GPU needs Vulkan, D3D12 or Metal; old or VM machines lack them | Accepted for v1 (D5). An SDL_Renderer fallback presenter can be added later if needed. |
| RmlUi is a smaller project than ImGui or Qt, and we must write its SDL_GPU render interface | It is a few hundred lines, and RmlUi's own SDL/GL/Vulkan backends are the reference. Phase 2 opens with a UI spike (§9.1) that proves it before we commit. If it disappoints, fall back to a heavily themed ImGui; DuckStation's fullscreen UI shows how far that can go. |
| Port drift: AIHawk keeps fixing ZX and CPC after Vitrine ports them | Port from pinned commits. Shared control names and input logs make the cross-emulator differential cheap to re-run. Keep a "port log" doc per subsystem. |
| Positional states break whenever a core changes | Versioned sections (§5.4). Accept that movies need re-anchoring across major core versions. Document the policy. |
| Cross-platform float differences break movie sync | §8.4 rule plus a cross-platform golden-hash test from phase 1 |
| Media inserted after boot complicates movies | `Media.txt` event log plus hash manifest (§7, decision D3) |
| Scope creep toward BizHawk feature parity, or toward TAS tooling | Non-goals list (§1). Add tools only on demand. |
| The UI not looking polished enough | RmlUi is styled with CSS, so the look is a design task rather than an engineering one. The Session is UI-free, so even a later switch to Qt would not touch `host`. |

---

## 18. Decisions (resolved 2026-10-12)

| # | Decision | Outcome |
|---|---|---|
| D1 | System audio rate | **48 kHz.** It is the video standard for longplay uploads, and blip_buf outputs it directly. |
| D2 | GUI toolkit | **An in-window UI: RmlUi for the shell, Dear ImGui for dev tools**, gated by a phase-2 spike (§9.1). The goal is a slick, designed look. |
| D3 | Media model for movies | **Insert after boot, with a `Media.txt` event log and hash manifest** (§7) |
| D4 | `.bk2` compatibility level | **The structure, the input log and the control names are compatible. Core state and settings are Vitrine-specific** (§8.3). |
| D5 | Minimum GPU path | **SDL_GPU only** (Vulkan, D3D12 or Metal). No fallback presenter in v1 (§9). |
| D6 | Lua API naming | **BizHawk-like names** where they map. Exact compatibility is not a goal. |
| D7 | Threading for v1 | **Single main thread** for emulation, UI and present, with workers for remote I/O and delta compression. This is the simplest starting point, and the Session API allows moving emulation to its own thread later. |
| D8 | System ROMs | **A firmware manager for all cores** (§14.1). Redistributable ROMs are **shipped as separate files, never embedded**, and resolved through the same manager as user firmware. |
| D9 | Package manager | **vcpkg in manifest mode** (§15) |
