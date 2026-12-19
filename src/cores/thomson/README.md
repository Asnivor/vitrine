<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Thomson TO and MO

The Thomson core covers TO7, TO7/70, TO8, TO8D, TO9, TO9+, MO5 and MO6 models. See
[`docs/thomson.md`](../../../docs/thomson.md) for machines, settings, firmware, media, hardware, tests and open
items.

## Where it comes from

MAME supplies the Thomson keyboard, machine/video, cassette/disk formats and THMFC1 controller. The derived
files carry BSD-3-Clause notices and Antoine Mine/Olivier Galibert/AJR copyrights. All corresponding rows are
in `THIRD-PARTY-NOTICES.md`; Vitrine wrappers and remaining code are GPL-3.0-or-later.

| File | What it holds |
|---|---|
| `thomson.cpp/.h` | Core factory, model selection, controllers, media and services. |
| `machine.cpp/.h` | M6809/bus/memory and Thomson peripheral wiring. |
| `keyboard.cpp/.h`, `key_link.cpp/.h` | MAME-derived keyboard, joystick and extension-link matrices. |
| `video.cpp/.h` | EF9345-style/TO-video rendering and MAME-derived timing. |
| `cassette.cpp/.h` | Thomson cassette format and waveform handling. |
| `disk.cpp/.h`, `thmfc1.cpp/.h` | Disk geometries and MAME-derived Thomson controller implementation. |
| `tests/` | Catch2 boot, disk and second-generation tests. |

The core uses M6809, PIA 6821/6846, EF9345, CRT monitor, tape formats, THMFC1 and floppy-drive components
from `src/devices/`.
