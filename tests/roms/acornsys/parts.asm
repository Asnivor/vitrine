; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the test ROMs of the Systems 2 to 5 share: printing and testing memory.
SCREEN  equ $E0                 ; where the next letter goes
SOURCE  equ $E2
MEMORY  equ $E4
FIRST   equ $E6                 ; the first of the pages tested
FAULTS  equ $E7
COUNT   equ $E8
NMIS    equ $EA                 ; interrupts from the disk chip
RESULT  equ $EB                 ; what it said
DOWN    equ $EC                 ; a key is
TICKS   equ $ED
LOOPS   equ $EE                 ; times round the last loop
CARD    equ $F0
DISK    equ $0A00

; the text at X and Y (its high byte)
print:  stx SOURCE
        sty SOURCE+1
        ldy #0
.next:  lda (SOURCE),y
        beq .end
        sta (SCREEN),y
        iny
        bne .next
.end:   tya
        clc
        adc SCREEN
        sta SCREEN
        bcc .out
        inc SCREEN+1
.out:   rts

; a list of places on the screen, each with its text, and a place of 0 after them
labels: stx SOURCE
        sty SOURCE+1
.one:   ldy #0
        lda (SOURCE),y
        sta SCREEN
        iny
        lda (SOURCE),y
        sta SCREEN+1
        beq .out
        lda #2
        jsr .skip
        ldx SOURCE
        ldy SOURCE+1
        jsr print
        iny                     ; Y is the text's length still, and there is a 0 after it
        tya
        jsr .skip
        jmp .one
.skip:  clc
        adc SOURCE
        sta SOURCE
        bcc .out
        inc SOURCE+1
.out:   rts

; A is 0 if all is well
verdict:
        cmp #0
        beq .good
        ldx #lo(t_fault)
        ldy #hi(t_fault)
        jmp print
.good:  ldx #lo(t_good)
        ldy #hi(t_good)
        jmp print

hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .number
        adc #6                  ; and the carry
.number: adc #'0'
put:    ldy #0
        sta (SCREEN),y
        inc SCREEN
        bne .out
        inc SCREEN+1
.out:   rts

; COUNT, high byte first
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

; tests X pages from page A on: A is 0 if they are good
pages:  sta FIRST
        stx COUNT
        sta MEMORY+1
        ldy #0
        sty MEMORY
.fill:  tya
        eor MEMORY+1
        eor #$55
        sta (MEMORY),y
        iny
        bne .fill
        inc MEMORY+1
        dex
        bne .fill
        lda FIRST
        sta MEMORY+1
        ldx COUNT
.check: tya
        eor MEMORY+1
        eor #$55
        cmp (MEMORY),y
        bne .bad
        eor #$FF
        sta (MEMORY),y
        cmp (MEMORY),y
        bne .bad
        iny
        bne .check
        inc MEMORY+1
        dex
        bne .check
        lda #0
        rts
.bad:   lda #1
        rts

; a figure for each 8K from $2000 to $DFFF: 1 for good memory, 0 for none, F for a fault; and the verdict
cards:  lda #0
        sta FAULTS
        sta MEMORY
        lda #$20
.card:  sta CARD
        sta MEMORY+1
        ldy #0
        lda #$A5
        sta (MEMORY),y
        cmp (MEMORY),y
        bne .none
        lda CARD
        ldx #$20
        jsr pages
        tax
        beq .good
        inc FAULTS
        lda #'F'
        bne .put
.good:  lda #'1'
        bne .put
.none:  lda #'0'
.put:   jsr put
        lda #0
        sta MEMORY
        lda CARD
        clc
        adc #$20
        cmp #$E0
        bne .card
        lda #' '
        jsr put
        lda FAULTS
        jmp verdict

t_good: db "GOOD",0
t_fault: db "FAULT",0
