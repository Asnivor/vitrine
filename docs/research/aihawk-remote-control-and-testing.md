# AIHawk survey — remote control, scripting & automated testing

Research note (2026-10-12). Paths are relative to `D:\Repos\AIHawk\`. The `file:line` anchors were
correct when written and will drift.

## Summary

- **AIHawk's real automated testing barely uses the frontend.** Nearly all of it is MSTest code in
  `src/BizHawk.Tests.Emulation.Cores`. It builds a core directly (with stub `CoreComm`, firmware and
  GL) and then loops `IEmulator.FrameAdvance(controller, render, sound)`. In that loop it hashes
  frames, reads audio, saves and loads states, reads memory, and writes PNGs.
- **Lua is the frontend automation path.** It is used for bulk jobs: boot N games, press buttons,
  take states and screenshots, then exit. Cartographer data capture worked this way.
- **The IPC is outbound-only and weak.** `comm.*` (TCP socket, HTTP, MMF, WebSocket) does nothing
  unless a Lua script pumps it, and EmuHawk is always the *client*. Nothing listens for inbound
  connections. There is no GDB stub and no RPC server.

## Lua

**Engine**
- NLua 1.4.1 over native Lua 5.4.
- One `Lua` state for the whole client. Each script is a coroutine in a sandboxed environment
  (`src/BizHawk.Client.Common/lua/LuaLibraries.cs:323`).

**Library registration**
- Libraries are found by reflection over `[LuaMethod]` attributes.
- A library is only registered if the core supplies the services it needs.

**Libraries**

| Library | What it covers |
|---|---|
| `client` | exit/exitCode, pause, speedmode, screenshot, openrom, reboot_core |
| `emu` | frameadvance, yield, framecount, get/setregister, disassemble, lag, totalexecutedcycles |
| `memory` / `mainmemory` | domains, read/write s8–u32 in LE/BE, ranges, hash_region |
| `joypad` | get, set, setanalog, setfrommnemonicstr |
| `savestate` | save, load, slots |
| `memorysavestate` | in-RAM states |
| `movie` | movie control and inspection |
| `userdata` | key/value store, seedable with `--userdata` |
| `gui` | overlay drawing |
| `forms` | WinForms dialogs |
| `comm` | the IPC mechanisms below |

**Events**
- `onframestart`, `onframeend`, `oninputpoll`, `onloadstate`, `onsavestate`, `onexit`.
- `on_bus_read`, `on_bus_write`, `on_bus_exec` take an optional address, a domain/CPU scope, and a
  callback `(addr, val, flags)`.
- Callbacks are `PROHIBITED_MID_FRAME`: they cannot yield, load states or boot cores
  (`lua/ApiGroup.cs`).

**Stepping model.** `emu.frameadvance()` yields the coroutine. The main loop calls
`ResumeScripts(true)` after each emulated frame. `emu.yield()` resumes on every UI tick, even while
paused. The result is lockstep: one `frameadvance` is exactly one frame.

**Dependency on the GUI.** Lua only runs while the Lua Console *window* exists, because that window
drives `UpdateBefore`/`UpdateAfter`. There is no Lua without the GUI. The one exception is
`src/BizHawk.Tests.Client.Common/lua/LuaTestContext.cs`, which builds `LuaLibraries` against fake
emulator and form objects and pumps them by hand. That is the cleanest "scripting host separated
from the UI" model in the repo.

## ApiHawk

`Api/ApiContainer.cs` exposes these interfaces under Lua and external tools:

- `IEmuClientApi`, `IEmulationApi`, `IMemoryApi`, `IMemoryEventsApi`, `IMemorySaveStateApi`
- `IJoypadApi`, `IInputApi`, `ISaveStateApi`, `IMovieApi`
- `IGuiApi`, `ICommApi`, `IUserDataApi`, `IToolApi`

External tools are .NET DLLs marked `[ExternalTool]`. They receive `GeneralUpdate` once per loop
tick.

## IPC (all outbound, all pumped by Lua)

- **TCP** (`Api/SocketServer.cs`): connects *out* to `--socket_ip`/`--socket_port`. Each message is
  framed as `"{len} {payload}"`, the ASCII decimal length followed by a space. It can send
  screenshots. The UDP flag is effectively broken.
- **HTTP**: `--url_get`/`--url_post`. GET, form POST and screenshot POST, with a 500 ms timeout.
- **Memory-mapped files**: `--mmf`. Raw reads and writes plus memory-domain↔MMF copies. There are no
  locks or sequence numbers.
- **WebSocket**: a client only.

## CLI flags relevant to automation (`ArgParser.cs`)

| Area | Flags |
|---|---|
| Setup | ROM path (positional), `--config`, `--load-state`/`--load-slot`, `--movie`, `--lua`, `--userdata`, `--open-ext-tool-dll` |
| Display | `--chromeless` (a window is still created), `--gdi`, `--fullscreen` |
| A/V dump | `--dump-type/-name/-length/-frames/-close`, `--audiosync` |
| IPC | the socket, HTTP and MMF flags above |

Exit codes come from `client.exitCode(n)`.

## How AIHawk actually tests

**In-process harness** (`aihawk-docs/cores/regression-harness.md`)
- Core construction (`Jaguar/JaguarRun.cs:76`):
  - `CoreLoadParameters` plus stubs. `StubFiles` *throws* on a firmware request, so an unexpected
    firmware request fails the test.
- Input: a scripted `IController` per frame.
- Each frame: an FNV-1a frame hash, the lag flag, and the audio peak.
- PNG checkpoints.
- **Determinism check**: save at the midpoint, run on, load, replay 600 frames, and compare hashes.
- Metrics: fps, distinct frames, flatness.

**Helpers**
- `CpcKeyboard` types text through the real poll path: each key is held 4 frames, then released for
  4.
- `CpcScreen` OCRs screen RAM against the ROM font.
- `Shaker` runs CPC CRTC conformance disks against photos of real hardware.

**Other test styles**
- Golden fingerprints of video and audio hashes. Display-only settings must be off for these.
- Z80 lockstep differential tests and FUSE tests.

**Process isolation.** `Run-JaguarSweep.ps1` runs one process per title and kills it after 120 s with
no progress. The reason given is "nothing managed can interrupt a native frame".

**Cross-emulator runners.** `aihawk-tools/vjlr-runner` is a headless libretro C frontend that
produces the *same* run record (hashes, PNGs, state-replay verdict, CSV), so results compare across
emulators.

**Frontend through Lua.** The Cartographer capture used `speedmode`, `joypad.set`, `savestate.save`,
`client.screenshot` and `exit`.

**UI testing.** The UI is tested by reflection-loading `EmuHawk.exe` from PowerShell. There is no
UI-automation API.

## Debug and introspection services worth exposing remotely

| Service | Members |
|---|---|
| `IDebuggable` | registers get/set, `MemoryCallbacks`, `Step`, `TotalExecutedCycles` |
| `IMemoryCallbackSystem` | R/W/X callbacks by address and scope |
| `ITraceable` | per-instruction disassembly and register sink |
| `IDisassemblable` | disassembly |
| `IMemoryDomains` | named memory domains |
| `IStatable` | save/load state |
| `IInputPollable` | lag flag/count, input callbacks |
| `ICycleTiming` | cycle timing |
| `IDriveLight` | drive activity |

## What Vitrine's remote/test interface should minimally offer

1. **A headless host as a library API plus a CLI runner.** It must not be a mode of the GUI app.
2. **Deterministic lockstep stepping.** `step(n frames)`, `run_until(frame | cycle | pc | predicate)`
   and instruction step. Each step returns frame, cycle and lag. The emulator never advances
   unbidden.
3. **Input:**
   - Set or hold named buttons and axes for N frames.
   - Type a string on the machine's keyboard.
   - Upload a movie or input script.
   - Always go through the real poll path, and expose the controller definition.
4. **Observation:**
   - Framebuffer as raw pixels or PNG, plus a cheap stable frame hash on every step.
   - Audio samples or a hash.
   - Memory domains: bulk read/write and region hash.
   - Registers.
   - A raw-vs-display-processed switch.
5. **States:** save/load to a blob or a path, and a built-in replay-determinism check.
6. **Configuration:**
   - Load media, swap disks, reset.
   - Set sync and non-sync settings.
   - Explicit firmware resolution that fails loudly.
   - Typed run parameters.
7. **Process discipline:** exit codes, unthrottled mode, no audio or vsync dependency, a watchdog,
   and progress heartbeats.
8. **Subscribable debug events:** bus read/write/exec, frame start/end, input poll, state load.
   Callbacks must not re-enter mid-frame operations.
9. **One inbound, length-framed request/response protocol** (JSON control plus binary payloads, over
   TCP or WebSocket). An embedded Lua 5.4 uses the *same* API, so scripts and remote clients see
   identical primitives.
10. **A core-neutral run record** (JSON/CSV: per-frame hashes, PNG checkpoints, lag, fps, replay
    verdict), so results compare against reference emulators.
