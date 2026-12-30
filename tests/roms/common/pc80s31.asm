; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The ROM of NEC's PC-80S31 disk unit and its like, for the PC-6001, PC-8801 and PC-88VA: it tests its own 16K and asks its
; disk controller a question, then answers whatever the machine sends over the 8255s: 1 with $47 if the memory is good, 2 with
; the controller's answer, and anything else with its opposite.
        cpu z80
control equ $FF
        org 0
        di
        ld a,$91                ; A and the low half of C are inputs
        out (control),a
        ld hl,$4000
.fill:
        ld a,h
        xor l
        ld (hl),a
        inc hl
        bit 7,h
        jr z,.fill
        ld hl,$4000
        ld d,$47
.check:
        ld a,h
        xor l
        cp (hl)
        jr z,.good
        ld d,$BA
.good:
        inc hl
        bit 7,h
        jr z,.check

        xor a                   ; no command that it knows
        out ($FB),a
.wait:
        in a,($FA)
        and $C0
        cp $C0
        jr nz,.wait
        in a,($FB)
        ld e,a
.answer:
        in a,($FC)
        cp 1
        ld b,d
        jr z,.send
        cp 2
        ld b,e
        jr z,.send
        cpl
        ld b,a
.send:
        ld a,b
        out ($FD),a
        in a,($FE)              ; and the handshake's lines come back
        rlca
        rlca
        rlca
        rlca
        and $F0
        out ($FE),a
        jr .answer
