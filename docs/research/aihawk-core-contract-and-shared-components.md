# AIHawk survey — core contract & shared components

Research note (2026-10-12). Paths are relative to `D:\Repos\AIHawk\src\` unless stated otherwise.
The anchors drift over time.

> **Note:** some AIHawk docs are stale. Both ZXHawk and CPCHawk now use `Z80AOpt<CpuLink>`.
> `LibFz80` is dead code. The AY (`Sound/AY391x.cs`), the tape deck (`Tapes/`) and the FDC
> (`Floppy/Upd765Fdc`) are already shared between the two cores. `Z80AOpt` is still a
> per-T-state micro-op interpreter (`CPUs/Z80AOpt/Z80A.cs:274`); the instruction-stepped rewrite is
> only proposed (`aihawk-docs/cores/instruction-stepped-z80-design.md`).

## 1. The core contract (`BizHawk.Emulation.Common`)

### `IEmulator` (`Interfaces/IEmulator.cs`)

| Member | Notes |
|---|---|
| `ServiceProvider` | See the service model below. |
| `ControllerDefinition` | Fixed for the life of the instance. |
| `FrameAdvance(IController, render, renderSound)` | `GetSamples` must still be drained when `renderSound` is false. |
| `Frame` | Frame counter. |
| `SystemId` | |
| `DeterministicEmulation` | A contract with movies. |
| `ResetCounters()` | |

### Service model

- `IEmulatorServiceProvider` provides `HasService<T>` and `GetService<T>`, which returns null when the service is absent.
- `BasicServiceProvider` auto-registers every `IEmulatorService` interface the core class
  implements. `Register<T>(helperObj)` adds services implemented by component objects, e.g. the ULA
  as `IVideoProvider`.
- Clients must degrade gracefully when a service is missing.

### `IVideoProvider`

- `int[] GetVideoBuffer()` returns ARGB `0xAARRGGBB`.
- Dimensions: `BufferWidth/Height` are the raw pixels; `VirtualWidth/Height` are the aspect-correct display size.
- Refresh rate: `VsyncNumerator/Denominator`, a rational value.
- `BackgroundColor`.
- Per core:
  - ZX: the ULA. Exactly 50 Hz. Gigascreen blending is display-only.
  - CPC: `CRTScreen`. 16 MHz / (1024·312) ≈ 50.08 Hz, with a 4:3 virtual height.

### `ISoundProvider`

- Two modes: Sync, which is mandatory, and Async.
- Methods: `GetSamplesSync(out short[], out nsamp)`, which returns interleaved stereo s16 at 44.1 kHz with `nsamp` = pairs, `GetSamplesAsync`, `DiscardSamples`.
- **How cores make sound:** they record timestamped deltas into band-limited synthesis, then at
  frame end call `EndFrame(clocks)` and read the samples. Two implementations:
  - `BlipBuffer`, the native blargg `blip_buf` via P/Invoke.
  - `BandLimitedSynth`, a managed 32-tap clone.
- ZX mix: beeper + tape + AY → `SyncSoundMixer(882)` → `DCFilter(512)`.
- CPC mix: tape + AY + printer DAC → its own `SoundProviderMixer`, with no DC filter.
- Turbo tape loading runs several machine frames per host frame and calls `DiscardSamples` on all
  but the last.

### `IInputPollable`

- `LagCount`, `IsLagFrame`, `InputCallbacks`.
- A lag frame is one in which input was not polled. On the ZX, `IsLagFrame = !InputRead`, and
  `InputRead` is set by a keyboard port read.

### `IStatable`

- `SaveStateBinary`/`LoadStateBinary`; `ITextStatable` adds a text form.
- Cores write a single `SyncState(Serializer)` that both reads and writes.
- `Serializer` (`BizHawk.Common/Serializer.cs`, 1328 lines):
  - **Binary mode is positional.** Names are ignored, arrays are length-prefixed, enums are written as int32.
  - Text mode writes `name value` lines with `[Section]` markers.
- ZX/CPC state layout:
  1. Machine type first; a mismatch rejects the load.
  2. The CPU.
  3. A section holding the machine state plus Frame, LagCount and IsLag.
  4. On load, re-point the memory-domain arrays.

### `ISettable<Settings, SyncSettings>`

- **Settings** can change at runtime and do not affect determinism: volume, monitor, blending.
- **SyncSettings** are fixed per instance and do affect it: machine, joysticks, border, tape speed. They are stored in movies.
- `Put*` returns dirty bits (`RebootCore`, `ScreenLayoutChanged`).
- Both are POCOs carrying `[DisplayName]/[Description]/[DefaultValue]`. The UI is auto-generated from them.

### `IMemoryDomains`

- Named domains: name, size, endianness, word size, peek/poke and bulk access.
- ZX exposes a "System Bus" through `ReadBus`/`WriteBus`, plus one domain per ROM/RAM bank.

### `IDebuggable`, `IDisassemblable`, `ITraceable`

- `IDebuggable`: registers as `{ulong value, byte bits}`, `SetCpuRegister`, `MemoryCallbacks`, `Step` (false on ZX/CPC), `TotalExecutedCycles`.
- `IDisassemblable`: the `Z80ADisassembler` tables.
- `ITraceable`: a sink of `(disassembly, registers)`. It is only hooked while enabled.

### `IDriveLight`, `IRegionable`, `ISaveRam`

- ZX/CPC use `ISaveRam` to persist **disk writes** as an overlay rather than modifying the image.

### `ControllerDefinition` / `IController`

- **Inputs are named:**
  - Bool buttons are strings; `^P(\d+) ` gives the player.
  - Axes carry a range, neutral value and constraint.
  - `CategoryLabels` group buttons for the UI.
- `IController.IsPressed(name)` / `AxisValue(name)`.
- **Keyboards are just ~55 bool buttons** ("Key 1", "Key Caps Shift"…).
- Meta-controls are also buttons, edge-detected by the core: Play/Stop Tape, Insert Next Disk, Reset, Power.
- The CPC definition is model-dependent: no keyboard on the GX4000, and light-gun axes 0..1024.
- Bk2 mnemonics come from `Bk2MnemonicLookup.cs`.

### Discovery & construction

- `[Core]` and `[CoreConstructor(systemId, Priority)]`, found by reflection in `CoreInventory`.
- `RomLoader` → `Database.GetGameInfo` chooses the system by extension or signature:
  - **TZX** → ZX only if the file starts with a Spectrum ROM block.
  - **SNA** → CPC on the "MV - SNA" signature.
  - **DSK** → `DSKIdentifier`.
- `CoreLoadParameters` carries:
  - `CoreComm`: firmware provider, `ShowMessage`, `Notify`.
  - `GameInfo`.
  - `Settings`, `SyncSettings`.
  - A **list of `Roms`** (multi-media loads).
  - A determinism request.
- Firmware comes from `GetFirmware(FirmwareID)`. A missing one throws `MissingFirmwareException`;
  ZX/CPC embed zstd-compressed ROMs.

**ZX construct order:**
1. Service provider.
2. Merge flux track files.
3. CPU and trace buffer.
4. Settings, then resolve determinism.
5. Controller definition.
6. Machine init, including firmware.
7. CPU link.
8. Register services.
9. Hard reset.
10. Memory domains.

## 2. Shared components used by ZXHawk & CPCHawk (`BizHawk.Emulation.Cores/`)

| Component | Path | ~Lines | Notes |
|---|---|---|---|
| **Z80AOpt** (both cores) | `CPUs/Z80AOpt/` | 4.9K | `Z80AOpt<TLink : IZ80ALink>`. Per-T-state micro-ops with BUSRQ/MEMRQ for contention. Implements Q, MEMPTR (including I/O block instructions) and `IoOnThirdMicrosecond` (CPC). **This is the source of Vitrine's Z80 port.** |
| Z80A (original) | `CPUs/Z80A/` | 5.1K | Supplies `IZ80ALink` (Fetch/Read/Write memory and hardware, FetchDB, OnExecFetch, IRQ/NMI/IRQACK) and the disassembler tables. |
| **AY391x PSG** | `Sound/AY391x.cs` | 860 | Derived from UnrealSpeccy. Band-limited stereo through `BandLimitedSynth`. Thin adapters in each core (on the CPC, reached through the PPI, and reg 14 = keyboard row). |
| BandLimitedSynth | `Sound/BandLimitedSynth.cs` | 174 | Managed blip_buf clone. |
| OneBitBeeper | `Sound/OneBitBeeper.cs` | 189 | Beeper / tape buzzer on `BlipBuffer`. |
| SyncSoundMixer | `Sound/SyncSoundMixer.cs` | 317 | N sync sources, with per-source volume. |
| **Tapes** | `Tapes/` | 1.5K | `TapeDeck`, `TapeDataBlock`, `TapeProtection`, `WavTapeDecoder`. Pulse blocks are timed against a 3.5 MHz reference, with a cycles ratio per machine. `ITapeHost` is the seam. |
| Tape format converters | ZX `Media/Tape/` (TZX 2.3K, TAP, PZX, CSW, WAV); CPC `CdtConverter` (1.9K) | | **CDT ≈ TZX**, so these are the first to merge in the port. |
| **Floppy** | `Floppy/` | 6.4K | `FluxDisk` (an MFM bitstream per track), `FloppyDrive` + profiles (EME-150/156, 3.5"), `Upd765Fdc` (1.8K) behind `IFdcHost`, `Wd1793Fdc` (Beta 128), and image converters (DSK/EDSK, IPF, HFE, SCP, KryoFlux, HxC, CT Raw, FDI, UDI, TRD, SCL, raw). Also `DiskProtection`. **Almost pure logic.** |
| Snapshots | ZX SZX, CPC SNA | | Not shared. |
| Core sizes | SinclairSpectrum ~15.5K, AmstradCPC ~19K | | |

## 3. Other common infrastructure

| Area | Contents |
|---|---|
| Sound | `BlipBuffer`, `DCFilter`, `SDLResampler`, `SimpleSyncSoundProvider`, `NullSound` |
| Input | `ControllerDefinitionMerger`, `InputCallbackSystem`, `SaveController` |
| Memory | `MemoryDomain*` impls, `RegistersMemoryDomain` |
| Debug | `MemoryCallbackSystem` (416), `CodeDataLog`, `TraceBuffer`, `VerifiedDisassembler` |
| Database | `Database` (extension/hash detection), `FirmwareDatabase` (SHA1, size, Ideal/Acceptable/Bad), `GameInfo`, `DSKIdentifier`, `IpfIdentifier` |
| `BizHawk.Common` | `Serializer`, `DeltaSerializer`, zstd |

## 4. The native-core pattern (`libHawk/MSXHawk`, for reference only, not reused)

- Header-only component classes owned by one `Core`.
- A flat `extern "C"` ABI over an opaque handle:
  - `create`/`destroy`
  - `load_bios`, `load`
  - `frame_advance(p, ctrl bytes, kb rows, render, sound) → lagged`
  - `get_video(argb*)`
  - `get_audio`: raw `(clock, delta)` pairs that the host feeds into a BlipBuffer
  - `save_state`/`load_state` into a fixed-size buffer, using positional cursor serialization
  - `peek(domain, addr)`
  - a trace callback
  - message length/copy
- The input is packed into bytes host-side, so the native core never sees button names.

## 5. Interfaces per core

**ZXHawk**

| Where | Interfaces |
|---|---|
| On the class | `IEmulator`, `IInputPollable`, `IDebuggable`, `ISaveRam`, `ISettable`, `ICodeDataLogger`, `IRegionable`, `IDriveLight` |
| Registered from helper objects | `ITraceable`, `IDisassemblable` (CPU), `IVideoProvider` (ULA), `ISoundProvider` (DCFilter over mixer), `IStatable`, `IMemoryDomains` |

Frame loop: `CPUMon.ExecuteCycle()` (contention, then `cpu.ExecuteOne()`) plus `TapeCycle()` until
`ULA.FrameEnd`.

**CPCHawk**

Same set as ZXHawk, minus `ICodeDataLogger`. Frame loop: `GateArray.Clock()` until `FrameEnd` or
`CRTScreen.Rolled`, with a minimum-cycle floor and a safety cap.

## Implications for Vitrine

- Keep the *shape* of the contract. Services are optional capabilities a core exposes and the host
  queries for; in C++ these are optional interface pointers.
- Keep named-button `ControllerDefinition` semantics, because movies need them. Give native code a
  packed fast path: resolve names to indices once at bind time.
- Keep band-limited delta synthesis (blip_buf, LGPL-2.1+) as the shared audio primitive.
- Keep the Sync/Settings split exactly, and the positional binary serializer with a bidirectional
  `sync()` visitor.
- The Floppy, Tapes and AY subsystems are nearly pure logic, so they port cleanly into `vitrine::devices`.
