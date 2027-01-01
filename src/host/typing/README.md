<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Typing

Vitrine types on a machine's own keyboard to load and start a medium. A movie records it as ordinary input.

| File | What it is |
|---|---|
| `typist.*` | types a script: letters, named keys, waits |
| `loading.*` | what is typed for each machine and kind of medium. tests/media/starts.txt names those that need nothing |
| `ace_tapes.*` | the names of a Jupiter Ace tape's files, which LOAD wants |
| `apple2_tapes.*` | which kind each record of an Apple II cassette is |
| `risc_os_desktop.*` | the program to start on a RISC OS disk |
| `st_desktop.*` | where an Atari ST's desktop shows a program, and the mouse that clicks it |

See [`docs/game-shelf.md`](../../../docs/game-shelf.md). Tests: `typing_tests.cpp` and `media_starts_tests.cpp` in
`tests/unit/host`.
