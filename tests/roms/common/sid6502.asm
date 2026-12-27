; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A SID for a 6502's test ROM. The including program gives CHIP, two bytes of page 0 with the chip's address, and
; `frames`, which waits for Y frames and keeps X.
;   sid_there   A is 0 if the third voice's oscillator can be read and runs
;   sid_tones   a triangle, a sawtooth, a pulse and the noise, then a chord while the filter opens; it needs TRIES
sid_there:
        ldy #$14
        lda #0
.quiet: sta (CHIP),y
        dey
        bpl .quiet
        ldy #$18
        lda #$8F                ; the third voice isn't to be heard
        sta (CHIP),y
        ldy #$0F
        lda #$FF
        sta (CHIP),y
        ldy #$12
        lda #$20
        sta (CHIP),y
        ldy #$1B
        lda (CHIP),y
        ldx #0
.look:  cmp (CHIP),y
        bne .runs
        dex
        bne .look
        lda #1
        rts
.runs:  ldy #$12
        lda #0
        sta (CHIP),y
        rts

sid_tones:
        ldx #0
.set:   ldy sid_table,x
        bmi .end
        lda sid_table+1,x
        inx
        inx
        cpy #$1F                ; no register: a wait
        beq .wait
        sta (CHIP),y
        bne .set
        beq .set
.wait:  tay
        jsr frames
        jmp .set
.end:   lda #$10
.open:  sta TRIES
        ldy #$16
        sta (CHIP),y
        ldy #1
        jsr frames
        lda TRIES
        clc
        adc #$18
        bcc .open
        ldy #$18
        lda #0
.quiet: sta (CHIP),y
        dey
        bpl .quiet
        rts
sid_table: db $18,$0F,$05,$11,$06,$F1,$0C,$11,$0D,$F1,$13,$11,$14,$F1,$03,$04,$0A,$08,$11,$0C
        db $01,$10,$04,$11,$1F,5,$04,$21,$1F,5,$04,$41,$1F,5,$04,$81,$1F,5,$04,$40
        db $17,$F7,$18,$1F,$04,$21,$08,$14,$0B,$41,$0F,$18,$12,$21,$FF
