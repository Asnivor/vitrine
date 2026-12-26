; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The test program of both Cromemco cards: mcb216.asm and cb308.asm say where it is and where its RAM is. It tries
; the RAM, says so on the terminal through the TMS5501, and sends back what is typed, each letter followed by the next
; one of the alphabet.

STATUS  equ 0                   ; bit 7: ready to send; bit 6: a character has come
DATA    equ 1

start:  ld sp,STACK
        ld hl,t_name
        call print
        ld hl,RAM               ; each cell gets its address's bytes mixed
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp RAMEND/256
        jr nz,.fill
        ld hl,RAM
.check: ld a,l
        xor h
        cp (hl)
        jr nz,.bad
        inc hl
        ld a,h
        cp RAMEND/256
        jr nz,.check
        ld hl,t_good
        jr .say
.bad:   ld hl,t_fail
.say:   call print
echo:   in a,(STATUS)
        and $40
        jr z,echo
        in a,(DATA)
        call put
        inc a
        call put
        jr echo

print:  ld a,(hl)
        or a
        ret z
        call put
        inc hl
        jr print

put:    push af
.wait:  in a,(STATUS)
        and $80
        jr z,.wait
        pop af
        out (DATA),a
        ret

t_good: db "RAM GOOD",13,10,0
t_fail: db "RAM FAIL",13,10,0
