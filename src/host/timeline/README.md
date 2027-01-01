<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The session's timeline

Everything that a session has played: each frame's input, each change of media, and a state every few seconds. Going
back and playing on starts a new take beside the old one.

| File | What it is |
|---|---|
| `timeline.*` | the data only; the session feeds it |

See [`docs/session-timeline.md`](../../../docs/session-timeline.md). Tests: `timeline_tests.cpp` in `tests/unit/host`.
