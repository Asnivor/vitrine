; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; In the place of the Norwegian KERNAL, the way into the C64 mode, where the C64's test ROM is the KERNAL.
        cpu 6502
        org $E000
start:  sei
        ldx #7
.move:  lda go,x
        sta $0C00,x
        dex
        bpl .move
        lda #$41                ; the 8502, and the C64 mode; the ROM goes at once
        jmp $0C00
go:     sta $D505
        jmp ($FFFC)

        org $FFFA
        dw start
        dw start
        dw start
