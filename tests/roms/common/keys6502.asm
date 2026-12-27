; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Shows a keyboard for ever: two figures for each of its LINES lines, PER_ROW of them a row from the row KEYROW on. A line
; keeps the last value that wasn't the one it had at first. The including program gives also:
;   scan    line X's value in A; it keeps X
;   IDLE, SEEN      LINES bytes each, anywhere in the RAM
;   between         called once each time round
keys:   lda #0
        sta COPYTO+1            ; no more copy
        ldx #0
.first: jsr scan
        sta IDLE,x
        sta SEEN,x
        jsr line
        inx
        cpx #LINES
        bne .first
.again: jsr between
        ldx #0
.look:  jsr scan
        cmp IDLE,x
        beq .same
        cmp SEEN,x
        beq .same
        sta SEEN,x
        jsr line
.same:  inx
        cpx #LINES
        bne .look
        jmp .again
; the figures of line X
line:   lda #KEYROW
        sta ROW
        txa
.row:   cmp #PER_ROW
        bcc .there
        sbc #PER_ROW
        inc ROW
        bne .row
.there: sta COLUMN
        asl a
        adc COLUMN
        sta COLUMN
        lda SEEN,x
        jmp hex
