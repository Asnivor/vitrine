; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The first thing that each of these ROMs does: tests the 1K at 0, with nothing kept in it. Y isn't 0 if there is a fault.
        cld
        ldx #0
        ldy #0
.fill:  txa                     ; each cell gets its address's bytes mixed, so that a stuck address line shows
        eor #$55
        sta $00,x
        eor #1
        sta $0100,x
        eor #3
        sta $0200,x
        eor #1
        sta $0300,x
        inx
        bne .fill
.check: txa
        eor #$55
        cmp $00,x
        bne .bad
        eor #$FF                ; then every bit the other way
        sta $00,x
        cmp $00,x
        bne .bad
        eor #$FE
        cmp $0100,x
        bne .bad
        eor #$FF
        sta $0100,x
        cmp $0100,x
        bne .bad
        eor #$FC
        cmp $0200,x
        bne .bad
        eor #$FF
        sta $0200,x
        cmp $0200,x
        bne .bad
        eor #$FE
        cmp $0300,x
        bne .bad
        eor #$FF
        sta $0300,x
        cmp $0300,x
        bne .bad
        inx
        bne .check
        beq .tested
.bad:   iny
.tested:
