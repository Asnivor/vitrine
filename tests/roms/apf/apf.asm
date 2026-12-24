; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the APF M-1000 and the Imagination Machine. The program is the upper 2K, in the place of the
; console's ROM; with the lower 2K it stands for the modified ROMs of 4K. The two graphics modes are shown first, 20
; fields each, as they take all of the RAM; then the words, whose first eight lines stand at TEXT too, as ASCII:
;   line 0  the title, and DONE
;   line 1  the console's 1K of RAM, and its mirrors
;   line 2  the size of the ROM, and what BASIC's cartridge says in its two parts
;   line 3  loops counted between two field interrupts
;   line 4  the loudspeaker: three tones
;   line 5  the base's RAM: its end, and whether every bit works; the disk controller's registers
;   line 6  the hand controllers' four rows, 1 = pressed, each contact kept once it has been seen
;   line 7  the keyboard's seven rows in the same way
;   lines 8-15  every character and block
        cpu 6800
PIAA    equ $2000               ; the hand controllers
PIACA   equ $2001               ; CA2 lets the picture's latch through
PIAB    equ $2002               ; their rows, and the picture's mode in bits 7 and 6
PIACB   equ $2003               ; CB1 the field sync, CB2 the loudspeaker
KEYA    equ $6000
KEYCA   equ $6001
KEYB    equ $6002
KEYCB   equ $6003
DISK    equ $6500
CARTLOW equ $6800
CARTHIGH equ $8000
BASE    equ $A000

FRAMES  equ $00
FAULT   equ $01                 ; bit 0 the RAM, bit 1 its mirrors, 2 the base's RAM, 3 the disk
CURSOR  equ $02
SOURCE  equ $04
COUNT   equ $06
WHERE   equ $08
ROW     equ $0A
HASBASE equ $0B
SEEN    equ $10                 ; four rows of pads, seven of keys
STACK   equ $FF
TEXT    equ $0100
SCREEN  equ $0200

        org $F000
lower:  db "OURS",0
        ds $7F8-5,$3F           ; SWI

        org $F800
start:  sei
; ---- the RAM, before there is a stack or a variable: B collects the faults ----
; Each byte is the one before and 1Dh, and one for a carry: it repeats after 255, so a stuck address line shows.
        clrb
        ldaa #$A5
        ldx #0
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #$400
        bne .fill
        ldaa #$A5
        ldx #0
.check: cmpa 0,x
        beq .good
        orab #1
.good:  coma                    ; then every bit the other way
        staa 0,x
        cmpa 0,x
        beq .good2
        orab #1
.good2: coma
        adda #$1D
        adca #0
        inx
        cpx #$400
        bne .check
        ldaa #$96
        staa abs:$0012
        cmpa $0412              ; the 1K is there eight times
        beq .same
        orab #2
.same:  ldaa #$69
        staa $1C12
        cmpa abs:$0012
        beq .same2
        orab #2
.same2: lds #STACK
        ldx #0
.zero:  clr 0,x
        inx
        cpx #$20
        bne .zero
        stab FAULT

; ---- the PIA ----
        clr PIACA
        clr PIACB
        clr PIAA                ; port A all inputs
        ldaa #$FF
        staa PIAB               ; port B all outputs
        ldaa #$3C
        staa PIACA
        ldaa #$8F               ; graphics, 128 dots in four colours
        ldab #$3D
        stab PIACB              ; the field sync interrupts
        staa PIAB

; ---- graphics: 32 patterns, each in both sets of colours ----
        ldx #$200
        ldaa #0
.pattern: staa 0,x
        adda #$1D
        adca #0
        inx
        cpx #$400
        bne .pattern
        ldx #$20                ; the first of the 16 columns' cells hold the variables and the stack too
.cells: stx WHERE
        ldaa WHERE+1
        anda #$5F
        staa 0,x
        inx
        cpx #$E0
        bne .cells
        ldx #$100
