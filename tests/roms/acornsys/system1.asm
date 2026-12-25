; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Acorn System 1: 512 bytes in the place of its monitor. It has eight digits of seven
; segments and no screen of text, so that what it finds is also written as words in RAM, from RESULTS:
;   RAM       the 1K at $0000
;   CHIP RAM  the INS8154's own 128 bytes at $0E80
;   PORT      the INS8154's port B: its latch, and its bits set, cleared and read one at a time
;   ROM       the monitor again at $F800, where the whole 2K is its
;   KEYS      three figures for each of the keypad's eight columns, 1 for a key that has been seen down
; The digits then say "tESt PAS" or "FAULt", over and over, a millisecond or so each, as the monitor lights them. SCANS
; counts the times round, which pins the processor's speed. The machine has no interrupt, no timer and no sound.
        cpu 6502
PORTA   equ $0E20               ; bits 0 to 2 choose a digit and its keys, whose rows are bits 3 to 5, low for down
PORTB   equ $0E21               ; the segments
DIRA    equ $0E22
DIRB    equ $0E23
CLEARB  equ $0E08               ; a bit of port B: writes clear it, and reads give it as bit 7
SETB    equ $0E18
CHIPRAM equ $0E80

SEEN    equ $10                 ; eight columns' keys
SCANS   equ $18
FAULTS  equ $1A
ROWS    equ $1B
LEFT    equ $1C
RESULTS equ $0200

        org $FE00
start:
        include "first.asm"
        ldx #$FF
        txs
        sty FAULTS
        ldx #0
        stx SCANS
        stx SCANS+1
        txa
.zero:  sta SEEN,x
        inx
        cpx #8
        bne .zero
        ldx #t_end-t_results-1
.text:  lda t_results,x
        sta RESULTS,x
        dex
        bpl .text

        ldx #r_ram-t_results
        lda FAULTS
        jsr verdict

        ldx #$7F                ; the chip's memory
.cfill: txa
        eor #$A5
        sta CHIPRAM,x
        dex
        bpl .cfill
        ldx #$7F
.ccheck: txa
        eor #$A5
        cmp CHIPRAM,x
        bne .cbad
        dex
        bpl .ccheck
        lda #0
        beq .cdone
.cbad:  lda #1
.cdone: ldx #r_chip-t_results
        jsr verdict

        ldx #$47                ; the digit's number and the tape go out
        stx DIRA
        ldx #$FF
        stx DIRB
        lda #$5A
        sta PORTB
        sta SETB                ; bit 0, whatever is written
        sta CLEARB+1
        lda PORTB
        eor #$59
        bne .port
        lda CLEARB              ; reads bit 0
        eor #$80
        bne .port
        lda CLEARB+1
.port:  ldx #r_port-t_results
        jsr verdict

        ldx #0
        ldy #0
.rom:   lda $F800,x
        cmp $FE00,x
        beq .same
        iny
.same:  inx
        bne .rom
        tya
        ldx #r_rom-t_results
        jsr verdict

; ---- the display and the keypad, for ever ----
scan:   inc SCANS
        bne .on
        inc SCANS+1
.on:    ldx #7
.digit: lda #0
        sta PORTB
        stx PORTA
        lda PORTA
        eor #$FF
        lsr a
        lsr a
        lsr a
        and #7
        ora SEEN,x
        sta SEEN,x
        sta ROWS
        txa                     ; three figures for the column
        sta LEFT
        asl a
        adc LEFT
        tay
        lda #3
        sta LEFT
.bit:   lda #'0'/2
        lsr ROWS
        rol a
        sta RESULTS+r_keys-t_results,y
        iny
        dec LEFT
        bne .bit
        lda s_good,x
        ldy FAULTS
        beq .show
        lda s_fault,x
.show:  sta PORTB
        ldy #180
.light: dey
        bne .light
        dex
        bpl .digit
        bmi scan

; A is 0 if all is well; X is where in the results it goes
verdict:
        ldy #0
        cmp #0
        beq .write
        inc FAULTS
        ldy #5
.write: lda t_good,y
        beq .done
        sta RESULTS,x
        inx
        iny
        bne .write
.done:  rts

t_good: db "GOOD",0
        db "FAULT",0

t_results: db "SYSTEM 1 RAM "
r_ram:  db "----- CHIP RAM "
r_chip: db "----- PORT "
r_port: db "----- ROM "
r_rom:  db "----- KEYS "
r_keys: db "000000000000000000000000 DONE"
t_end:

s_good:  db $78,$79,$6D,$78,$00,$73,$77,$6D     ; tESt PAS: segment a is bit 0, and g is bit 6
s_fault: db $71,$77,$3E,$38,$78,$80,$80,$80     ; FAULt...

nothing: rti

        org $FFFA
        dw nothing,start,nothing
