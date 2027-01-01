; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The ADAM's test ROMs: the keyboard's 6801. Its answer is the thirteen rows, 1 = pressed.
        cpu 6801
        include "../common/names6801.asm"
RATED   equ $04                 ; a sixteenth of the clock
        include "device.asm"
ROW     equ LOCAL
COUNT   equ LOCAL+2

begin:  ldaa #$81
        staa WHO
        clra
        staa DIR1
        ldaa #$FF
        staa DIR3
        staa DIR4
        rts

answer: ldd #$FFFE
        std ROW
        ldaa #13
        staa COUNT
.row:   ldd ROW
        stab PORT3
        staa PORT4
        sec
        rolb
        rola
        std ROW
        ldaa PORT1
        coma
        jsr send
        dec COUNT
        bne .row
        rts

        org $FFF0
        dwbe start,start,start,start,start,start,start,start
