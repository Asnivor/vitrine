; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Words for the machines with a CDP1802 and RCA's CDP1869 and CDP1870: 24 rows of 40 characters, whose codes are the
; page memory at PAGES. The processor may only have that memory while the display is off, which EF1 says.
;   R3 the program's counter, R4 this one's; R7 where the next character goes, R8 the start of its row
; Use it as `sep r4`, with the words behind that and a nought. In them 10 is a new row, 2 and 1 are the high and the low
; digit of RD's low half, and 3 waits for eight pictures. It changes RC and RE. It has to lie on one page.

PAGES   equ $F800

say_end: sep r3
say:    lda r3
        bz say_end
        plo re
        xri 10
        bz .newline
        xri 10^3
        bz .pause
        xri 3^1
        bz .low
        xri 1^2
        bnz .code
        glo rd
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
.wait:  b1 .wait
        str r7
        inc r7
        br say
.newline: glo r8
        adi 40
        plo r8
        plo r7
        ghi r8
        adci 0
        phi r8
        phi r7
        br say
.pause: ldi 8
        plo re
.on:    bn1 .on
.off:   b1 .off
        dec re
        glo re
        bnz .on
        br say

; The interrupt, for the machines that have one: RF counts them.
counted_end:
        lda r2
        ret
counted: dec r2
        sav
        dec r2
        str r2
        inc rf
        br counted_end
