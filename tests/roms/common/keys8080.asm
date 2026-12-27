; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080: the keyboard, for ever. Each of its lines shows the last code that
; wasn't the one it gives with no key down.
;   before  ROWS, how many lines; IDLE, SEEN and LOOK, their bytes in RAM, all in one page
;           CURSOR and KEYS_AT, the word that it gets before the codes are written
;   look    the program's own: writes the lines' codes to HL
keys:   ld hl,IDLE
        call look
        ld hl,SEEN
        call look
.again: ld hl,LOOK
        call look
        ld b,ROWS
        ld hl,LOOK
        ld de,IDLE
.keep:  ld a,(de)
        cp (hl)
        jp z,.idle
        ld c,(hl)
        push hl
        ld a,l
        sub LOOK-SEEN
        ld l,a
        ld (hl),c
        pop hl
.idle:  inc hl
        inc de
        dec b
        jp nz,.keep
        ld hl,KEYS_AT
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,ROWS
.show:  ld a,(hl)
        inc hl
        call hex
        dec b
        jp nz,.show
        jp .again
