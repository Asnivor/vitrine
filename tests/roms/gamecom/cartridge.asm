; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A cartridge of our own for the Game.com, with nothing but a name in it.
; python tools/testrom/asm.py tests/roms/gamecom/cartridge.asm tests/roms/gamecom/cartridge.tgc --size 0x8000

        cpu sm8500
        org 0
        db "VITRINE"
