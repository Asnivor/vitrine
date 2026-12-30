; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the ELF II's Giant Board: 256 bytes at $F000 for everything. It tests the memory, shows the number of its
; pages on the two digits and GOOD or BAD in the picture, and then, while a key is down, sounds the speaker and shows the
; byte that the keys or the typewriter have given.

        cpu cdp1802
BASE    equ 0
LIMIT   equ $F0

        org $F000
        ldw r3,start
        sep r3
start:
        include "../common/ram1802.asm"

        ghi r3
        phi r1
        phi r9
        ldi lo(picture)
        plo r1
        ldi 3
        phi r2
        plo r2
        sex r2
        ghi rb                  ; the pages
        str r2
        out 4
        dec r2
        inp 1                   ; the picture
        ldi lo(good)
        plo r9
        glo rb
        bz show
        ldi lo(bad)
        plo r9
show:   ldi 0
        phi r6
        ldi 16*6+2              ; the first tile, the second, and then the codes at $0200 for whoever reads the memory
        plo r6
.byte:  lda r9
        str r6
        glo r6
        adi 8
        plo r6
        xri 16*6+3+40
        bz .codes
        glo r6
        xri 16*6+2+40
        bnz .byte
        ldi 16*6+3
        plo r6
        br .byte
.codes: ldi 2
        phi r6
.code:  lda r9
        str r6
        inc r6
        bnz .code

keys:   req
        bn3 keys
        seq
        inp 7                   ; $FF without the typewriter
        xri $FF
        bnz .letter
        inp 4
        skp
.letter: ldx
        out 4
        dec r2
.down:  b3 .down
        br keys

        include "../common/pixie1802.asm"
good:   db $32,$45,$55,$55,$32, $26,$55,$55,$55,$26, "GOOD",0
bad:    db $62,$55,$67,$55,$65, $60,$50,$50,$50,$60, "BAD",0
