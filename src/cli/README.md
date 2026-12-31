<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# vitrine-cli

The headless runner. It does everything through `host::Session` and the same libraries as the window, so whatever the GUI
can do can be tried and tested here.

| File | What it is |
|---|---|
| `main.cpp` | the commands: running and recording, checking determinism, movies, dumps, the shelf, the jukebox |
| `media_command.*` | `media`: what a file is and what is on it |
| `media_edit_command.*` | copying from one image to another, and changing a tape's blocks |
| `media_job_command.*` | checking, repairing and formatting, and whole folders at once |
| `media_look_command.*` | tracks, bytes, searching and comparing |

The commands are listed in [`docs/development.md`](../../docs/development.md); the media commands are described in
[`docs/media-library.md`](../../docs/media-library.md).
