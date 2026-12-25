<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Snapshots

A machine's memory and registers as a file. Each reader only says what the file holds: its core puts that into the machine,
and the media library (`src/media/contents/snapshots.cpp`) shows it. `z80_registers.h` is the registers most of them have.

| Folder | Files | Where it came from |
|---|---|---|
| `zx_spectrum/` | `.sna`, `.z80`, `.szx` (read and written), `.rzx` recordings | Vitrine's own, from the public descriptions; was `src/cores/zxspectrum/media` |
| `cpc/` | the Amstrad CPC's `.sna`, versions 1 to 3 | was `src/cores/amstradcpc/machine.cpp` |
| `ace/` | the Jupiter Ace's `.ace` | MAME `jupace.cpp` (BSD-3-Clause); was `src/cores/jupace/jupace_snapshot` |
| `galaksija/` | `.gal` | MAME `galaxy.cpp` (BSD-3-Clause); was in the core |
| `sorcerer/` | the Exidy Sorcerer's `.snp` | MAME `sorcerer_m.cpp` (GPL-2.0-or-later); was in the core |
| `nascom/` | `.nas`, memory as text | Vitrine's own; was in the core |
| `microtan/` | `.m65`, `.dmp`, and `.hex` in Intel's and the Zillion emulator's forms | MAME `microtan_m.cpp` (GPL-2.0-or-later); was in the core |
| `spg/` | the ZX Evolution's `.spg` programs (TS-Configuration), plain or packed by MegaLZ or Hrust | Vitrine's own, from the format's description; Hrust from MAME |
| `nex/` | the ZX Spectrum Next's `.nex` programs, V1.0 to V1.3 | Vitrine's own, from the SpecNext wiki's description |
| `primo/` | `.pss` snapshots and `.pp` programs | Vitrine's own; was `src/cores/primo/program_files` |

The tests are the cores' own and `tests/unit/media/snapshot_tests.cpp`.
