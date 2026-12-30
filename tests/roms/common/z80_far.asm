; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For the test ROMs of Z80 machines whose RAM can take the ROM's place: tests such RAM from a copy of itself further up.
; Interrupts are off. The ROM has FAR_PORT; FAR_ROM, what to write there to have the ROM; FAR_RUN, where in RAM the copy
; goes; and z80_ram_test.asm.
;   before    A = what to write to the port for the RAM, D = its first page, C = how many pages
;   far_test  A = 0 if it is good, 1 if not, 2 if there is none
;   far_say   prints that
far_test:
        push af
        push bc
        push de
        ld hl,.code
        ld de,FAR_RUN
        ld bc,.end-.code
        ldir
        ld hl,ram_test          ; which has no address of its own in it
        ld bc,ram_test_end-ram_test
        ldir
        pop de
        pop bc
        pop af
        jp FAR_RUN
.code:  out (FAR_PORT),a
        ld h,d
        ld l,0
        ld a,(hl)
        cpl
        ld (hl),a
        cp (hl)
        ld e,2
        jr nz,.done
        ld ix,FAR_RUN+.done-.code
        jr .end
.done:  ld a,FAR_ROM
        out (FAR_PORT),a
        ld a,e
        ret
.end:

far_say:
        cp 2
        jr z,.none
        or a
        jp verdict
.none:  ld hl,t_none
        jp print
t_none: db "NONE",0
