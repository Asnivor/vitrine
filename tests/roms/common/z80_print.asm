; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Text for the test ROMs of Z80 machines. Each has its own `putc`, which puts the character in A at the cursor, goes to
; the next line for a 10, and keeps every register but A.

; HL's text, up to a 0. HL is after it then.
print:  ld a,(hl)
        inc hl
        or a
        ret z
        call putc
        jr print

; A: 0 is good
verdict:
        push hl
        or a
        ld hl,t_good
        jr z,.good
        ld hl,t_fault
.good:  call print
        pop hl
        ret
t_good: db "GOOD",0
t_fault: db "FAULT",0

; HL, or A, in hexadecimal
hexword:
        ld a,h
        call hex
        ld a,l
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
        push af
        call .digit
        pop af
        ret
.digit: and 15
        add a,'0'
        cp '9'+1
        jr c,.put
        add a,'A'-'9'-1
.put:   jp putc
