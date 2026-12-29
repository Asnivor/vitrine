; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A cartridge for the Neo Geo Pocket's test: a header only. ngp.asm tries its flash.
; python tools/testrom/asm.py tests/roms/ngp/cartridge.asm tests/roms/ngp/cartridge.ngp

        cpu tlcs900
        org $200000
        db "COPYRIGHT BY VITRINE TESTS  "
        long begin
        db 0, 0, 0, $10
        db "VITRINETEST "
        ds 16
begin:  jr begin
