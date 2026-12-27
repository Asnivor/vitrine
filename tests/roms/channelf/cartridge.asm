; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A cartridge for the Channel F's test, of the kind with 2K of RAM at $2800 and a 3853. It tests the RAM, and counts
; loops between two of the timer's interrupts. Its words stand in the scratchpad, from register 24 on.
        cpu f8
RAM     equ $2800
TEXT    equ 24

        org $0800
        db $55,$2B
        di
        li TEXT
        lr is,a
.wipe:  li ' '
        lr s,a
        lr a,is
        inc
        lr is,a
        ci 64
        bnz .wipe

; ---- the RAM. Each byte is the one before and 1Dh, and one for a carry: it repeats after 255 ----
        pi start
.fill:  lr a,0
        st
        ai $1D
        lnk
        lr 0,a
        dec 1
        bnz .fill
        dec 2
        bnz .fill
        pi start
.read:  lr a,0
        cm
        bnz .bad
        lr a,0
        ai $1D
        lnk
        lr 0,a
        dec 1
        bnz .read
        dec 2
        bnz .read
        dci GOOD
        br .told
.bad:   dci FAULT
.told:  li TEXT
        lr 4,a
        pi say

; ---- the timer ----
        li irq/256
        out $0C
        li irq&255
        out $0D
        lis 0
        lr 8,a
        lr 2,a
        lr 3,a
        lis 3                   ; the timer's interrupts, not the outside's
        out $0E
        li $A5
        out $0F
        ei
.first: lr a,8
        ci 0
        bz .first
.count: lr a,2                  ; 3 and 2: loops until the next
        inc
        lr 2,a
        bnz .same
        lr a,3
        inc
        lr 3,a
.same:  lr a,8
        ci 2
        bnz .count
        di
        dci TIMED
        pi say
        lr a,3
        lr 6,a
        pi digit
        lr a,2
        sr 4
        lr 6,a
        pi digit
        lr a,2
        lr 6,a
        pi digit
.stop:  br .stop

start:  li $A5
        lr 0,a
        lis 8
        lr 2,a
        lis 0
        lr 1,a
        dci RAM
        pop

say:    lm
        ci 0
        bz .end
        lr 5,a
        lr a,4
        lr is,a
        inc
        lr 4,a
        lr a,5
        lr s,a
        br say
.end:   pop

digit:  lr a,4
        lr is,a
        inc
        lr 4,a
        lr a,6
        ni $0F
        ai $F6
        bc .letter
        ai $3A
        br .put
.letter: ai $41
.put:   lr s,a
        pop

GOOD:   db "CARTRIDGE RAM OK ",0
FAULT:  db "CARTRIDGE RAM FAULT ",0
TIMED:  db "TIMER ",0

; The 3853 puts a 0 in bit 7 of the timer's vector.
        org $0900
irq:    lr j,w
        lr 7,a
        lr a,8
        inc
        lr 8,a
        lr a,7
        lr w,j
        ei
        pop
