# AIHawk survey — movies, savestates & rewind

Research note (2026-10-12). Paths are relative to `D:\Repos\AIHawk\src\`. AIHawk has **no fork changes** to the
movie, savestate or rewind code. All of this is upstream BizHawk behaviour.

> **Corrections to `aihawk-docs/tas/`:**
> - The default `MovieEndAction` is **Pause**, not Finish.
> - The doc describes `VBAStyleMovieLoadState` backwards. See §2.

## 1. The `.bk2` format

### Container

A `.bk2` is a plain zip, and savestates use the same container (`savestates/ZipStateSaver.cs`).

**Layout**
- Entries sit at the zip root.
- The first two entries are always:
  - `BizState 1.0`, containing the text `3` (container sub-version 1.0.3);
  - `BizVersion.txt`, containing the emulator version.

**Compression**
- Binary lumps are zstd-compressed and named with a `.zst` suffix. The zip entry itself is then
  stored uncompressed.
- Text lumps use deflate.
- Levels: zstd level = `2n+1`. Movies default to n = 2; states default to n = 1.
- On load, entries are matched by the name up to the first `.`, trying the plain name and then
  `name.zst`.

### Entries

| Entry | When | Content |
|---|---|---|
| `Header.txt` | always | One `Key Value` per line. The first space splits key from value; the first occurrence of a key wins. |
| `Comments.txt` | always | One comment per line. |
| `Subtitles.txt` | always | `subtitle <frame> <x> <y> <duration> <AARRGGBB> <msg>` |
| `SyncSettings.json` | always | One line of type-tagged JSON (`{"o":{"$type":"…"}}`). **This is .NET-specific.** |
| `Input Log.txt` | always | See below. |
| `Core.bin.zst` / `CoreText.txt` | when the movie starts from a savestate | The raw core state used as the anchor. |
| `Framebuffer.bmp` | anchored, optional | A screenshot. |
| `MovieSaveRam.bin.zst` | when the movie starts from SaveRAM | The SaveRAM blob. |

### Header keys

- `emuVersion`, `OriginalEmuVersion`
- `MovieVersion` = `BizHawk v2.0.0`
- `Platform`, `GameName`, `Author`, `Core`, `rerecordCount`
- `StartsFromSavestate`, `StartsFromSaveRam`
- `SHA1`, which may actually hold any hash
- `PAL`
- `CycleCount` + `ClockRate`, which give a precise length and are written only when the movie is at its end
- `VsyncAttoseconds`
- One `<System>_Firmware_<Name>` = hash entry for each firmware used

### Input log

```
[Input]
LogKey:#Reset|Power|#P1 Up|P1 Down|...|
|..|U.....BA|
[/Input]
```

**Storage**
- In memory, the log is a list of strings, one per frame. `FrameCount == Log.Count`.

**LogKey**
- The LogKey lists groups. Group 0 holds console buttons; group N holds the controls with a `P<N> ` prefix.
- Within a group, **axes come first**, then bool buttons.
- **On playback the LogKey, not the core, decides the column order.**

**Frame lines**
- Each group is delimited by `|`.
- An axis is written as `value.PadLeft(5) + ","`.
- A button is written as its mnemonic character, or `.` when not pressed.

**Mnemonics**
- Mnemonics come from `Bk2MnemonicLookup` (system overrides, then the base table, then a one-character name, then `!`).
- **When parsing, only position matters.** Any character other than `.` counts as pressed.

## 2. Movie session state machine

**Modes**
- `Inactive`, `Play`, `Record`, `Finished`.
- `ReadOnly` belongs to the *session*. It defaults to true, and a new recording sets it false.

**Input chain**
- The movie sits last in the input chain. `MovieOut` comes from user input or from the log line at
  the **pre-advance `Frame`**.
- Each frame runs `HandleFrameBefore` → `core.FrameAdvance` → `HandleFrameAfter`.

**Per mode**

| Mode | Behaviour |
|---|---|
| Inactive | User input. |
| Finished | If `Frame < FrameCount`, switch to Play. Otherwise user input. |
| Play | The log line at the current frame. At the end of the movie, `MovieEndAction` applies: Stop, Record, Pause (the default) or Finish. |
| Record | User input, written to the log at index = the pre-advance frame. |

**Savestates during a movie**

- **Saving:** the state's `Input Log.txt` holds `Frame N` followed by the **entire** movie log.
- **Loading:**
  1. **Timeline check** (read-only mode only): the first N lines of the state's log must match the movie, and N must not exceed the movie's length unless the movie is Finished.
  2. The core state is loaded.
  3. Then:
     - **Read-only:** switch to Play. The movie's log is left alone.
     - **Read-write:** switch to Record. The movie's log is **replaced** by the state's log and truncated to N. With `VBAStyleMovieLoadState` set, the truncation is deferred until the next recorded frame. The rerecord count goes up by one.
- Loading a state during a movie clears the rewinder.
- Each movie gets its own quick-save slots: `<Game>.<Core>.<movie>.QuickSave<n>.State`.

**Rerecords** are counted on a read-write state load, once per rewind burst while recording (which
also truncates the log), and on TAStudio invalidation.

**Lag** comes from the core's `IsLagFrame`. A plain `.bk2` stores **no lag data**; only `.tasproj`
does.

**Starting a movie**
1. The system ID must match.
2. The movie's `Core` is forced as the preferred core.
3. The core is rebooted with `deterministic = true` and the movie's SyncSettings.
4. The anchor state and SaveRAM are loaded.
5. `ResetCounters()` is called.

A hash mismatch only produces a warning.

## 3. Savestates

**Contents of a `.State` zip**

| Entry | When |
|---|---|
| `Core.bin.zst` / `CoreText.txt` | always |
| `Framebuffer.bmp` | optional; halved if it is at least 128K pixels |
| `SyncSettings.json` | if the core has sync settings |
| `Input Log.txt` | if a movie is active |
| `UserData.txt` | always |
| `LagLog` | `.tasproj` only |

**Load order**
1. Version check (only a prompt).
2. **Exact string compare of the SyncSettings JSON.** A mismatch rejects the state.
3. Movie timeline check.
4. Core load.
5. Movie handling.
6. Framebuffer and user data.

**Contract**
- `IStatable` is `SaveStateBinary`/`LoadStateBinary` plus `AvoidRewind`.
- **Counters (`Frame`, `LagCount`, `IsLag`) are part of the core state.** The movie indexes the log
  by `Frame`.
- `SyncDelta` provides XOR/RLE storage for writable regions that are mostly ROM.

## 4. Rewind

**Interface and creation**
- `IRewinder` provides `Capture(frame)`, `Rewind(frameToAvoid)`, `Suspend/Resume/Clear`, `RewindFrequency` and `FullnessRatio`.
- A rewinder is created only when:
  - the core has savestates;
  - rewind is enabled;
  - the core is not `AvoidRewind` (unless slow states are allowed);
  - TAStudio is not controlling rewind.

**Each frame**
- **Capture** happens *before* the frame.
- **Rewind** loads the newest state that is older than `Frame-1`, then runs one frame so there is a
  fresh framebuffer.
- During recording, a rewind truncates the log and adds a rerecord.
- Speed is `speed / RewindFrequency`, with a 5% floor. Audio follows the RWFF volume setting or is
  muted.

**`ZwinderBuffer`**
- **Storage:**
  - One ring whose size is a power of two in MB, held in memory or in a temp file.
  - An index ring of 16384 `{start, size, frame}` entries.
- **Writing:** the core serializes straight into the wrapping ring stream. When the oldest states
  would be overrun, they are evicted.
- **Adaptive interval:** `ceil(TargetFrameLength / (BufferSize / lastStateSize))`. In other words,
  it aims to cover about 600 frames whatever the state size.
- **Compression:** optional zstd level 1 per state.

**The two rewinders**
- **`Zwinder`** stores full states.
- **`ZeldaWinder`** stores **reverse deltas**:
  - It keeps the newest full state as the master.
  - In the background it stores each previous state as runs of differing and unchanged 32-bit words.
  - Rewinding patches the master backwards.

**Config defaults**

| Option | Default |
|---|---|
| `Enabled` | true |
| Buffer size | 512 MB |
| `TargetFrameLength` | 600 |
| Fixed interval | 5 |
| `UseCompression` | false |
| `UseDelta` | false |
| `AllowOutOfOrderStates` | true |
| Backing | Memory |

**TAStudio greenzone (`ZwinderStateManager`)**

Tiers:

| Tier | Size | Target frames |
|---|---|---|
| current | 256 MB | 500 |
| recent | 128 MB | 2000 |
| gap-filler | 64 MB | 125 |
| reserved | — | — |

- The reserved tier is a dictionary. It holds frame 0, the frames before markers and branches, and "ancient" states.
- A state evicted from current moves to recent. A state evicted from recent or gap-filler is kept as ancient if dropping it would leave a gap larger than 5000 frames.
- Lookup finds the closest state at or below a frame.
- On disk it is the `GreenZone.zst` lump.

## 5. Determinism requirements for cores

- `DeterministicEmulation` is requested whenever a movie is queued. In that mode the core must not
  use speed hacks that change state.
- **SyncSettings** are fixed per instance and stored in both the movie and each state.
  **Settings** are cosmetic.
- **The state must be complete**, including the counters. `ResetCounters()` must zero them.
- **No hidden inputs:**
  - Any clock must be derived from frames or from sync settings.
  - Power-on RAM must be a fixed pattern (CPCHawk already does this) or seeded from SyncSettings.
  - Any RNG must be seeded and saved in the state.
  - There must be no free-running threads.
- Lag means "the game did not poll input this frame".

## 6. `.tasproj` (for later)

A `.tasproj` is a `.bk2` plus these extra entries:
- `GreenZoneSettings.json`
- `LagLog.json.zst`
- `Markers.txt`
- `ClientSettings.json`
- `VerificationLog.txt`
- `Session.json`
- `GreenZone.zst`
- `Branches/{Header,CoreData,InputLog,FrameBuffer,CoreFrameBuffer,Markers,UserText}<i>.*`

`MovieVersion` is `BizHawk v2.0 Tasproj v1.1`.

## What `.bk2` compatibility can mean for Vitrine

Vitrine's ZX and CPC cores are *different cores*. Existing AIHawk movies and states **will not sync**
to them, and core states and the .NET-typed SyncSettings JSON cannot carry over. What *can* be kept:

- **The same zip layout.** That includes `BizState 1.0` = `3`, the header keys, the LogKey/mnemonic
  input log, and frame semantics (log index = pre-advance frame; lag = no poll).
- **Identical control names and ordering** to ZXHawk/CPCHawk. Then movie *input* written by one can
  be replayed on the other, as long as the emulation matches, which is a useful cross-check during
  the port.
- **A Vitrine-specific SyncSettings JSON** (plain keys, no `$type`), identified by a `Core` header
  value of `Vitrine.ZXSpectrum` etc.
