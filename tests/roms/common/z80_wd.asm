; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A disk controller of Western Digital's (FD1771 to WD2797, or Fujitsu's) for the test ROMs of Z80 machines, whether or not
; there is a disk.
;   before   C = its first port, of the four that follow each other
;   wd_test  says whether its track and sector registers keep what they are given, then its status after it was told to go
;            to track 0 without looking at the disk, and the track register
wd_test:
        ld a,$D0                ; whatever it does, stop
        out (c),a
        call .short
        inc c
        ld a,$55
        out (c),a
        inc c
        cpl
        out (c),a
        call .short
        in a,(c)
        cp $AA
        jr nz,.bad
        dec c
        in a,(c)
        cp $55
        push af
        inc c
        pop af
.bad:   push af
        dec c
        dec c
        pop af
        call verdict
        ld a,' '
        call putc
        ld a,$08                ; the head up, the shortest steps
        out (c),a
        ld hl,0
.busy:  call .short
        in a,(c)
        rrca
        jr nc,.there
        dec hl
        ld a,h
        or l
        jr nz,.busy
.there: in a,(c)
        call hex
        inc c
        in a,(c)
        jp hex
.short: push bc
        ld b,40
.wait:  djnz .wait
        pop bc
        ret
