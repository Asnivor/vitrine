<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Cassette Vision

Epoch's Cassette Vision of 1981. The case has levers, dials, buttons and a television modulator; the processor, which
also makes the picture and the sound, comes with each cartridge.

| File | What it is |
|---|---|
| `cassvisn.*` | the console: a cartridge's processor joined to the controls and the screen |
| `games.*` | the known cartridges: how each is wired and which buttons it uses as directions |

It is built from these parts of `src/devices/`: [`cpu/upd777`](../../devices/cpu/upd777).

Parts follow PD777 (`27a1daa839`). The head of each file says what was taken and under which licence.

What is emulated, how it was checked and what is open is in [`docs/cassvisn.md`](../../../docs/cassvisn.md). `tests/`
holds its tests, some of which need the machine's own ROMs or software and are skipped without them; the test ROM is in
[`tests/roms/cassvisn`](../../../tests/roms/cassvisn).
