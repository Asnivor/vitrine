# AIHawk survey — graphics, sound, input & the main loop

Research note (2026-10-12). Paths are relative to `D:\Repos\AIHawk\src\`.

> **Corrections to `aihawk-docs/architecture/04-frontend-and-tools.md`:**
> - This fork has **no DirectSound, DirectInput or XInput**. Host input is SDL2 gamepads plus a
>   per-OS keyboard/mouse reader.
> - Sticky/autofire is applied by an XOR adapter in the chain wiring (`InputManager.cs:79`), not
>   inside `RunControllerChain`.

## 1. Graphics

### IGL abstraction

`Bizware.Graphics/Interfaces/IGL.cs` is a small retained-resource interface. It covers:
- textures
- render targets (BGRA)
- pipelines (shaders)
- viewport and blending
- triangle-strip and 16-bit indexed draws

There are three backends: OpenGL (context via SDL2), D3D11 and GDI+ (no shaders). The default is
D3D11 on Windows; Unix uses OpenGL, falling back to GDI+.

### Frame path

1. `MainForm.Render()` checks for buffer or virtual size changes.
2. `DisplayManagerBase.UpdateSourceInternal` then:
   - resolves the aspect-ratio mode
   - uploads the ARGB buffer
   - **rebuilds and recompiles the filter chain every frame**
   - runs the chain through pooled render targets
3. Vsync is applied, and forced off during fast-forward or turbo.
4. `SwapBuffers`.

### Filter chain order (`DisplayManagerBase.cs:280-412`)

1. Source.
2. Optional dual-screen layout.
3. Padding: Lua padding, plus user crop applied as negative padding.
4. **Lua "emucore" surface**, at native resolution.
5. User prescale.
6. Retro shader: hq2x, scanlines, or a user `.cgp`.
7. Auto-prescale.
8. Bicubic passes.
9. `FinalPresentation`: scale, letterbox, and the None/Bilinear/Bicubic filter.
10. **Lua "client" surface**, at window resolution.
11. OSD.

### Retro shaders

- Presets are parsed from RetroArch-style `.cgp` files.
- Per-pass settings: shader, linear filtering, scale type and scale.
- **There is no Cg compiler.** Each preset resolves to backend-specific `.glsl` or `.hlsl` sources.

### Aspect ratio

- Four modes: None (buffer size), System (the core's virtual size), CustomSize, CustomRatio.
- Letterboxing uses aspect-fit at the minimum scale.
- **Integer mode** searches (x+1, y), (x, y+1) and (x+1, y+1) multipliers for the best match to the
  pixel aspect ratio. Axes can differ.
- The result is centred.
- Mouse input is mapped back with `UntransformPoint`.

### OSD

- Timed messages.
- Frame counter, with lag frames in the alert colour.
- Input display composited in four colours (previous movie frame / current / sticky / both).
- FPS, lag and rerecord counts, and subtitles.
- Bitmap-font renderer.

### Lua drawing

- Two surfaces, EmuCore and Client, each an ImGui `ImDrawList` renderer drawn to a texture and
  alpha-blended into the chain.
- **Retained:** content persists until cleared. `Discard()` drops pending calls.

### Screenshots

- The raw core buffer.
- The full chain rendered offscreen, optionally with OSD.
- Native resolution with Lua layers.

### A/V dumping

Writers implement `IVideoWriter`:

| Member | What it does |
|---|---|
| `SetMovieParameters(fpsNum, fpsDen)` | frame rate |
| `SetVideoParameters` | video format |
| `SetAudioParameters(44100, 2, 16)` | audio format |
| `AddFrame` | one video frame |
| `AddSamples` | audio samples |

Available writers: ffmpeg (an external process fed by a NUT stream on stdin), AVI, gif, image
sequence, jmd, wave.

There are two synchronisation strategies:
- **VideoStretcher** (default, "audio sync"):
  - Audio is written exactly as produced.
  - Video frames are dropped or duplicated so video follows the audio sample count (thresholds of
    0.4 and 0.9 of a frame).
- **AudioStretcher**:
  - Pulls exactly `rate * fpsDen / fpsNum` samples per frame.
  - Carries the fractional remainder forward.
  - Uses a sync→async adapter if needed.

While dumping:
- What you hear is the dumped audio.
- The core always renders, ignoring frameskip.

## 2. Sound

### Host format

Fixed at **44.1 kHz s16 stereo**.

### Backends

XAudio2 (Windows), OpenAL (all platforms), and a dummy. Each provides `CalculateSamplesNeeded`
(buffer minus queued) and `WriteSamples`. The default buffer is **100 ms**.

### Underruns

On underrun the backend pre-fills silence, leaving room for one frame, and resets resampler
history.

### Sync path: `SoundOutputProvider` (dynamic rate control, worth porting)

- Targets zero extra samples beyond what the device holds.
- **Dead band:** within ±5 ms it does nothing.
- **Soft correction:** outside the dead band, it applies a linear-interpolation resample spread
  over 240 frames, based on a power mean of a 20–60 frame history.
- **Hard correction:** beyond the hard limits (deficit greater than the device buffer, or surplus
  greater than 50 ms), it inserts silence or drops samples.
- **Rate learning:** over 60–300 frames it learns the core's real samples-per-frame against the
  advertised rate and rescales.
- **Rounding:** fractional rounding error is carried forward.
- **Empty frames:** it synthesises silence for consecutive empty frames.

### Async path

`BufferedAsync`: about one frame's worth of extra queue, capped at 4096.

### What drives timing

**By default the wall clock drives timing** (`ClockThrottle`), and audio is resampled to follow.
The optional `SoundThrottle` instead blocks until the device has room, so audio drives the loop.
Fast-forward and rewind fall back to the clock throttle.

### Behaviour per mode

| Mode | Behaviour |
|---|---|
| Fast-forward / rewind | Volume scaled (`SoundVolumeRWFF`) or muted. The resampler hard-corrects each frame. |
| Turbo | `renderSound = false` is passed to the core. |
| Frame advance | Optionally muted. |
| Pause | Feed silence and discard the buffer. |

## 3. Input

### Host side

- SDL2 gamepads, with axes converted to virtual buttons using deadzones.
- Keyboard and mouse via Raw Input, X11 or Quartz.
- A 2 ms polling thread produces Press/Release events with modifier masks into a locked queue.

### Bindings

- Bindings are strings: `"Z, J1 B1, Shift+X"`. `,` separates alternatives and `+` joins chords.
- Analog binds carry axis, deadzone and multiplier, mapped from −10000..10000 to the core's range.
- Autofire and rumble have their own bind tables.
- Defaults come from `defctrl.json`.
- Hotkeys are a separate controller. A priority option chooses whether input or hotkey wins on a conflict.

### Adapter chain (`InputManager.cs:58-84, 279-319`)

```
physical events -> ControllerInputCoalescer
  ActiveController.LatchFromPhysical          // bindings -> logical buttons/axes
  ActiveController |= ClickyVirtualPad        // one-frame clicks
  AutoFireController.LatchFromPhysical
  [autohold/autofire hotkey held: pressed buttons toggle sticky]
  ActiveController.Overrides(ButtonOverrideAdapter)    // Lua joypad.set (one frame)
