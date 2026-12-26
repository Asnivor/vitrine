; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the DREAM 6800: 1K in the place of CHIPOS. The picture has room for four rows of eight
; letters, so it says little; the same text is kept from 0300h on, where test.json looks for it.
;   row 0   DREAM
;   row 1   RAM and its size in K, as far as it answers
;   row 2   GOOD, or the letters of what is wrong: R the first 1K, O the loops counted between two frames with the
;           picture off, H the same with the picture on, for which the processor is halted
;   row 3   each key as it is pressed, once it was read the same twice; FN shows as a dot. Every key beeps, the digits high and FN low.
        cpu 6800
RAMSTART equ $0000
RAMEND  equ $0400
PICTURE equ $0100
PORTA   equ $8010
CTRLA   equ $8011
PORTB   equ $8012
CTRLB   equ $8013

COLUMN  equ $10
ROW     equ $11
SRC     equ $12
DST     equ $14
LOGAT   equ $16
FAULTS  equ $18                 ; bit 0 the RAM
KEPT    equ $1C
LINES   equ $1E
KEY     equ $1F
SEEN    equ $20
FN      equ $21
STACK   equ $007F
LOG     equ $0300

OFF_LOW equ 1375                ; loops between two frames, with nothing shown: 1425, found by running
ON_LOW  equ 790                 ; and with the picture: 59% of them

        org $FC00
start:  sei
        include "../common/ram6800.asm"
        lds #STACK
        stab KEY                ; the RAM's fault, for later
        clr FAULTS
        ldx #LOG
        stx LOGAT
        clr COLUMN
        clr ROW
        bsr pia
        ldx #t_name
        jsr print
        ldaa #4                 ; how far the RAM goes, a K at a time
        clr SRC+1
.size:  staa SRC
        ldx SRC
        ldab #$5A
        stab 0,x
        clr 1,x
        cmpb 0,x
        bne .sized
        adda #4
        bra .size               ; it ends where nothing answers, at 6K at most
.sized: lsra
        lsra
        adda #'0'
        jsr put
        ldaa #'K'
        jsr put
        jsr newline
        ldaa #'R'
        lsr KEY
        bcc .off
        bsr bad
.off:   ldaa #$34               ; the picture off
        bsr frames
        ldx #OFF_LOW
        bsr range
        bcs .on
        ldaa #'O'
        bsr bad
.on:    ldaa #$3C
        bsr frames
        ldx #ON_LOW
        bsr range
        bcs .told
        ldaa #'H'
        bsr bad
.told:  tst FAULTS
        bne .keys
        ldx #t_good
        jsr print
.keys:  jsr newline
        jmp keys

bad:    inc FAULTS
        jmp put

; The carry is set if the count in SRC is X or up to 99 more. (A 6800's CPX leaves the carry alone.)
range:  stx DST
        ldaa SRC+1
        suba DST+1
        ldab SRC
        sbcb DST
        bne .not
        cmpa #100
        rts
.not:   clc
        rts

; Port B's seven outputs with the tone high and the speaker off, the picture on, no interrupts.
pia:    ldaa #$7F
        staa PORTB
        ldaa #$3C
        staa CTRLB
        ldaa #$01
        staa PORTB
        rts

; Loops between two frames' pulses, in X and SRC, with A in B's control register: 34h without the picture, 3Ch with it.
frames: staa CTRLB
        bsr .pulse
        ldx #0
.count: inx
        tst CTRLB
        bpl .count
        stx SRC
        ldaa #$3C
        staa CTRLB
.pulse: ldaa PORTB              ; takes the flag away
.wait:  tst CTRLB
        bpl .wait
        ldaa PORTB
        rts

; The keypad: the rows pulled low to read the columns, then the other way round. A key is shown once, when it goes down.
keys:   ldaa #$FF
        staa KEY
.scan:  ldaa FN
        anda #$40
        beq .digit
        clr FN
        ldaa #'.'
        jsr put
        ldab #$40               ; a low beep
        bsr beep
.digit: ldab #$F0
        bsr .read
        anda #$0F
        staa KEPT
        ldab #$0F
        bsr .read
        anda #$F0
        oraa KEPT
        cmpa #$FF
        beq keys
        cmpa SEEN               ; twice the same: a key may go down between the two readings
        beq .same
        staa SEEN
.again: bra .scan
.same:  cmpa KEY
        beq .scan
        staa KEY
        ldab #12                ; the row's number times four, from the highest
.row:   asla
        bcc .column
        subb #4
        bcc .row
        bra .scan
.column:
        ldaa KEY
.bit:   lsra
        bcc .found
        incb
        bra .bit
.found: tba
        adda #$90               ; a digit to its letter
        daa
        adca #$40
        daa
        jsr put
        ldab #$41               ; a high beep
        bsr beep
        bra .again
.read:  clr CTRLA
        stab PORTA
        ldab #$04
        stab CTRLA
        ldaa CTRLA              ; FN is on CA2, whose flag reading the port takes away
        oraa FN
        staa FN
        ldaa PORTA
        rts

; The speaker for a twentieth of a second, with B in the port: 41h for the high tone, 40h for the low one.
beep:   stab PORTB
        ldx #5000
.wait:  dex
        bne .wait
        ldab #$01
        stab PORTB
        rts

; X's text up to a 0.
print:  ldaa 0,x
        beq .end
        inx
        stx KEPT
        bsr put
        ldx KEPT
        bra print
.end:   rts

; A's letter into the log and onto the picture. Keeps nothing.
put:    ldx LOGAT
        staa 0,x
        inx
        stx LOGAT
        suba #32
        tab
        lsrb
        lsrb
        lsrb
        lsrb
        lsrb
        asla
        asla
        asla
        adda #lo(font)
        adcb #hi(font)
        stab SRC
        staa SRC+1
        ldaa ROW                ; 64 bytes a row of letters
        rora
        rora
        rora
        anda #$C0
        adda COLUMN
        staa DST+1
        ldaa #hi(PICTURE)
        staa DST
        ldaa #8
        staa LINES
.line:  ldx SRC
        ldaa 0,x
        inx
        stx SRC
        ldx DST
        staa 0,x
        ldab DST+1
        addb #8
        stab DST+1
        dec LINES
        bne .line
        inc COLUMN
        ldaa COLUMN
        cmpa #8
        bne ended
newline:
        clr COLUMN
        ldaa ROW
        cmpa #3
        beq .log
        inc ROW
.log:   ldx LOGAT
        ldaa #10
        staa 0,x
        inx
        stx LOGAT
ended:  rts

t_name: db "DREAM   RAM ",0
t_good: db "GOOD",0
        include "../common/font.asm"

        ds $FFF8-$,$FF
        dwbe start,start,start,start
