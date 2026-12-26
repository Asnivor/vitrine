; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the SWTPC 6800 with the MP-C card, in place of MIKBUG. The card has no UART: the program makes each
; bit itself on a pin of the 6820 at 8004, timed by the card's counter of the baud rate's clock. It writes a line on
; the terminal, then takes keys: the card passes each back out as it arrives, and the program sends the next letter
; after it, so that a typed A shows AB.
;
;   python tools/testrom/asm.py mikbug.asm mikbug.bin --size 1024

        cpu 6800

PIAD    equ $8004               ; port A: bit 0 the line out, bit 7 the line in
PIASA   equ $8005
PIADB   equ $8006               ; port B: bit 0 holds the counter at nothing, bit 2 chooses whole bits, bit 7 its end
PIASB   equ $8007
STACK   equ $A07F

        org $FC00
start:  sei
        lds #STACK
        clr PIASA               ; the directions first
        ldaa #$01
        staa PIAD
        ldaa #$04
        staa PIASA
        ldaa #$01               ; the line at rest
        staa PIAD
        clr PIASB
        ldaa #$05
        staa PIADB
        ldaa #$34               ; CB2 low: what arrives goes back out
        staa PIASB
        ldaa #$04
        staa PIADB
        ldab #20                ; the line at rest for a while
.rest:  bsr delay
        decb
        bne .rest
        ldx #text
.print: ldaa 0,x
        beq keys
        bsr outch
        inx
        bra .print

keys:   bsr inch
        inca
        bsr outch
        bra keys

; Sends the character in A: a start bit, eight bits from the lowest, a stop bit.
outch:  pshb
        ldab #10
        clc
.next:  psha
        ldaa #0
        rola
        staa PIAD
        bsr delay
        pula
        sec
        rora
        decb
        bne .next
        pulb
        rts

; Waits for a character and gives it in A, taking each bit at its middle.
inch:   ldaa PIAD
        bmi inch
        clr PIADB               ; half a bit
        bsr delay
        ldaa #$04
        staa PIADB
        ldab #8
.bit:   bsr delay
        psha
        ldaa PIAD
        rola
        pula
        rora
        decb
        bne .bit
        bsr delay               ; the stop bit
        rts

; A bit's time, or half of one: the counter is let go and its end awaited.
delay:  inc PIADB
        dec PIADB
.wait:  tst PIADB
        bpl .wait
        rts

text:   db "MPC GOOD",13,10,0

        ds $FFF8-$,$FF
        dwbe start,start,start,start
