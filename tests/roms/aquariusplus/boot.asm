; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own boot ROM for the Aquarius+: it asks the ESP32 for its file test.bin (test.asm) and starts it at $C000.
        cpu z80
BANK3   equ $F3
ESPC    equ $F4
ESPD    equ $F5
        org 0
        di
        ld a,51
        out (BANK3),a
        ld sp,0
        ld hl,open
        ld b,open_end-open
        call ask
        call answer             ; the file's number, which is 0
        ld hl,read
        ld b,read_end-read
        call ask
        call answer             ; the result, and how many bytes there are
        call answer
        ld e,a
        call answer
        ld d,a
        ld hl,$C000
.byte:  call answer
        ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.byte
        jp $C000

ask:    ld a,$80
        out (ESPC),a
.next:  in a,(ESPC)
        and 2
        jr nz,.next
        ld a,(hl)
        out (ESPD),a
        inc hl
        djnz .next
        ret
answer: in a,(ESPC)
        rrca
        jr nc,answer
        in a,(ESPD)
        ret

open:   db $10,0,"esp:test.bin",0
open_end:
read:   db $12,0,0,$20
read_end:
