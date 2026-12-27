; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the ROMs of 512 bytes do that start a COSMAC VIP or a Telmac, at $8000: they answer everywhere until an OUT 4. The
; memory from BASE on is tested, the picture shows how many pages of it there are and whether they are good, the speaker
; sounds, and then the keys that are down show by their number, KEYS of them.

LIMIT   equ $80

        org $8000
        ldw r3,start
        sep r3
start:  sex r3
        out 4                   ; (the port ends the start; what it is sent is the next byte)
        db 0
        out 2                   ; without key C, which is held to begin with, a program at 0 starts
        db $0C
        db STAY,lo(.test)       ; (a branch: the Nano has a flag of its own for this)
        ldi 0
        phi r0
        plo r0
        sep r0
.test:
        include "ram1802.asm"
ready:  ldi hi(word)
        phi r4
        ldi lo(word)
        plo r4
        ghi r3
        phi r1
        ldi lo(picture)
        plo r1
        ldi BASE+3
        phi r2
        ldi $FF
        plo r2
        ldi BASE+2
        phi r5
        ldi 0
        plo r5
        sex r2
        inp 1                   ; the picture
        seq                     ; the speaker
        sep r4
        db lo(ram_tile),2,0,"RAM ",0
        ghi rb
        smi BASE
        plo rd
        ldi lo(digits)
        plo r4
        sep r4
        db 2
        glo rb
        bnz .bad
        sep r4
        db lo(good_tile),2,4,"GOOD",0
        br .tone
.bad:   sep r4
        db lo(fault_tile),3,4,"FAULT",0
.tone:  glo r8
        smi 20
        bnz .tone
.keys:  req                     ; no key's number to begin with
        ldi 0
        plo rd
.key:   glo rd
        str r2
        out 2
        dec r2
        bn3 .up
        seq
        ldi lo(digits)
        plo r4
        sep r4
        db 8*8
.up:    inc rd
        glo rd
        xri KEYS
        bnz .key
        br .keys
        include "pixie1802.asm"
        align 256
        include "tiles1802.asm"
        include "tiles3x5.asm"
