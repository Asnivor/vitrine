; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; In place of a design cartridge: a table of five pictures, as they have, and a text.
; python tools/testrom/asm.py tests/roms/mangajuku/design.asm tests/roms/mangajuku/design.bin --size 0x8000

        cpu h8300
        org 0
        dwbe 0, $8100, 0, $8100, 0, $8100, 0, $8100, 0, $8100
        org $40
        db "DESIGN OK", 0
        org $100
        ds 2400, $AA
