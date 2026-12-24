; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own ROM for the 6803 in the NABU's keyboard. It sends what changes at 6992 baud:
;   a key       its place in the matrix (row * 8 + column; $40 to $42 are Ctrl, Caps and Shift), with $80 as it goes down
;   a joystick  $70 or $71, and its contacts
;   a paddle    $72 to $75, and where it is
        cpu 6800
KEYPORT equ $02                 ; the 6803's port 1
RATE    equ $10
SERIAL  equ $11
SEND    equ $13
KEYS    equ $80                 ; each key as it was, $80 if down
STICKS  equ $D0
PADDLES equ $D2
POINTER equ $D8
PLACE   equ $DA
NEW     equ $DB
READY   equ $DC

        org $F800
start:  lds #$FF
        ldaa #$7F
        staa $00
        ldaa #$05
        staa RATE
        ldaa #$02
        staa SERIAL
        ldx #KEYS
.clear: clr 0,x
        inx
        cpx #$E0
        bne .clear
        ldaa #$FF
        staa STICKS
        staa STICKS+1
        ldaa #$80
        staa PADDLES
        staa PADDLES+1
        staa PADDLES+2
        staa PADDLES+3

scan:   clrb
.key:   stab KEYPORT
        stab PLACE
        tba
        adda #KEYS
        staa POINTER+1
        ldx POINTER
        ldaa KEYPORT
        anda #$80
        cmpa 0,x
        beq .same
        staa 0,x
        oraa PLACE
        jsr send
.same:  incb
        cmpb #$43
        bne .key

        ldaa abs:$5000
        cmpa STICKS
        beq .stick2
        staa STICKS
        ldaa #$70
        jsr send
        ldaa STICKS
        jsr send
.stick2:
        ldaa abs:$5100
        cmpa STICKS+1
        beq .paddles
        staa STICKS+1
        ldaa #$71
        jsr send
        ldaa STICKS+1
        jsr send

.paddles:
        staa abs:$B000
        clrb
        jsr paddle
        staa abs:$B100
        incb
        jsr paddle
        staa abs:$B200
        incb
        jsr paddle
        staa abs:$B300
        incb
        jsr paddle
        jmp scan

; B's paddle, whose input the converter has
paddle: clr abs:READY
        cli
        staa abs:$7000
.wait:  tst abs:READY
        beq .wait
        sei
        tba
        adda #PADDLES
        staa POINTER+1
        ldx POINTER
        ldaa NEW
        cmpa 0,x
        beq .same
        staa 0,x
        tba
        adda #$72
        jsr send
        ldaa 0,x
        jsr send
.same:  rts

send:   pshb
.wait:  ldab SERIAL
        bitb #$20
        beq .wait
        staa SEND
        pulb
        rts

converted:
        ldaa abs:$D000
        staa NEW
        inc abs:READY
        staa abs:$9000
other:  rti

        ds $FFF0-$, $FF
        dwbe other, other, other, other
        dwbe converted, other, other, start
