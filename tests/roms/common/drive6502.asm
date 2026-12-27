; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What a Commodore drive with our test ROM (drive1541.asm) says, or NONE. The including program gives, with ATN high:
;   lines   A's bit 0 is set while DATA is low and bit 1 while CLK is; it keeps X and Y
;   SHIFT, TRIES    three bytes of page 0
; The text begins after a pause of the drive.
drive:  lda #0
        sta TRIES
        sta TRIES+1
.quiet: ldx #0                  ; 256 looks with CLK high
.look:  inc TRIES
        bne .more
        inc TRIES+1
        beq .none
.more:  jsr lines
        and #2
        bne .quiet
        jsr .same               ; which only takes time
        inx
        bne .look
        lda #0
        sta TRIES+1
.wait:  inc TRIES
        bne .on
        inc TRIES+1
        lda TRIES+1
        cmp #64
        beq .none
.on:    jsr lines
        and #2
        beq .wait
.letter: ldy #8
.bit:   ldx #0
.low:   jsr lines
        dex
        beq .lost
        cmp #2
        bcc .low
        lsr a
        ror SHIFT
        ldx #0
.high:  jsr lines
        dex
        beq .lost
        cmp #2
        bcs .high
        dey
        bne .bit
        lda SHIFT
        beq .same
        jsr putc
        jmp .letter
.lost:  lda #1
        jmp verdict
.none:  jsr then
        db "NONE",0
.same:  rts
