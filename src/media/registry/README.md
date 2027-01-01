<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Known formats

Every format of file that Vitrine knows: its name, its extensions and the machines that use it. Each core's media
slots and the media library go by this list.

| File | What it is |
|---|---|
| `formats.*` | the list, and what a file could be, the likeliest first, with how sure that is. Two answers that are as likely are both given |

A new extension of a core's slot needs its line here. Tests: `slot_tests.cpp` and `media_tests.cpp` in
`tests/unit/media`.