.cells2: stx WHERE
        ldaa WHERE+1
        eora #$40
        anda #$5F
        staa 0,x
        inx
        cpx #$200
        bne .cells2
        cli
        jsr hold
        ldaa #$CF               ; 256 dots in two
        staa PIAB
        jsr hold

; ---- words ----
        ldx #TEXT
        clra
.words: staa 0,x
        inx
        cpx #SCREEN
        bne .words
        ldaa #$20
.blank: staa 0,x
        inx
        cpx #$400
        bne .blank
        ldaa #$0F
        staa PIAB
        ldx #SCREEN+256         ; all 256 characters
        clra
.all:   staa 0,x
        inx
        inca
        bne .all
        ldaa #0
        ldx #t_title
        jsr line
        ldaa #1
        ldx #t_ram
        jsr line
        ldaa #1
        jsr verdict
        ldx #t_mirror
        jsr print
        ldaa #2
        jsr verdict

        ldaa #2
        ldx #t_rom
        jsr line
        ldx #t_2k
        ldaa lower
        cmpa #'O'               ; the upper half again where there is no lower one
        bne .small
        ldaa lower+1
        cmpa #'U'
        bne .small
        ldx #t_4k
.small: jsr print
        ldx #t_cart
        jsr print
        ldx #t_none
        ldaa CARTHIGH
        inca
        beq .no_cart
        ldx #CARTLOW
        jsr print
        ldx #CARTHIGH+$1FF0     ; and the end of the other part
.no_cart: jsr print

        ldaa #3
        ldx #t_loops
        jsr line
        jsr field
        ldaa FRAMES
        ldx #0
.loops: inx
        cmpa FRAMES
        beq .loops
        stx COUNT
        ldaa COUNT
        jsr hex
        ldaa COUNT+1
        jsr hex

        ldaa #4
        ldx #t_sound
        jsr line
        sei
        ldaa #100               ; the delay of half a period
        ldx #150                ; half periods
        jsr tone
        ldaa #50
        ldx #300
        jsr tone
        ldaa #25
        ldx #600
        jsr tone
        ldaa PIAB               ; takes the interrupt that waited away
        cli
        ldx #t_done
        jsr print
        jsr base
        ldaa #6
        ldx #t_pads
        jsr line
        ldaa #7
        ldx #t_keys
        jsr line
        ldx #SCREEN+20
        stx CURSOR
        ldx #t_done
        jsr print

; ---- the controls, for ever: a look a field ----
look:   jsr field
        ldx #SEEN
        ldaa #$FE
.pads:  psha
        anda #$0F
        staa PIAB
        ldaa PIAA
        coma
        oraa 0,x
        staa 0,x
        inx
        pula
        sec
        rola
        cpx #SEEN+4
        bne .pads
        ldaa #$0F
        staa PIAB
        ldaa HASBASE
        beq .show
        ldab #$20               ; the tape at rest, row 0
.keys:  stab KEYB
        ldaa KEYA
        coma
        oraa 0,x
        staa 0,x
        inx
        incb
        cpx #SEEN+11
        bne .keys
.show:  ldx #SCREEN+6*32+5
        stx CURSOR
        ldx #SEEN
        ldab #4
        bsr bytes
        ldx #SCREEN+7*32+5
        stx CURSOR
        ldx #SEEN+4
        ldab #7
        bsr bytes
        bra look

; ---- the parts used above ----
; B bytes from X in hexadecimal
bytes:  ldaa 0,x
        inx
        stx WHERE
        jsr hex
        ldx WHERE
        decb
        bne bytes
        rts

tone:   staa ROW
        ldab #$35
.half:  eorb #$08               ; CB2
        stab PIACB
        ldaa ROW
.wait:  deca
        bne .wait
        dex
        bne .half
        ldab #$3D
        stab PIACB
        rts

; 20 fields
hold:   ldab #20
.more:  bsr field
        decb
        bne .more
        rts
