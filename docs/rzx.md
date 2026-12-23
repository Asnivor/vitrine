# RZX input recordings (ZX Spectrum)

The user's request (2026-10-14): RZX support, both recording and playback, as other Spectrum
emulators have. Playback starts paused, with a notice that it is RZX playback, so that a video or a
movie can be started first. RZX lives in a new **core-specific menu**, whose name and items change
with the core. At the user's suggestion, it opens from the system's name ("ZX Spectrum") at the left
of the menu bar, which was already there.

## The format

The specification is RZX revision 0.13 (https://worldofspectrum.net/RZXformat.html). A file is
`RZX!`, a version and flags, then blocks:

| Block | Contents |
|---|---|
| `0x10` creator | the emulator's name (20 bytes) and version |
| `0x20`/`0x21` | security information and signature: skipped, not checked |
| `0x30` snapshot | flags (bit 0: kept in another file, bit 1: zlib), the extension (`z80`, `sna`, `szx`), the length, the snapshot |
| `0x80` input recording | the frame count, the T-state counter at the start, flags (bit 0: protected, bit 1: zlib), the frames |

Each frame is the count of opcode fetches before its interrupt (R's steps, prefixes included, the
interrupt's own excluded), the count of port reads (`0xFFFF`: the last frame's again), and the
values. A file can hold several segments, each a snapshot and the frames after it.

Vitrine reads all of this (`devices/storage/snapshot/zx_spectrum/rzx.{h,cpp}`) except external snapshots and
protected (encrypted) input. It writes a creator block (`Vitrine 0.1`) and each segment's `.z80` and
input block, compressed, with repeated frames written as repeats.

## How playback and recording work

- **The fetch counter.** The Z80 counts M1 opcode fetches in `FetchCount`, wherever it steps R,
  except when an interrupt or NMI is taken. The system clears the counter and keeps it in its own
  state.
- **Frames end at an instruction boundary.** The CPU calls an optional `OnInstructionEnd` hook where
  it samples the interrupt. An RZX frame ends there.
- **Playing:**
  - A frame ends at the first boundary once the frame's fetches are done. The interrupt is offered
    there and at no other boundary, so it is lost if interrupts are off.
  - The ULA raises none of its own. The rest of the picture is drawn, and the next frame starts with
    the ULA where its interrupt would be.
  - Every port read returns the next recorded value; the hardware isn't read. As in Fuse
    (libspectrum), a frame must read exactly the values it recorded: more or fewer means playback
    is out of step. It stops there, says which, and the machine carries on live.
  - The controller is ignored.
- **Fuse's interrupt rules.** RZX files in practice follow Fuse, so Vitrine does too (Fuse's
  `z80/z80.c` and `spectrum.c` were read for reference; no code was taken):
  - Just after an EI, a player takes the interrupt all the same, unless the next frame has four
    fetches or fewer. Such a frame is the recording's own late interrupt, so the interrupt waits one
    more instruction.
  - A recorder ends a frame at the first boundary after the ULA raises the interrupt. If the
    interrupt isn't taken there but is taken while the ULA still holds it (after an EI, say), the
    recorder ends another, short frame where it is taken.
- **Recording:**
  - It starts from a snapshot taken at the next instruction, in ROM or RAM.
  - The machine keeps each frame's port values in a buffer allocated when recording starts. The host
    (`Session::run_frame`) collects them after every frame, so `run_frame` allocates nothing.
  - A reset while recording starts a new segment from a new snapshot, since an RZX file can't
    express a reset.
  - A savestate loaded while recording winds the recording back to the state's frame. If that is
    before the recording began, it begins again.
- **States:** playing is part of the state (which recording, by hash, and the position), so rewind
  and savestates work during playback. Recording is not part of the state.
- **A medium:** the recording goes in a media slot (`rzx`, applied at once like a snapshot). A
  Vitrine movie recorded during playback logs it in `Media.txt` like any medium, and plays back with
  it.

## Where it is

| Layer | What |
|---|---|
| `emu::InputRecording` (ServiceId 13) | format and extension, the slot, playback status, stop playback, start/collect/finish recording |
| Lua | `rzx.play(path)`, `rzx.status()` (`loaded`, `playing`, `frame`, `frames`, `outofstep`, `creator`, `recording`), `rzx.stop()`, `rzx.record()`, `rzx.takeover()`, `rzx.finish(path)` |
| CLI | `vitrine-cli run --core zxspectrum --media <slot>=game.rzx` plays one (the slot is the last: 2 on a 48K or 128, 3 on a +3) |
| GUI | the core menu (click **ZX Spectrum** at the left of the menu bar): Play RZX recording…, Stop RZX playback (play on from here), Take over (play on and record, keeping the RZX so far), Record RZX from here, Stop RZX recording and save…, then Tape to +3 disk…, the panels and the machine's settings |
| GUI | a dropped `.rzx` plays the same way. Playback switches to the model the recording was made on, shows its first picture paused under a notice (frames, creator), and the HUD badge counts frames |

## Test files

These come from archive.org's `rzxarchive` collection (3189 files), downloaded to the gitignored
`tests/data/local/rzx/` (and `sample/`, 40 picked at random). Between them they cover:
- SPIN 0.3, 0.5 and 0.6, Spectaculator 52 to 80, and Fuse;
- the 48K, the 128 and the +3;
- one to six segments.

**Results (2026-10-14):** 53 files, each played on the model it was recorded on, all in step. 41 of
them were stopped at 15,000 frames to keep the run short; the other 12 played to their end, among
them:
- Head over Heels (Fuse), all 174,364 frames;
- Robocop (SPIN 0.3), all 38,881 frames;
- Myth (SPIN 0.5, six segments), all 100,151 frames.

Recordings made in Vitrine, with a state loaded mid-recording, play back in step to the same picture
(`rzx_tests.cpp`).

The user's view is that SPIN fails many of the community test suites in several places, so a SPIN
recording that loses step is SPIN's inaccuracy before it is Vitrine's, and it is not worth chasing.
Vitrine applies Fuse's fixes for other emulators' recordings, chosen by the creator block:
- **SPIN 0.5: a port read made just after a frame's boundary, stored in that frame.** If a frame
  ends with exactly one value left over and interrupts on (as they were at the boundary, before
  the interrupt is taken), that value is the next frame's first read.
- **SPIN 0.5: saving to tape.** On a 48K, while the ROM's SA-BYTES runs (PC &04C2 to &053F), a
  frame's leftover values are dropped rather than counted against it, until the PC leaves.
- **Spectaculator before 6.25** (major version below 62, or 62 before build 550) emulated a CMOS
  Z80, so playback uses one. The Z80's CMOS mode:
  - `OUT (C),0` writes &FF;
  - SCF and CCF take bits 3 and 5 from A alone;
  - there's no LD A,I / LD A,R parity quirk.

  From 6.25 the CPU was the user's choice, so an out-of-step message says the file was recorded
  with Spectaculator, where the CPU (NMOS or CMOS) was selectable.
- **Fuse before 0.7** didn't restore R's top bit when loading a snapshot, so it's cleared.

**Found on the way:** a snapshot applied mid-session (an RZX segment, or a `.z80` dropped onto a
running machine) reset the CPU's cycle count. The frame is measured in that count, so the next frame
ran from a huge negative position and the machine crashed. The count now runs on across the reset.

**Taking over.** While a recording plays, "Take over" (the core menu, Lua `rzx.takeover()`,
`InputRecording::take_over_recording`) stops it where it is and records on, keeping it. The
finished file holds the recording's segments and frames up to that point, then the new play, with
no new snapshot: the next frame simply counts on from the last one played. Stopping playback (by
hand, at its end or out of step) now also withdraws the interrupt it offered at its last boundary,
which could otherwise have been taken once more by the machine playing on.

## Open

- ~~Rollback: Fuse's bookmarks within a recording.~~ Covered (checked 2026-10-15): Fuse's bookmarks
  are snapshots to return to while recording, the frames after them dropped. In Vitrine any
  savestate load while recording, rewind included, winds the recording back to that frame
  (`rzx_rewind_recording`), so the finished file is the play that was kept.
- Spectaculator's +D compatibility fix: Vitrine has a +D now (2026-10-16), but what the fix was isn't found (searched
  2026-10-30: libspectrum's documentation only says it reads +D snapshots, read-only). Wanted: an RZX of a +D
  session, or Spectaculator's notes.
- ~~A user setting for a CMOS Z80, as Fuse has.~~ Done 2026-10-15: the machine settings' "Z80"
  (NMOS or CMOS). A recording plays on the CPU it was made on and the machine goes back to the
  setting's afterwards.
