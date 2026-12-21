<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Emulation on its own thread (design)

Backlog 29 (2026-12-20). The user asked whether the UI pieces shouldn't be on a different thread. This page is the
design, and (below, "Built") what has been built of it.

## Built

**Stage 1** (2026-12-21): `frontend/emulation_thread.*`, the thread with its lock and the hand-off, unit-tested
(`[emuthread]`).

**Stage 2** (2026-12-21): the app runs the machine on it, by a lock rather than by wrapping every Session access:
- one mutex guards the Session and everything a frame touches; the main loop holds it for each pass, all but the
  wait for the display (`SDL_WaitAndAcquireGPUSwapchainTexture` in `render()`), which is where a slow present held the
  machine back; before taking it back the main thread hands off to a step that is waiting for it;
- the thread's step (`App::emulation_step`) runs the frames due through the same `step_emulation()` as before, so
  pacing, rewind, fast-forward, the A/V dump, drive sounds and Lua's frame hooks are unchanged;
- it runs only in plain play (`App::threaded_emulation`): the machine running, the clock or audio throttle, no Lua
  script, none of the dev options that act on the GUI from inside a frame, the debugger not stopped. Otherwise the
  main loop runs the frames as before. The Speed page's "Emulation thread" turns it off;
- the log says where the machine runs ("the machine runs on its own thread" / "the main thread") as it changes.

Checked: the Spectrum and the Amiga (The Chaos Engine) in real time over RDP at 4K, clock and audio throttles: no
underruns after start-up; the setting off and the VSync throttle behave as before (the VSync throttle on RDP's 32 Hz
display was already starved, as before); a Lua script runs on the main thread and the thread takes over when it ends.

The lock makes step 1 of the plan below (wrapping every access in `call`) unnecessary: the Session is only ever
touched with the lock held. What the lock doesn't give is the main thread's UI work (about 14 ms a pass) running
alongside the machine; stage 3 (the published status, posted input) is for that, if it is ever needed.

Measured (The Chaos Engine on an A1200, RDP at 4K, 32 Hz): the main thread holds the lock about 300 ms a second (the
panels, RmlUi and drawing; about 3.7 ms a pass) and waits for the display about 700 ms unlocked; the thread's steps take
about 390 ms a second and keep 50 frames a second with no underruns. The lock leaves the machine room to spare, so
stage 3 is not needed now.

## Why

Today one thread runs `App::run()`'s loop in turn: SDL's events, Lua, `step_emulation()` (the frames due), a dozen
panel updates, RmlUi, the debugger windows, and `render()`, which presents. Whatever one part costs, the others wait
for. Two cases found on 2026-12-21 (backlog 28):

- **Presenting** on a slow display: with VSync on, each present waited for RDP's 32 Hz virtual display, so a 50 Hz
  machine ran at 32 frames a second and its sound starved. Fixed for that case (mailbox presentation when the display
  is slower than the machine), but any long present still holds the machine back.
- **Work on the machine's side**: rewind captured the Amiga's 11 MB state every frame at 52 ms each. Fixed (bulk
  archive writes, no snapshot checksum, a capture-time budget), but a slow frame of any kind starves the sound for as
  long as it lasts.

Measured in a real-time run after the fixes (A1200, The Chaos Engine, RDP at 4K): emulation 245 ms a second, the UI
updates 14 ms, rendering 750 ms (mostly waiting on the swapchain). On a loaded or slow machine the shares move, and the
sound is only as steady as the slowest part of the loop.

## The shape

- **An emulation thread owns the `host::Session`.** It runs frames paced by the clock (or the sound card's queue, for
  the audio throttle), feeds the audio stream (SDL's audio streams take data from any thread), and publishes each
  finished frame's picture.
- **The main thread** keeps SDL's events, input, RmlUi, the debugger windows and rendering. It draws the newest
  published picture; it never waits for a frame, and the emulation never waits for a present.
- **The VSync throttle** (a frame per display refresh) stays as it is: the loop is paced by the display, so it runs the
  machine on the main thread, as today. The setting picks the model.

## Talking to the Session

The frontend touches the Session in about 300 places (media, states, movies, settings, the services behind the
panels). Moving all of them at once would be a rewrite, so the migration goes in two steps:

1. **Every access becomes a call into the emulation thread**: `emu_.call([&](host::Session& s) { ... })` queues the
   function, the emulation thread runs it between frames, and the caller waits for it (at most one frame, 20 ms). Code
   that read `session_->core()...` keeps its meaning, only wrapped. Nothing runs on the Session from two threads.
2. **The hot paths stop waiting**: the per-frame panel updates (drive lights and sounds, the tape and disk panels,
   the status line, the on-screen keyboard's held keys) read a **published status** the emulation thread fills after
   each frame (one struct, swapped under a mutex), and commands that need no answer (a key, a media change, a
   hotkey) are **posted** without waiting.

## What moves where

| Part | Thread | Notes |
|---|---|---|
| Frames, pacing, fast-forward, turbo, rewind | emulation | the clock throttle sleeps until the next frame is due |
| Input | main produces, emulation consumes | the main thread writes the newest `InputFrame` into a mailbox; each frame latches it (movies record what was latched, as now) |
| Audio | emulation | `AudioOutput` is fed after each frame, as today |
| Picture | emulation publishes, main uploads | a triple buffer of the core's frame (the main thread takes the newest, never a half-written one) |
| Lua | emulation | scripts run in lockstep with frames (`before_frame`/`after_frame`); their GUI calls are posted to the main thread |
| Movies, states, media, settings | emulation, by `call` | as step 1 above |
| Debugger | emulation, by `call` | halting stops the frame loop; the windows read through `call` while halted |
| Drive and tape panels, status | main reads the published status | step 2 |

## Determinism

Nothing changes for the machine: it still runs one frame at a time on one thread, with the input latched at the
frame's start. Movies, states and rewind behave as now. What changes is only when the host's side looks at it.

## Order of work

1. `EmulationThread` (frontend): the thread, its command queue (`call` and `post`), pacing for the clock and audio
   throttles, the input mailbox, the picture's triple buffer. Unit-testable with testcore.
2. Move `step_emulation()`'s frame running into it; wrap every `session_` access in `call`. Behaviour identical, one
   setting ("Emulation thread", on by default) to fall back.
3. The published status for the per-frame panels; posts for input and hotkeys.
4. Measure again on the RDP 4K setup: emulation and sound should no longer move with the present.