field:  ldaa FRAMES
.same:  cmpa FRAMES
        beq .same
        rts

irq:    ldaa PIAB               ; takes the request away
        inc FRAMES
        rti

; ---- the Imagination Machine's base ----
base:   ldaa #5
        ldx #t_base
        jsr line
        clr KEYCB               ; its PIA: port B all outputs but the tape's input
        ldaa #$7F
        staa KEYB
        ldaa #4
        staa KEYCB
        ldaa #$25
        staa KEYB
        ldaa KEYB
        anda #$7F
        cmpa #$25
        beq .there
        ldx #t_none
        jmp print
.there: inc HASBASE
        clr KEYCA
        clr KEYA
        ldaa #4
        staa KEYCA
        ldx #BASE               ; each 256 bytes get their number, until one isn't there
.pages: stx WHERE
        ldaa WHERE
        staa $55,x
        cmpa $55,x
        bne .end
        coma
        staa $55,x
        cmpa $55,x
        bne .end
        inc WHERE
        ldx WHERE
        cpx #$E000
        bne .pages
.end:   ldaa WHERE
        jsr hex
        ldaa WHERE+1
        jsr hex
        ldaa #' '
        jsr putc
        ldaa #$A5               ; and every byte, as above
        ldx #BASE
.fill:  staa 0,x
        adda #$1D
        adca #0
        inx
        cpx WHERE
        bne .fill
        ldaa #$A5
        ldx #BASE
.check: cmpa 0,x
        bne .wrong
        coma
        staa 0,x
        cmpa 0,x
        bne .wrong
        coma
        adda #$1D
        adca #0
        inx
        cpx WHERE
        bne .check
        bra .tested
.wrong: ldaa FAULT
        oraa #4
        staa FAULT
.tested: ldaa #4
        bsr verdict
        ldx #t_disk
        bsr print
        ldaa #$5A               ; the track and the sector register
        ldab #$C3
        staa DISK+1
        stab DISK+2
        cmpa DISK+1
        bne .bad
        cmpb DISK+2
        beq .fine
.bad:   ldaa FAULT
        oraa #8
        staa FAULT
.fine:  ldaa #8

; GOOD, unless one of A's bits is in FAULT
verdict: ldx #t_good
        bita FAULT
        beq print
        ldx #t_fault
        bra print

; X's text at the start of line A
line:   stx SOURCE
        clrb                    ; 32 to a line
        lsra
        rorb
        lsra
        rorb
        lsra
        rorb
        adda #hi(SCREEN)
        staa CURSOR
        stab CURSOR+1
        bra again
; X's text, up to a 0
print:  stx SOURCE
again:  ldx SOURCE
        ldaa 0,x
        beq .end
        inx
        stx SOURCE
        bsr putc
        bra again
.end:   rts

hex:    psha
        lsra
        lsra
        lsra
        lsra
        bsr digit
        pula
        anda #15
digit:  adda #'0'
        cmpa #'9'
        bls putc
        adda #7

; A at the cursor: the chip's code on the screen, ASCII 256 bytes below
putc:   psha
        ldx CURSOR
        anda #$3F
        staa 0,x
        inx
        dec CURSOR
        stx COUNT
        ldx CURSOR
        pula
        staa 0,x
        ldx COUNT
        stx CURSOR
        rts

t_title: db "VITRINE APF",0
t_ram:  db "RAM ",0
t_mirror: db " MIRROR ",0
t_rom:  db "ROM ",0
t_2k:   db "2K",0
t_4k:   db "4K",0
t_cart: db " CART ",0
t_none: db "NONE",0
t_loops: db "LOOPS ",0
t_sound: db "SOUND ",0
t_base: db "BASE ",0
t_disk: db " DISK ",0
t_pads: db "PADS ",0
t_keys: db "KEYS ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
t_done: db "DONE",0

        org $FFF8
        dwbe irq,start,start,start
