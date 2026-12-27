; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A uPD765 for the test ROMs of Z80 machines, whether or not there is a disk. The ROM has FDC and FDCDATA, its ports, and
; z80_report.asm's `hex`.
;   fdc_test  prints its main status, what drive 0 says (command 4), what the interrupt was and the track after the drive
;             was sent to track 0 (7 and 8), and what the drive says then. It gives up on a chip that doesn't answer.
fdc_test:
        in a,(FDC)
        call hex
        call fdc_drive
        call hex
        ld a,7
        call fdc_tell
        xor a
        call fdc_tell
        ld b,0
.wait:  push bc                 ; until it says that the drive is there
        ld hl,2000
.pause: dec hl
        ld a,h
        or l
        jr nz,.pause
        ld a,8
        call fdc_tell
        call fdc_ask
        ld e,a
        cp $80
        call nz,fdc_ask
        ld d,a
        pop bc
        ld a,e
        cp $80
        jr nz,.there
        djnz .wait
.there: ld a,e
        call hex
        ld a,d
        call hex
        call fdc_drive
        jp hex

fdc_drive:
        ld a,4
        call fdc_tell
        xor a
        call fdc_tell

; a byte from it to A, or $EE
fdc_ask:
        push bc
        ld b,0
.wait:  in a,(FDC)
        and $C0
        cp $C0
        jr z,.there
        djnz .wait
        pop bc
        ld a,$EE
        ret
.there: pop bc
        in a,(FDCDATA)
        ret

; A to it
fdc_tell:
        push bc
        ld c,a
        ld b,0
.wait:  in a,(FDC)
        and $C0
        cp $80
        jr z,.ready
        djnz .wait
.ready: ld a,c
        out (FDCDATA),a
        pop bc
        ret
