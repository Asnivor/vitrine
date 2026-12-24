; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080: words and numbers. The program has putc, which shows A and keeps
; every register but the flags.

; HL's text, up to a 0
print:  push af
.next:  ld a,(hl)
        inc hl
        or a
        jp z,.end
        call putc
        jp .next
.end:   pop af
        ret

; GOOD if Z is set, else FAULT
verdict:
        push hl
        ld hl,t_good
        jp z,.good
        ld hl,t_fault
.good:  call print
        pop hl
        ret

; HL in hexadecimal
hex4:   ld a,h
        call hex
        ld a,l

; A in hexadecimal
hex:    push af
        rrca
        rrca
        rrca
        rrca
        call .digit
        pop af
.digit: and 15
        add a,'0'
        cp '9'+1
        jp c,putc
        add a,'A'-'9'-1
        jp putc

t_good: db "GOOD",0
t_fault: db "FAULT",0
