; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The SuperPET's 6809 starts here, in the place of the last of Waterloo's ROMs. It tests the 64K behind the window at $9000,
; then the map in which it sees nothing else, which SYNC leaves, writes what it found into that RAM and hands over to the
; 6502, whose ROM (pet.asm) shows it.
        cpu 6809
BANK    equ $EFFC
SYSTEM  equ $EFF8
WINDOW  equ $9000
STUB    equ $0300
COUNT   equ $0200
FOUND   equ $0201

        org $F000
start:  orcc #$50
        lds #$0200
        lda #$80                ; the window may be written
        sta BANK
        lda #2
        sta SYSTEM
        clr FOUND
        clr COUNT
.fill:  lda COUNT               ; each bank a pattern of its own
        ora #$80
        sta BANK
        ldx #WINDOW
.byte:  tfr x,d
        eorb COUNT
        stb ,x+
        cmpx #WINDOW+$1000
        bne .byte
        inc COUNT
        lda COUNT
        cmpa #16
        bne .fill
        clr COUNT
.look:  lda COUNT
        ora #$80
        sta BANK
        ldx #WINDOW
.same:  tfr x,d
        eorb COUNT
        cmpb ,x+
        beq .good
        inc FOUND
.good:  cmpx #WINDOW+$1000
        bne .same
        inc COUNT
        lda COUNT
        cmpa #16
        bne .look

        lda #$80                ; what runs with all of the RAM in view must be in both
        sta BANK
        ldx #inside
        ldu #STUB
        ldy #WINDOW+STUB
.copy:  lda ,x+
        sta ,u+
        sta ,y+
        cmpx #inside_end
        bne .copy
        ldx #0
        jsr STUB
        cmpx #$F00D             ; X: what the RAM under this ROM gave back
        beq .again
        inc FOUND
.again: ldd $F000               ; and here is the ROM again
        cmpd #$1A50
        beq .rom
        inc FOUND
.rom:   lda #$8F                ; the last bank has what was written at $F000
        sta BANK
        ldd WINDOW
        cmpd #$F00D
        beq .same2
        inc FOUND
.same2: lda #$80
        sta BANK
        ldx #t_good
        tst FOUND
        beq .tell
        ldx #t_bad
.tell:  ldu #WINDOW
.next:  lda ,x+
        sta ,u+
        bne .next
        lda #3
        sta SYSTEM              ; the 6502's turn
.stop:  bra .stop

inside: lda #$C0                ; bit 6: 64K of RAM
        sta BANK
        ldd #$F00D
        std $F000
        ldx $F000
        sync                    ; the board clears its latch and pulls FIRQ, which is off: on with the next
        rts
inside_end:

t_good: db "6809 AND ALL RAM GOOD",0
t_bad:  db "6809 AND ALL RAM FAULT",0

        ds $FFF0-$,$FF
        dwbe start,start,start,start,start,start,start,start
