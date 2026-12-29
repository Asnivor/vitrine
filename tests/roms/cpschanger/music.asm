; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Z80's program of the test board with the first kind of sound. The YM2151's timer A interrupts it and changes the
; note; the 68000 sends a number: at 64 the drum of the MSM6295 plays, at 0 all of its voices stop and the pin changes.
        cpu z80
NOTE    equ $D000
LAST    equ $D001
PIN     equ $D002
YM      equ $F000
OKI     equ $F002
BANK    equ $F004
PIN7    equ $F006
TOLD    equ $F008

        org 0
        di
        ld sp,$D7F0
        im 1
        jp start
        ds $38-9
        jp timer

start:  xor a
        ld (NOTE),a
        ld (PIN),a
        ld (PIN7),a
        ld a,1
        ld (BANK),a
        ld hl,registers
.next:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.done
        ld b,(hl)
        inc hl
        call write
        jr .next
.done:  ld a,($8000)            ; the second bank says how loud
        and $7F
        ld b,a
        ld a,$78
        call write
        ei
loop:   ld a,(TOLD)
        ld hl,LAST
        cp (hl)
        jr z,loop
        ld (hl),a
        cp 64
        jr z,.drum
        or a
        jr nz,loop
        ld a,$78                ; every voice off
        ld (OKI),a
        ld a,(PIN)
        xor 1
        ld (PIN),a
        ld (PIN7),a
        jr loop
.drum:  ld a,$81
        ld (OKI),a
        ld a,$10
        ld (OKI),a
        ld a,$82
        ld (OKI),a
        ld a,$42
        ld (OKI),a
        jr loop

; B to the YM2151's register A
write:  push af
.busy:  ld a,(YM+1)
        rlca
        jr c,.busy
        pop af
        ld (YM),a
        nop
        nop
        ld a,b
        ld (YM+1),a
        ret

timer:  push af
        push bc
        push hl
        ld a,$14
        ld b,$15                ; again
        call write
        ld a,(NOTE)
        inc a
        and 63
        ld (NOTE),a
        ld c,a
        and 7
        jr nz,.done
        ld a,$08
        ld b,0                  ; the key up
        call write
        ld a,c
        rrca
        rrca
        rrca
        and 7
        ld hl,tune
        add a,l
        ld l,a
        ld b,(hl)
        ld a,$28
        call write
        ld a,$08
        ld b,$78
        call write
.done:  pop hl
        pop bc
        pop af
        ei
        ret

        align 16
tune:   db $4A,$4E,$51,$54,$5A,$54,$51,$4E
registers:
        db $20,$C4                      ; both sides, two operators into two
        db $40,$01,$48,$02,$50,$01,$58,$01
        db $60,$20,$68,$30,$70,$0C,$78,$0C
        db $80,$1F,$88,$1F,$90,$1F,$98,$1F
        db $A0,$05,$A8,$05,$B0,$07,$B8,$07
        db $C0,0,$C8,0,$D0,0,$D8,0
        db $E0,$26,$E8,$26,$F0,$26,$F8,$26
        db $10,$C0,$11,0,$14,$15               ; the timer: 256 times 64 clocks of the chip, 4.6 ms
        db $FF
