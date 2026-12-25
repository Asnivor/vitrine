<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# FM-11

Fujitsu's business machine beside the FM-7. See [`docs/fm11.md`](../../../docs/fm11.md).

- `fm11.cpp`: the main board, the 6809 card and the disks.
- `display.cpp`: the display processor's bus, and the picture.
- `keyboard.cpp`: the keyboard, which sends codes.
- `card8088.h`: the 8088 card.

Origin: the registers from sueyasu's fm11-emulator (MIT) and the machine's own ROMs; the characters' key codes from MAME's
FM-7 (BSD-3-Clause). The chips are Vitrine's. See `THIRD-PARTY-NOTICES.md`.
