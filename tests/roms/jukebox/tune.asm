; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A tune of our own for the Jukebox's test, as a .sid file: two songs for two SIDs, the first called by the picture's
; interrupt and the second by a timer. It plays each waveform, with the filter on, and writes at REPORT which song it is, how
; often it was called and what the second SID's third voice says.
        cpu 6502
REPORT  equ $1800
CALLS   equ REPORT+16
SID     equ $D400
SID2    equ $D420

        org $1000-$7C
        db "PSID"
        dwbe 3,$7C,$1000,init,play,2,1,0,2
        db "Four waves"
        ds $1000-$7C+$36-$,0
        db "Vitrine"
        ds $1000-$7C+$56-$,0
        db "2026"
        ds $1000-$7C+$76-$,0
        dwbe %0000000010010100  ; PAL, the 6581, and an 8580 for the second
        db 0,0,$42,0

init:   clc
        adc #'1'
        pha
        ldx #15
.text:  lda words,x
        sta REPORT,x
        dex
        bpl .text
        pla
        sta REPORT+5
        lda #0
        sta CALLS
        ldx #24
.quiet: sta SID,x
        sta SID2,x
        dex
        bpl .quiet
        lda #$1F
        sta SID+24
        sta SID2+24
        lda #$F1
        sta SID+23
        lda #$40
        sta SID+22
        rts

play:   inc CALLS
        lda CALLS
        and #7
        bne .sweep
        lda CALLS               ; every eighth call the next voice and wave
        lsr a
        lsr a
        lsr a
        and #7
        tax
        ldy voice,x
        lda #0
        sta SID+4,y
        sta SID2+4,y
        lda low,x
        sta SID,y
        sta SID2+1,y
        lda high,x
        sta SID+1,y
        lda #$08
        sta SID+3,y
        sta SID2+3,y
        lda #$2A
        sta SID+5,y
        sta SID2+5,y
        lda #$A6
        sta SID+6,y
        sta SID2+6,y
        lda wave,x
        sta SID+4,y
        eor #$30
        sta SID2+4,y
.sweep: lda CALLS
        sta SID+22
        lda SID2+27
        sta REPORT+17
        lda CALLS
        cmp #100
        bne .end
        ldx #3
.done:  lda finished,x
        sta REPORT+12,x
        dex
        bpl .done
.end:   rts
voice:  db 0,7,14,0,7,14,0,7
wave:   db $11,$21,$41,$81,$15,$23,$41,$11
low:    db $25,$A2,$4B,$00,$13,$25,$9C,$87
high:   db $11,$15,$19,$30,$22,$08,$0D,$21
words:  db "SONG 0 CALLED   "
finished: db "DONE"
