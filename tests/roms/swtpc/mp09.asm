; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the SWTPC with the MP-09 board: 2K in SBUG's place. The terminal, whose program is the
; Heathkit's (heathkit/h19.asm), shows:
;   the first 16K of RAM, tested before there is a stack, and how far the RAM goes
;   the address translation: a page of RAM seen in another's place, written there and read in its own
;   the disk card: its controller's track and sector registers, and its two lines, which are low
;   loops counted while the serial card sends a character: the processor's speed
;   and then each key's code
        cpu 6809
RAMSTART equ $0000
RAMEND  equ $4000
MAP     equ $FFF0               ; a byte for each 4K; the low four bits are the bus's page the other way up
ACIA    equ $E004               ; a 6850: control and status, then the data
DRIVE   equ $E014
DISK    equ $E018
STACK   equ $00FF
TOP     equ $10

        org $F800
start:  orcc #$50
        ldx #MAP                ; each page in its own place
        lda #$0F
.map:   sta ,x+
        deca
        bpl .map
        include "../common/ram6809.asm"
        lds #STACK
        clra
        tfr a,dp
        lda #3                  ; a reset, then sixteen clocks to a bit, eight bits and a stop bit
        sta ACIA
        lda #$15
        sta ACIA
        lda ACIA+1              ; nothing from before counts
        ldx #t_title
        lbsr print

        ldx #$4000              ; the RAM a K at a time, from 16K on
.size:  lda #$5A
        sta ,x
        cmpa ,x
        bne .sized
        clr ,x
        lda ,x
        bne .sized
        leax $400,x
        cmpx #$E000
        bne .size
.sized: leax -1,x
        stx TOP
        lda TOP
        lbsr hex
        lda TOP+1
        lbsr hex
        ldx #t_ram
        lbsr print
        tfr y,d                 ; how many words were wrong
        pshs a
        orb ,s+
        lbsr verdict

        ldx #t_map
        lbsr print
        clrb
        lda #$0D                ; the bus's page 2 in page 3's place
        sta MAP+3
        lda #$96
        sta $3123
        cmpa $2123
        bne .maps
        lda #$FC                ; page 3 itself again; the upper four bits are for a bigger bus
        sta MAP+3
        lda $3123               ; its own byte is still clear
        beq .mapped
.maps:  incb
.mapped: lbsr verdict

        ldx #t_disk
        lbsr print
        clrb
        lda #$55
        sta DISK+1
        coma
        sta DISK+2
        cmpa DISK+2
        bne .wrong
        coma
        cmpa DISK+1
        bne .wrong
        lda DRIVE
        anda #$C0
        beq .right
.wrong: incb
.right: lbsr verdict

        ldx #t_loops            ; two characters fill the card: how long the first takes to leave
        lbsr print
        lda #' '
        lbsr putc
        ldx #0
.loops: leax 1,x
        lda ACIA
        anda #2
        beq .loops
        tfr x,d
        lbsr hex
        tfr b,a
        lbsr hex
        ldx #t_done
        lbsr print
keys:   lda ACIA
        anda #1
        beq keys
        lda ACIA+1
        lbsr hex
        lda #' '
        lbsr putc
        bra keys

; GOOD if B is 0, else FAULT, and a new line.
verdict:
        ldx #t_good
        tstb
        beq print
        ldx #t_fault
; X's text up to a 0.
print:  lda ,x+
        beq ended
        bsr putc
        bra print

; A in hexadecimal.
hex:    pshs a
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        puls a
        anda #$0F
.digit: adda #$90
        daa
        adca #$40
        daa
; A to the terminal.
putc:   pshs a
.wait:  lda ACIA
        anda #2
        beq .wait
        puls a
        sta ACIA+1
ended:  rts

t_title: db "VITRINE SWTPC 6809 TEST",13,10,"RAM TO ",0
t_ram:  db 13,10,"FIRST 16K",0
t_map:  db "TRANSLATION",0
t_disk: db "DISK CARD",0
t_loops: db "LOOPS",0
t_done: db 13,10,"DONE",13,10,0
t_good: db " GOOD",13,10,0
t_fault: db " FAULT",13,10,0

        ds $FFF0-$,$FF
        dwbe start,start,start,start,start,start,start,start
