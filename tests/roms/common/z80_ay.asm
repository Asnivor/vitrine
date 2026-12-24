; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The AY-3-8910: a few registers written and read, then a tone on each channel, noise, and the envelope.
; The ROM has AYPORTS (register 7's two top bits), FIELD (the ticks in about a sixtieth of a second), ay_write (A to
; register E) and ay_read (register E to A), which leave the other registers alone.
ay_check:                       ; Z: good
        ld e,0
.next:  ld a,e
        xor $A5
        call ay_write
        ld d,a
        call ay_read
        cp d
        ret nz
        xor a
        call ay_write
        inc e                   ; registers 0, 2, 4 have eight bits
        inc e
        ld a,e
        cp 6
        jr nz,.next
        ret

ay_play:                        ; the table at HL: register and value, $FE and ticks to wait, $FF at the end
        ld a,(hl)
        inc hl
        cp $FF
        ret z
        cp $FE
        jr z,.wait
        ld e,a
        ld a,(hl)
        inc hl
        call ay_write
        jr ay_play
.wait:  ld b,(hl)
        inc hl
        call wait
        jr ay_play

ay_song:
        db 7,AYPORTS|$3E, 0,200, 1,1, 8,15, $FE,6*FIELD
        db 7,AYPORTS|$3D, 2,100, 3,1, 8,0, 9,12, $FE,6*FIELD
        db 7,AYPORTS|$3B, 4,180, 5,0, 9,0, 10,10, $FE,6*FIELD
        db 7,AYPORTS|$37, 6,12, 10,0, 8,10, $FE,6*FIELD
        db 7,AYPORTS|$38, 8,16, 9,16, 10,16, 11,0, 12,6, 13,10, $FE,20*FIELD
        db 13,0, $FE,10*FIELD
        db 7,AYPORTS|$3F, 8,0, 9,0, 10,0, $FF
