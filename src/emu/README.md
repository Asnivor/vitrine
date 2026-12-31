<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The core contract

What a machine is to the rest of Vitrine. A core implements `Core` and is made by a `CoreFactory`; the host knows no core by
name. Virtual calls belong here, once a frame, and not inside a core.

| File | What it is |
|---|---|
| `core.*` | `Core`, `CoreFactory`, the firmware, models and presets that a core declares |
| `controller.*` | the controls that a core has, by name and in a fixed order |
| `services.h` | what a core may offer besides: memory domains, a debugger, media slots, a printer, sound for each chip |
| `settings.*` | settings and their schema: sync settings, which are part of a movie, and settings that may change at any time |
| `state_archive.*` | reading and writing a state, in named and numbered sections |
| `media_queue.*` | the media in a slot and which one is in |
| `midi_module.h` | a sound module on a machine's MIDI socket |
| `types.*` | frames of picture and sound |

The rules for writing a core are in [`docs/development.md`](../../docs/development.md).
