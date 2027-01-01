; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A program that a development kit would have sent to the console: nothing checks it, and no boot ROM has run. It says
; what it found: the stack, the register of the lines, and whether the picture is on. Its words are kept turned over,
; so that they are in the memory only when it has run.
        cpu 68000
        org $5000
SAYS    equ $8000
        move.l a7,d1
        lea SAYS,a1
        lea words,a0
        moveq #17,d0
.word:  move.b (a0)+,d2
        not.b d2
        move.b d2,(a1)+
        dbra d0,.word
        bsr hex
        move.b #' ',(a1)+
        move.w $F00028,d1               ; can't be read: what comes is the first register
        swap d1
        move.w $F00006,d1
        and.w #$F000,d1
        bsr hex
        clr.b (a1)
.stay:  move.w $F14000,d0
        bra .stay

; d1 in eight digits
hex:    moveq #7,d3
.digit: rol.l #4,d1
        move.b d1,d2
        and.b #15,d2
        add.b #'0',d2
        cmp.b #'9'+1,d2
        blt .put
        addq.b #7,d2
.put:   move.b d2,(a1)+
        dbra d3,.digit
        rts

; "PROGRAM   STARTED ", each byte turned over
words:  db $AF,$AD,$B0,$B8,$AD,$BE,$B2,$DF,$DF,$DF,$AC,$AB,$BE,$AD,$AB,$BA,$BB,$DF
