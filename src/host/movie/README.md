<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Movies

Recording a play session and playing it back (`.vtm`).

| File | What it is |
|---|---|
| `movie.*` | a movie: its settings, its media changes by SHA-1, its input |
| `chapters.*` | named places in a movie, which its videos have as chapters |
| `input_log.*` | the input as text, with BizHawk's letters for the controls |
| `movie_session.*` | recording, playing and carrying on from a state, as BizHawk does |

Tests: `movie_tests.cpp` in `tests/unit/host`.
