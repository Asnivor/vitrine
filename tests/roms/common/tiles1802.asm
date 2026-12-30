; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The fewest words for the picture of pixie1802.asm, where there are only 512 bytes for everything: they are drawn already,
; two letters to a byte, five bytes down.
;   sep r4, then: the low half of the first tile's address, how many, the place in the picture, and the words' codes with a
;   nought for whoever reads the memory (R5 is where they go). With R4 on `digits` instead, the next `sep r4` draws RD's low
;   half as two digits at the place behind it.
; It changes R4, R6, R9, RC and RE, and leaves R4 on `word`. The tiles and digits have to lie on this file's page.

word_end: sep r3
word:   lda r3
        plo r9
        ldi hi(tiles)
        phi r9
        lda r3
        plo re
        ldi BASE
        phi r6
        lda r3
        phi rc
.tile:  ghi rc
        plo r6
        adi 1
        phi rc
        ldi 5
        plo rc
.byte:  lda r9
        str r6
        glo r6
        adi 8
        plo r6
        dec rc
        glo rc
        bnz .byte
        dec re
        glo re
        bnz .tile
.code:  lda r3
        bz word_end
        str r5
        inc r5
        br .code

digits: ldi hi(tiles)
        phi r9
        phi re
        ldi BASE
        phi r6
        lda r3
        plo r6
        glo rd                  ; five times each digit is where it is
        ani $F0
        shr
        shr
        str r2
        shr
        shr
        sex r2
        add
        adi lo(figures)
        plo r9
        glo rd
        ani $0F
        str r2
        shl
        shl
        add
        adi lo(figures)
        plo re
        ldi 5
        plo rc
.row:   lda re
        ani $0F
        str r2
        lda r9
        ani $F0
        or
        str r6
        glo r6
        adi 8
        plo r6
        dec rc
        glo rc
        bnz .row
        br word_end             ; which leaves R4 on `word`
