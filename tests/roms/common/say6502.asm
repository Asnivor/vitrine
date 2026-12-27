; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Text and memory for a 6502's test ROM. The including program gives:
;   VARS    14 bytes of page 0
;   glyph   shows the character A at ROW and COLUMN; it may change A, X and Y
; and puts an address in COPYTO, where all text goes too as it is written, for the test to read. A high byte of 0 there
; is no copy.
ROW     equ VARS
COLUMN  equ VARS+1
TEXT    equ VARS+2
COPYTO  equ VARS+4
PTR     equ VARS+6
FIRST   equ VARS+8
LAST    equ VARS+9
ERRORS  equ VARS+10
CHAR    equ VARS+11
KEEPX   equ VARS+12
KEEPY   equ VARS+13

; the text after the call, up to a 0: for `say` its column and row come first, `then` goes on where the last one ended
say:    pla
        sta TEXT
        pla
        sta TEXT+1
        jsr letter
        sta COLUMN
        jsr letter
        sta ROW
        jmp text
then:   pla
        sta TEXT
        pla
        sta TEXT+1
text:   jsr letter
        beq .end
        jsr putc
        jmp text
.end:   lda TEXT+1
        pha
        lda TEXT
        pha
        rts
letter: inc TEXT
        bne .same
        inc TEXT+1
.same:  ldy #0
        lda (TEXT),y
        rts

; the text at X and Y (its high byte), up to a 0
print:  stx TEXT
        sty TEXT+1
        ldy #0
.next:  lda (TEXT),y
        beq .end
        jsr putc
        iny
        bne .next
.end:   rts

; A is 0 if all is well
verdict:
        cmp #0
        bne .fault
        jsr then
        db "GOOD",0
        rts
.fault: jsr then
        db "FAULT",0
        rts

hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
        and #15
digit:  cmp #10
        bcc .number
        adc #6                  ; and the carry
.number: adc #'0'
; the character A, on the screen and in the copy; A, X and Y are kept
putc:   sta CHAR
        stx KEEPX
        sty KEEPY
        lda COPYTO+1
        beq .shown
        ldy #0
        lda CHAR
        sta (COPYTO),y
        inc COPYTO
        bne .shown
        inc COPYTO+1
.shown: lda CHAR
        jsr glyph
        inc COLUMN
        ldx KEEPX
        ldy KEEPY
        lda CHAR
        rts

; tests the pages from A up to X, each cell with a value of its address and with its opposite: A is 0 if they are good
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

; the page after the RAM that starts at page A, at most X
extent: stx LAST
        sta PTR+1
        ldy #0
        sty PTR
.page:  lda PTR+1
        eor #$A5
        sta (PTR),y
        cmp (PTR),y
        bne .end
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        bne .end
        inc PTR+1
        lda PTR+1
        cmp LAST
        bne .page
.end:   lda PTR+1
        rts
