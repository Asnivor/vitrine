; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the test ROMs of the Basic Master Level 3 and of the S1 have in common: the devices from &FF00. The direct page is at
; VARIABLES.
COLUMNS equ 40
CRTC    equ $FFC6
SWITCHES equ $FFC9
FIELD   equ $FFCA
MODE    equ $FFD0
SPEAKER equ $FFD3
FIELDOFF equ $FFD4
TALL    equ $FFD6
COLOUR  equ $FFD8
KEYS    equ $FFE0
WRITING equ $FFE9               ; the characters a program draws
WRITTEN equ $FFEA               ; and in which of their three colours

TICKS   equ $90
BREAKS  equ $91
INK     equ $92
SEEN    equ VARIABLES+$A0       ; 96 keys, by their numbers
KEYCOUNT equ 96

put:    pshs b,x
        ldb INK
        orb #$80                ; reading the picture is to leave it
        stb COLOUR
        ldx CURSOR
        sta ,x+
        stx CURSOR
        puls b,x,pc

; the CRTC's first 14 registers from X
crtc:   clra
.next:  ldb ,x+
        sta CRTC
        stb CRTC+1
        inca
        cmpa #14
        bne .next
        rts

; A fields
hold:   adda TICKS
.wait:  cmpa TICKS
        bne .wait
        rts

; loops counted in one field, of 12 cycles
count:  lda TICKS
.tick:  cmpa TICKS
        beq .tick
        lda TICKS
        ldx #0
.loops: leax 1,x
        cmpa TICKS
        beq .loops
        tfr x,d
        jmp hexword

; the speaker: X half periods of B * 5 cycles
tone:   lda #$80
.half:  sta SPEAKER
        eora #$80
        pshs b
.wait:  decb
        bne .wait
        puls b
        leax -1,x
        bne .half
        clr SPEAKER
        rts

tones:  ldb #200
        ldx #150
        bsr tone
        ldb #100
        ldx #300
        bsr tone
        ldb #50
        ldx #600
        bra tone

; the keys seen, three rows from A, a 1 for each, and the presses of BREAK behind them
keys:   ldx #t_nothing
        jsr line
        ldx #SEEN
        ldb #KEYCOUNT
.key:   lda ,x+
        adda #'0'
        jsr put
        bitb #$1F
        beq .key2
        cmpb #65                ; 32 in a row
        beq .row
        cmpb #33
        bne .key2
.row:   pshs d
        ldd CURSOR
        addd #COLUMNS-32
        std CURSOR
        puls d
.key2:  decb
        bne .key
        ldx #t_breaks
        jsr print
        lda BREAKS
        jmp hex

; every colour, on ordinary and on reversed characters, on row A
colours: ldx #t_nothing
        jsr line
        clrb
.next:  stb INK
        lda #'A'
        jsr put
        jsr put
        incb
        cmpb #16
        bne .next
        ldb #7
        stb INK
        rts

; all 256 characters from row A
everything:
        ldx #t_nothing
        jsr line
        clra
.next:  jsr put
        inca
        bne .next
        rts

; the characters of the program's, in three patterns for the three colours, from X on, which is where they are written
patterns:
        lda #1
        sta WRITING
        ldd #$4704
.colour: stb WRITTEN
        pshs b,x
        ldy #$800
.byte:  sta ,x+
        adda #$1D
        adca #0
        leay -1,y
        bne .byte
        puls b,x
        lsrb
        bne .colour
        clr WRITING
        rts

firq:   pshs a
        lda FIELD               ; reading takes the request away
        inc TICKS
        puls a
        rti

irq:    ldb KEYS                ; this too
        bpl .none
        andb #$7F
        cmpb #KEYCOUNT
        bcc .none
        ldx #SEEN
        abx
        lda #1
        sta ,x
.none:  rti

nmi:    inc BREAKS
        rti

narrow: db 63,40,49,$85,31,6,25,28,$80,7,$20,0,hi(START),lo(START)
wide:   db 127,80,95,$8A,31,6,25,28,$80,7,$20,0,hi(START),lo(START)
narrow2: db 63,40,49,$85,31,6,25,28,$83,14,$20,0,hi(START),lo(START)

t_switches: db "SWITCHES ",0
t_loops: db "LOOPS A FIELD ",0
t_sound: db "SOUND: ",0
t_speaker: db "SPEAKER",0
t_breaks: db " BRK ",0
t_done: db "DONE",0
t_nothing: db 0
