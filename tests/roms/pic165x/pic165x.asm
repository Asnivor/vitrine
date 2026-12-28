; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the games on a PIC1650 or PIC1655. It takes the pins of A, B and D low one after another, and then
; high one after another, while C holds a number that grows from round to round; so every light and the loudspeaker get
; their turn, however a game has wired them. What the buttons answer on A, B and C, and what the counter has come to,
; is added to that number.

        cpu pic165x
RTCC    equ 1
PORTA   equ 5
PORTB   equ 6
PORTC   equ 7
PORTD   equ 8                   ; memory in the PIC1655
NUMBER  equ $10
SUM     equ $11
MASK    equ $12
COUNT   equ $13
DELAY   equ $14

        org 0
start:  clrf NUMBER
        clrf SUM
round:  incf NUMBER,f
        movlw $FE
        movwf MASK
        call eight
        movlw $01
        movwf MASK
        call eight
        goto round

eight:  movlw 8
        movwf COUNT
step:   movf MASK,w
        movwf PORTB
        movwf PORTA
        movwf PORTD
        movf SUM,w
        addwf NUMBER,w
        movwf PORTC
        call wait
        movf PORTA,w
        addwf SUM,f
        movf PORTB,w            ; what differs from MASK is held low from outside
        xorwf MASK,w
        addwf SUM,f
        movf MASK,w             ; the same on C, one pin low
        movwf PORTC
        movf PORTC,w
        xorwf MASK,w
        addwf SUM,f
        movlw $FF               ; and with none
        movwf PORTC
        movf PORTC,w
        xorlw $FF
        addwf SUM,f
        movf RTCC,w
        addwf SUM,f
        rlf MASK,w              ; its top bit into the carry
        rlf MASK,f
        decfsz COUNT,f
        goto step
        retlw 0

wait:   movlw 100
        movwf DELAY
loop:   decfsz DELAY,f
        goto loop
        retlw 0

        org $1FF                ; the chip starts here
        goto start
