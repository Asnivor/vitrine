; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Words for the picture of pixie1802.asm: five rows of sixteen letters. Their codes go to the memory too, for whoever reads it.
;   R3 the program's counter, R4 this one's; R2 is the stack
;   R5 where the next code goes, R6 the next letter's place, R7 which half of the byte (low) and its row's start (high)
; Use it as `sep r4`, with the words behind that and a nought. In them 10 is a new row, and 2 and 1 are the high and the low
; digit of RD's low half. It changes R9, RC and RE. All but the letters have to lie on one page.

PICTURE equ BASE<<8
CODES   equ PICTURE+$0200

say_end: sep r3
say:    lda r3
        bz say_end
        plo re
        xri 10
        bz .newline
        xri 10^1
        bz .low
        xri 1^2
        bnz .code
        glo rd                  ; a digit
        shr
        shr
        shr
        shr
        br .digit
.low:   glo rd
        ani 15
.digit: adi '0'
        plo re
        smi '9'+1
        bnf .code
        glo re
        adi 7
        plo re
.code:  glo re
        str r5
        inc r5
        xri ' '
        bz .space
        glo re
        smi '0'
        plo re
        smi 10
        bnf .glyph
        glo re
        smi 7
        br .letter
.space: ldi 36                  ; (no instruction of three cycles: the interrupt would come at the wrong moment)
.letter: plo re
.glyph: glo re                  ; five bytes to a letter
        str r2
        sex r2
        shl
        shl
        add
        adi lo(letters)
        plo r9
        ldi hi(letters)
        adci 0
        phi r9
        ldi 5
        plo rc
.line:  lda r9                  ; its half of the byte alone changes
        sex r6
        xor
        sex r2
        str r2
        glo r7
        and
        sex r6
        xor
        str r6
        glo r6
        adi 8
        plo r6
        dec rc
        glo rc
        bnz .line
        glo r6
        smi 40
        plo r6
        glo r7                  ; the other half next, and after it the next byte
        xri $FF
        plo r7
        ani $80
        bz say
        inc r6
        br say
.newline: ghi r7
        adi 48
        phi r7
        plo r6
        ldi $F0
        plo r7
        br say
letters:
        include "letters3x5.asm"
