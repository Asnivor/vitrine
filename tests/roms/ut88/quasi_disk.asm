; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The quasi-disk: how many banks of 64K the stack reaches, and whether the last of them is good. For a machine without an
; interrupt, as every word of a bank is written.
BANKS   equ $40                 ; the bank whose bit is low
quasi_disk:
        call say
        db 0,6,"QUASI-DISK: ",0
        ld hl,0
        add hl,sp
        ex de,hl                ; the stack, while the banks have SP
        ld c,$7F                ; each bank gets its bit, the last bank first
.mark:  ld a,c
        out (BANKS),a
        ld sp,$8002
        ld h,a
        push hl
        ld a,c
        rrca
        ld c,a
        cp $7F
        jp nz,.mark
        ld a,$FF                ; then the RAM, where the banks that aren't there have written
        out (BANKS),a
        ld h,a
        ld sp,$8002
        push hl
        ld b,0
        ld c,$FE                ; until they are counted, the next one's bit
.count: ld a,c
        out (BANKS),a
        ld sp,$8000
        pop hl
        cp h
        jp nz,.counted
        rlca
        ld c,a
        inc b
        ld a,b
        cp 8
        jp nz,.count
.counted:
        ld a,b
        or a
        ld a,c
        ld c,0
        jp z,.none
        rrca                    ; the last one there: every word its own address
        out (BANKS),a
        ld sp,0
        ld hl,$FFFE
.fill:  push hl
        dec hl
        dec hl
        ld a,h
        or l
        jp nz,.fill
        push hl
        ld sp,0
.check: pop hl                  ; what is at an address is the address
        push de
        ex de,hl
        ld hl,0
        add hl,sp
        ex de,hl
        ld a,l
        xor e
        ld e,a
        ld a,h
        xor d
        or e
        or c
        ld c,a
        pop de
        ld hl,0
        add hl,sp
        ld a,h
        or l
        jp nz,.check
.none:  ld a,$FF
        out (BANKS),a
        ex de,hl
        ld sp,hl
        ld a,b
        call hex
        call say
        db 15,6,"BANKS ",0
        ld a,c
        or a
        jp verdict
