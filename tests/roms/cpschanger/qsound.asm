; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Z80's program of the test board with QSound, which build.py scrambles as the Kabuki wants it. It tries the banks,
; tells the 68000, counts its interrupts, and has two voices of the chip go round the listener.
        cpu z80
RESULT  equ $C010
COUNT   equ $F008
PLACE   equ $C100
DATA    equ $D000
NUMBER  equ $D002
BANK    equ $D003
READY   equ $D007

        org 0
        di
        ld sp,$CFF0
        im 1
        jp start
        ds $38-9
        push af
        ld a,(COUNT)
        inc a
        ld (COUNT),a
        pop af
        ei
        ret

start:  ld hl,$F100             ; the second memory
        ld bc,$0E00
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.fill
        ld d,'G'
        ld hl,$F100
        ld bc,$0E00
.check: ld a,l
        xor h
        cp (hl)
        jr z,.same
        ld d,'B'
.same:  inc hl
        dec bc
        ld a,b
        or c
        jr nz,.check
        ld b,3                  ; each bank says its number
.bank:  ld a,b
        ld (BANK),a
        ld a,($8000)
        cp b
        jr z,.is
        ld d,'N'
.is:    djnz .bank
        ld a,(letter)           ; and what is read isn't scrambled as what is run is
        cp 'V'
        jr z,.reads
        ld d,'S'
.reads: ld hl,registers
.next:  ld a,(hl)
        cp $FF
        jr z,.done
        call write
        jr .next
.done:  ld a,d
        ld (RESULT),a
        ei
loop:   ld a,(COUNT)
        and 15
        jr nz,loop
        ld a,(PLACE)
        inc a
        and 31
        ld (PLACE),a
        add a,$10
        ld (DATA+1),a           ; the places are 110h to 130h
        ld a,1
        ld (DATA),a
        ld a,$81
        ld (NUMBER),a
        call ready
.wait:  ld a,(COUNT)
        and 15
        jr z,.wait
        jr loop

; three bytes from HL: the number and the word, high byte first
write:  ld a,(hl)
        ld c,a
        inc hl
        ld a,(hl)
        ld (DATA),a
        inc hl
        ld a,(hl)
        ld (DATA+1),a
        inc hl
        ld a,c
        ld (NUMBER),a
ready:  ld a,(READY)
        rlca
        jr nc,ready
        ret

letter: db 'V'
; two voices: the first goes round, the second, a fifth higher, has the echo
registers:
        db $00,$80,$00, $09,$00,$00, $0A,$10,$00, $0C,$00,$40, $0D,$00,$40, $0E,$18,$00
        db $08,$80,$00, $11,$00,$00, $12,$18,$00, $14,$00,$40, $15,$00,$40, $16,$08,$00
        db $BC,$20,$00, $93,$20,$00, $D9,$07,$54
        db $FF
