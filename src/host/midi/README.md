<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MIDI

What a machine sends out of its MIDI socket.

| File | What it is |
|---|---|
| `midi_file.*` | written as a Standard MIDI File |
| `roland_module.*` | played by a Roland MT-32 or CM-32L, which Munt emulates. It is no part of the machine, so states and movies hold nothing of it |

Tests: `midi_file_tests.cpp` and `roland_module_tests.cpp` in `tests/unit/host`.
