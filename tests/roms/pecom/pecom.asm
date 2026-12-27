; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Pecom 32 and 64, 16K at $8000 and seen at 0 as well until OUT 1; the 64's 32K hold it twice. The
; characters' and the page memory lie over its last 4K while OUT 1's bit 1 is set.

        cpu cdp1802
BASE    equ $00
LIMIT   equ $80
SELECT  equ $F8                 ; ldi
VIS3    equ $63
VIS4    equ $64
VIS5    equ $65
VIS6    equ $66
VIS7    equ $67

        org $8000
        dis
        db 0
        lbr start
start:  ldw r3,.here
        sep r3
.here:  sex r3
        out 1
        db 2
        include "../common/ram1802.asm"
        lbr words

        align 256
        include "../common/vis1802.asm"
        align 256
words:
        include "../common/vis1802_start.asm"
        sep r4
        db "VITRINE TESTS THE PECOM",10,10,0
        lbr checks
        align 256
checks:
        include "../common/vis1802_checks.asm"
        lbr rom

        align 256
rom:    sep r4                  ; without the video memories there is ROM at $F000 on the 64
        db 10,"ROM AT 8000 ",0
        ldw rc,$8000
        ldn rc
        plo rd
        sep r4
        db 2,1," F000 ",0
        ldw rc,$F000
        sex r3
        out 1
        db 0
        ldn rc
        plo rd
        out 1
        db 2
        sep r4
        db 2,1,10,"DONE",10,10,0

keys:   ghi r8
        phi r7
        glo r8
        plo r7
        ldi 0                   ; the flags' keys: CAPS 1, BREAK 2
        plo rd
        bn3 .small
        inc rd
.small: bn4 .show
        inc rd
        inc rd
.show:  sep r4
        db "FLAGS ",1," KEYS",0
        ldw ra,$000A            ; two keys a line, by the low half of the address
.line:  sex ra
        inp 3                   ; into the memory there too
        ani 3
        plo rd
        sep r4
        db " ",1,0
        inc ra
        glo ra
        xri $24
        bnz .line
        br keys
        include "../common/letters_narrow.asm"
