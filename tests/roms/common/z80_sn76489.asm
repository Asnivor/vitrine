; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The SN76489A for the test ROMs of Z80 machines: each of its tones, its two kinds of noise, and silence. The ROM has
; `sn_write`, which sends A and keeps every register, and `pause`, which waits eight frames or so and keeps HL.
sn_quiet:
        ld a,$9F
.next:  call sn_write
        add a,$20
        jr nc,.next
        ret
sn_play:
        ld hl,.tune
.note:  ld a,(hl)
        inc hl
        or a
        ret z
        cp 1
        jr z,.hold
        call sn_write
        jr .note
.hold:  call pause
        jr .note
.tune:  db $8E,$0F,$90,1,$9F
        db $AA,$0D,$B2,1,$BF
        db $C6,$0A,$D4,1,$DF
        db $E5,$F0,1,$E1,1,$FF,0
