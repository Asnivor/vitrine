; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM in Full BASIC's place, 6K from address 0. It has the calculator chip divide 22 by 7 and then by nothing, and
; sends to the terminal at 300 baud what the chip put out (sign, decimal point and eight digits), E for its error flag and
; END. After that the terminal hears what it sends itself, and the IN key, which is on the same line.

        cpu cdp1802
WORK    equ $2000
STACK   equ $20FF

        org 0
        ldw r3,start
        ldw r5,putchar
        ldw r2,STACK
        ldw rb,WORK
        sex r2
        sep r3

start:  sex r3
        out 5                   ; the chip's reset, and two words that it doesn't look at
        db $40
        out 5
        db $3F
        sex r2
        ldi lo(divide)
        plo r9
        ldi hi(divide)
        phi r9
words:  inp 2                   ; ready?
        ani $40
        bz words
        lda r9
        xri $FF
        bz digits
        xri $FF
        str r2
        out 5
        dec r2
        br words

digits: ldi 10
        plo r8
        sex r2
        ldi $16                 ; OUT's second word, after which the digits come
        str r2
        out 5
        dec r2
digit:  bn2 digit
        sex rb
        inp 2
        sex r2
        ani $0F
        adi $30
        str rb
        inc rb
        dec r8
        glo r8
        bnz digit
        str rb                  ; the end
        ldi lo(WORK)
        plo rb
show:   lda rb                  ; the line is slower than the chip
        bz error
        sep r5
        br show

error:  ldi lo(nothing)
        plo r9
        ldi hi(nothing)
        phi r9
more:   inp 2
        ani $40
        bz more
        lda r9
        xri $FF
        bz failed
        xri $FF
        str r2
        out 5
        dec r2
        br more
failed: bn2 echo                ; the flag is on the line that says a digit is there
        inp 2
        ani $20
        bz echo
        ldi lo(text)
        plo r9
        ldi hi(text)
        phi r9
letter: lda r9
        bz echo
        sep r5
        br letter

echo:   bn4 high
        seq
        br echo
high:   req
        br echo

divide: db $2F,2,2,$21,7,$3C,$16,$FF
nothing: db $2F,1,$21,0,$3C,$3F,$FF
text:   db "E END",13,10,0

        org $0100
; Sends the character in D. A bit is 746 machine cycles.
sent:   sep r3
putchar: plo rc
        ldi 9
        phi rc
        seq                     ; the start bit
bits:   ldi 183
wait:   smi 1
        bnz wait
        ghi rc
        smi 1
        phi rc
        bz stop
        glo rc
        shr
        plo rc
        bdf one
        seq
        br bits
one:    req
        br bits
stop:   req
        ldi 255
rest:   smi 1
        nop
        bnz rest
        br sent
