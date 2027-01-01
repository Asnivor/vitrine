<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Host

Everything between a machine and its user that needs no window. `Session` owns a core and gives it its firmware, media and
input; the GUI, `vitrine-cli`, Lua and the tests all go through it. Nothing here includes a core.

| File or folder | What it is |
|---|---|
| `session.*` | `Session`: a machine's life, frames, input, media, states, rewind, movies, dumps |
| `runner.*` | a run described well enough to compare two builds |
| `config.*`, `core_settings.*` | the user's settings, and a core's among them |
| `audio_rate_controller.*` | keeps the sound in step with the computer's own clock |
| `frame_digest.*`, `input_generator.*`, `startup_screen.*` | fingerprints of frames, random input for tests, pictures for the start screen |
| `artwork/` | box art, found by a tape's or disk's checksum |
| `avdump/` | video dumps: the writers for each format, ffmpeg, movies made into videos |
| `catalogue/` | what the cores say about themselves, for the website |
| `debug/` | breakpoints and watchpoints, RAM Search and RAM Watch |
| `firmware/` | finds the ROMs that a core declares |
| `input/` | from the computer's keys and pads to a machine's controls |
| `media/` | media files, queues, sets of disks, changes to large images; `desk/` is the media tool without its window |
| `midi/` | MIDI files, and the MT-32 |
| `movie/` | recording and playing `.vtm` movies |
| `printer/` | what a printer of dots has printed |
| `program/` | which files the desktop opens with Vitrine, and one running copy at a time |
| `rewind/` | the store of states for rewinding |
| `screen_artwork/` | the user's own pictures behind and before a screen, and which game each is for |
| `shelf/` | games in folders, which machine each is for, and starting one |
| `state/` | savestate files and their packing, and the file of saved games (batteries, memory cards) |
| `testrom/` | runs the test ROMs of `tests/roms` |
| `timeline/` | the moments of a session, to go back to |
| `trace/` | instruction traces written to a file |
| `typing/` | what is typed at a machine to load a medium |
| `video/` | the beam's place, how a recording is filmed, cropping |

Much of the behaviour follows BizHawk; the head of each file that was ported says so. The tests are in `tests/unit/host`.
