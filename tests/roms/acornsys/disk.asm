; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; the 8271: a register written and read again, then a seek of ten tracks with no disk in, of 10 ms each. The chip says
; that it is over with an NMI, and the loops until then are counted.
disk:   lda #1
        sta DISK+2
        lda #0
        sta DISK+2
        sta NMIS
        sta COUNT
        sta COUNT+1
        ldx #0
.next:  lda d_setup,x           ; a command and how many bytes follow it
        beq .ready
        jsr command
        inx
        ldy d_setup,x
        inx
.more:  lda d_setup,x
        jsr parameter
        inx
        dey
        bne .more
        beq .next
.ready: lda #$3D                ; read special register: a bad track's, set above
        jsr command
        lda #$10
        jsr parameter
        ldx #0
.wait:  lda DISK
        and #$10
        bne .there
        dex
        bne .wait
.there: lda DISK+1
        eor #$FF
        jsr verdict
        ldx #lo(t_seek)
        ldy #hi(t_seek)
        jsr print
        lda #$69                ; seek, drive 0
        jsr command
        lda #10
        jsr parameter
.loop:  inc COUNT
        bne .low
        inc COUNT+1
        beq .never
.low:   lda NMIS
        beq .loop
        jsr count
        ldx #lo(t_result)
        ldy #hi(t_result)
        jsr print
        lda RESULT
        jmp hex
.never: lda #1
        jmp verdict

command: pha
.busy:  bit DISK
        bmi .busy
        pla
        sta DISK
        rts
parameter: pha
.full:  lda DISK
        and #$20
        bne .full
        pla
        sta DISK+1
        rts

; the NMI
diskend: pha
        lda DISK+1              ; which ends it
        sta RESULT
        inc NMIS
        pla
        rti

d_setup: db $35,4,$0D,5,0,0     ; specify: 5 x 2 ms a step, no time to settle or to load the head
        db $3A,2,$10,$FF        ; write special register: no bad tracks
        db $3A,2,$11,$FF
        db 0
t_seek: db " LOOPS A SEEK ",0
t_result: db " RESULT ",0
