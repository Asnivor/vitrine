; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The first thing a 6502's test ROM does: tests the pages 0 and 1 with nothing kept in them, and then sets the stack up.
; A isn't 0 if there is a fault. The first RAM_SKIP bytes are left alone: some processors have ports there.
        ldx #RAM_SKIP
        ldy #0
.fill:  txa                     ; the two pages differ, so that a stuck address line shows
        eor #$55
        sta $00,x
        inx
        bne .fill
.stack: txa
        eor #$AA
        sta $0100,x
        inx
        bne .stack
        ldx #RAM_SKIP
.check: txa
        eor #$55
        cmp $00,x
        bne .bad
        eor #$FF
        sta $00,x
        cmp $00,x
        beq .good
.bad:   ldy #1
.good:  inx
        bne .check
.second: txa
        eor #$AA
        cmp $0100,x
        bne .worse
        eor #$FF
        sta $0100,x
        cmp $0100,x
        beq .fine
.worse: ldy #1
.fine:  inx
        bne .second
        dex
        txs
        tya
