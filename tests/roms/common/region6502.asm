; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Memory for a 6502's test ROM. PTR (two bytes), FIRST, LAST and ERRORS are in page 0.
; `region` tests the pages from A up to X, each cell with a value of its address and with its opposite: A is 0 if they are good
region: sta FIRST
        stx LAST
        cmp LAST
        beq .none
        sta PTR+1
        ldy #0
        sty PTR
        sty ERRORS
.fill:  tya
        eor PTR+1
        eor #$55
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .fill
        lda FIRST
        sta PTR+1
.check: tya
        eor PTR+1
        eor #$55
        cmp (PTR),y
        bne .bad
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .good
.bad:   inc ERRORS
        bne .good
        dec ERRORS
.good:  iny
        bne .check
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .check
        lda ERRORS
.none:  rts                     ; with no page at all, A is the first and so not 0

; `extent` finds the page after the RAM that starts at page A, at most X
extent: stx LAST
        sta PTR+1
        ldy #0
        sty PTR
.page:  lda PTR+1
        eor #$A5
        jsr .try
        bne .end
        eor #$FF
        jsr .try
        bne .end
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .page
.end:   lda PTR+1
        rts
.try:   sta (PTR),y             ; the opposite goes to the next cell, as a bus with nothing on it keeps the last byte
        iny
        eor #$FF
        sta (PTR),y
        dey
        eor #$FF
        cmp (PTR),y
        rts
