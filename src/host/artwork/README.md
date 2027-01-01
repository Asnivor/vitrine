<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Box art

Covers and scans of tapes and disks for a game that the user has, found by the MD5 of its tape or disk. They are
fetched when wanted and kept in the user's folder; Vitrine comes with none.

| File | What it is |
|---|---|
| `artwork_service.*` | where a medium's artwork is looked up, and the folder that keeps it |

The pictures behind and before a screen are another matter: `host/screen_artwork`. Tests: `artwork_tests.cpp` in
`tests/unit/host`.
