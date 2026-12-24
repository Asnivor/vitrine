<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Philips :YES

Philips Austria's 80186 computer of 1985, with DOS Plus in its ROM. What it does, how it was checked and what is open is in
[`docs/philips-yes.md`](../../../docs/philips-yes.md).

| File | Contents |
|---|---|
| `yes.h/.cpp` | The machine: memory map, ports, interrupts, media, settings and the factory |
| `video.h/.cpp` | The picture: the HD6845S, text and dots, the palette |
| `keyboard.h/.cpp` | The keyboard as the BIOS sees it; its own processor isn't dumped |
| `tests/` | `[yes]`; they need the firmware and a local disk |

Our own work, from the BIOS and John Elliott's description of the machine; the ports and the ROMs' places are from MAME's `yes`
driver (BSD-3-Clause).