Udlr adapter (opposing-direction policy) <- Active OR AutoFire
MovieIn  = Udlr XOR (StickyHold OR StickyAutofire)
MovieOut = MovieIn (no movie / recording) | Bk2Controller(log frame) (playing)
ControllerOutput = MovieOut -> core.FrameAdvance
```

- Recording captures `MovieOut.Source` before the frame.
- `joypad.set` lasts exactly one frame (it is cleared by `FrameTick`).
- Movie playback outranks Lua.

## 4. Main loop

### `ProgramRunLoop`

Runs on the UI thread. Each iteration:
1. `ProcessInput`.
2. Mouse mapping.
3. `RunControllerChain`.
4. Lua `ResumeScripts(false)`.
5. Tool update.
6. `StepRunLoop_Core`.
7. `Render`.
8. `StepRunLoop_Throttle`.
9. Pump WinForms.

### `StepRunLoop_Core`

**Deciding whether to run a frame:**
- **Frame advance:**
  - The first press pauses and runs one frame.
  - Holding past 500 ms switches to continuous "frame progress".
  - Releasing pauses again.
- **Rewind:** loads the state at frame N−2, then runs one frame so the framebuffer is fresh.
  TAStudio can take over rewind.

**Running a frame, in order:**
1. Clear GUI text, cheats, virtual-pad tick, and the override `FrameTick`.
2. Tools before → **Lua `onframestart`**.
3. **Rewinder capture**, before the frame.
4. Volume.
5. **`MovieSession.HandleFrameBefore`**: latch or record.
6. **`core.FrameAdvance(ControllerOutput, render, renderSound)`**.
7. **`MovieSession.HandleFrameAfter`**: end-of-movie handling. Rewinding while recording truncates
   the movie and bumps the rerecord count.
8. Autofire counters.
9. Tools after → **Lua `onframeend`** → resume the `frameadvance` waiters.
10. FPS.
11. Pause-on-frame.
12. Optional run-ahead preview.
13. A/V dump.

`Sound.UpdateSound` always runs at the end.

### Throttle (`Throttle.cs`)

**Speed settings**
- Normal speed is 100%. Fast-forward is 400%.
- Rewind speed is divided by the rewind frequency, with a 5% floor.
- The target rate is the core's vsync rate.

**Sleeping**
- Sleeps the remaining frame time minus 1 ms, and yields for gaps under 2 ms.
- After more than max(3, audio deficit) missed frames, it resyncs instead of catching up.
- `timeBeginPeriod(1)` on Windows.

**Frameskip**
- `FrameSkip` is a maximum.
- Auto-minimise uses a PID controller.
- Skipped frames still run the core with `render = false`.

**Turbo**
Unthrottled, frameskip on, and no sound rendering.

## 5. Config, firmware & paths

### `config.ini`

- JSON despite the extension, written with Newtonsoft `TypeNameHandling.Auto`.
- Version-checked. A corrupt file is regenerated.
- Per-core settings are stored as JSON keyed by core.

### Firmware

- `FirmwareDatabase` is a hard-coded table of records: (system, id) with options (SHA1, size,
  status).
- `FirmwareManager` resolves them:
  - Scans the firmware directory, hashing only files whose size matches a known size.
  - Picks the best-status match.
  - Applies user overrides.
- A missing required firmware raises an exception. The UI then offers the firmware dialog and
  retries the load.

### Paths

- `(system, type, path)` entries, with a global fallback.
- `%exe%` and `%rom%` tokens.

## 6. Portability

| | Parts |
|---|---|
| **Windows-only** | D3D11, XAudio2, Raw Input, `timeBeginPeriod`, DPI APIs, AVI/VfW |
| **Portable** | GL via SDL2, OpenAL, SDL gamepads, X11/Quartz, all of `Client.Common` (chain, `.cgp`, sound buffering, input chain, config, firmware), the ffmpeg pipe |
| **Pervasive** | WinForms and System.Drawing: the loop pumps WinForms, the controls are WinForms, and the Lua `DrawString`/`Font` APIs use System.Drawing |

## Implications for Vitrine

- **GPU:** use SDL3's GPU API, which maps to Vulkan, Metal and D3D12, with a declarative filter
  chain in the same order as above. **Cache the compiled chain** and rebuild it only when the
  inputs change.
- **Shaders:** author them once and cross-compile with SDL_shadercross/SPIR-V. If RetroArch shader
  compatibility is wanted, target slang presets rather than Cg.
- **Audio:**
  - One fixed host format (48 kHz float is the modern default; 44.1 kHz s16 matches AIHawk).
  - Port the `SoundOutputProvider` DRC algorithm, driven from `SDL_GetAudioStreamQueued`.
  - Keep the wall clock as the default throttle.
- **Input:**
  - A polled event queue.
  - Bindings as strings using the `,` / `+` grammar.
  - A **composable adapter chain** with the movie stage last before the core.
- **A/V dump:** keep the VideoStretcher default for longplays, and keep the ffmpeg-pipe approach
  (or link libav*).
