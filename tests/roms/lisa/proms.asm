; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The rasters of a Lisa and of a Macintosh XL, in place of Apple's video PROMs, made from their timing alone: 56 states a
; line, 45 of them seen, 364 lines and 15 of retrace; and 48, 38, 431 and 19.
;
; The PROM is addressed by the state in the line and by two lines of the picture's address, in words: bit 8 is on A6, bit
; 14 on A7. So there are four quarters: two for the picture, which are the same, one from word 4000, the vertical sync, and
; one from word 4100, the rest of the retrace, which ends the frame once bit 7 of the address is set as well. The address
; goes on by one in every visible state, so those in the retrace set its length. The picture ends four (or six) words
; before word 4000: the first states of the next line reach it.
end_line equ $01
no_vsync equ $02
visible equ $04
end_frame equ $08
sync equ $10
no_irq equ $20
serial equ $80
picture equ no_vsync+no_irq
; The composite sync: a pulse in every line, and turned over in the vertical sync.

        org 0
; ---- the Lisa's ----
        ds 45,picture+visible
        ds 3,picture
        ds 4,picture+sync
        ds 3,picture
        db picture+end_line
        ds 8,picture

        ds 45,picture+visible
        ds 3,picture
        ds 4,picture+sync
        ds 3,picture
        db picture+end_line
        ds 8,picture

; six lines: 41 words of the first, 43 of each of the others, are 256
        ds 2,sync
        ds 43,sync+visible
        ds 3,sync
        ds 4,0
        ds 3,sync
        db sync+end_line
        ds 8,sync

; nine lines of 15 words: the last takes them past 128. The serial number's bits come in it, one in every other state.
        ds 15,picture+visible
        ds 5,picture
        db picture+serial,picture,picture+serial,picture,picture+serial,picture,picture+serial,picture
        ds 20,picture
        ds 4,picture+sync
        ds 3,picture
        db picture+end_line+end_frame
        ds 8,picture

; ---- the XL's ----
        ds 38,picture+visible
        ds 3,picture
        ds 4,picture+sync
        ds 2,picture
        db picture+end_line
        ds 16,picture

        ds 38,picture+visible
        ds 3,picture
        ds 4,picture+sync
        ds 2,picture
        db picture+end_line
        ds 16,picture

; eight lines of 32 words
        ds 6,sync
        ds 32,sync+visible
        ds 3,sync
        ds 4,0
        ds 2,sync
        db sync+end_line
        ds 16,sync

; eleven lines of 12
        ds 12,picture+visible
        ds 8,picture
        db picture+serial,picture,picture+serial,picture,picture+serial,picture,picture+serial,picture
        ds 13,picture
        ds 4,picture+sync
        ds 2,picture
        db picture+end_line+end_frame
        ds 16,picture

; ---- the sequencer of the first two disk controllers, in place of 341-0172 ----
; Every state stays where it is and does nothing: no disk is read here.
        ds 256,$08
