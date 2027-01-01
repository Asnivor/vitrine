<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The media tool

The media tool without its window: what is open, what is picked, and everything that can be done with it. The window
shows what `view()` gives and says what was clicked. Vitrine and `vitrine-media` use the same.

| File | What it is |
|---|---|
| `media_desk.*` | MediaDesk, the whole of it |
| `media_desk_view.cpp` | what the window shows |
| `media_desk_show.cpp` | a file shown as a picture, a listing, text or a sound |
| `media_desk_look.cpp` | tracks, bytes, searching and comparing |
| `media_desk_sound.cpp` | a tape's sound |
| `media_desk_jobs.cpp` | checks and repairs, whole folders, hard disks divided and formatted |
| `open_medium.*` | an open image with the changes that aren't in its file yet |
| `byte_page.*` | bytes, looked at and changed |
| `file_view.*` | a file as what it is |

Tests: `media_desk_tests.cpp` in `tests/unit/host`.
