; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Z80's program in the test cartridge for the Neo Geo. A command arrives as an interrupt:
;   1  the test of the RAM: 47h ("G"), or 42h ("B")
;   2  what is in the four windows: a byte that each bank has at its start, added up
;   3  how often the YM2610's timer has come, and it begins again at nought
;   4  the voices, one after the other: a tone, noise, FM on the left, samples on the right, and samples of any rate
        cpu z80
RAM     equ $F800
COUNT   equ $FF00
RESULT  equ $FF01
VOICE   equ $FF02
WAIT    equ $FF03

        org 0
        di
        ld sp,$FFFC
        im 1
        jp start
        ds $38-9
        jp timer
        ds $66-$3B
        jp command

start:  ld hl,RAM               ; the RAM, but for the stack
        ld bc,$0700
        ld d,'G'
.fill:  ld a,l
        xor h
        ld (hl),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.fill
        ld hl,RAM
        ld bc,$0700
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
        ld a,d
        ld (RESULT),a
        xor a
        ld (COUNT),a
        ld (VOICE),a
        ld (WAIT),a
        ld hl,quiet
        call registers
        ld a,1
        out ($08),a             ; commands may come
        ei
loop:   ld a,(VOICE)
        or a
        jr z,loop
        ld c,a
        ld a,(COUNT)
        cp 8                    ; ticks for a voice
        jr c,loop
        xor a
        ld (COUNT),a
        ld a,c
        inc a
        ld (VOICE),a
        ld hl,tone
        cp 2
        jr z,.play
        ld hl,noise
        cp 3
        jr z,.play
        ld hl,fm
        cp 4
        jr z,.play
        ld hl,samples
        cp 5
        jr z,.play
        ld hl,anyrate
        cp 6
        jr z,.play
        xor a
        ld (VOICE),a
        ld hl,silence
.play:  di
        call registers
        ei
        jr loop

; the registers of the first half as (number, value), 0FFh, those of the second, 0FFh
registers:
.first: ld a,(hl)
        inc hl
        cp $FF
        jr z,.second
        out ($04),a
        call pause
        ld a,(hl)
        inc hl
        out ($05),a
        call pause
        jr .first
.second: ld a,(hl)
        inc hl
        cp $FF
        ret z
        out ($06),a
        call pause
        ld a,(hl)
        inc hl
        out ($07),a
        call pause
        jr .second
pause:  push bc
        ld b,8
.on:    djnz .on
        pop bc
        ret

timer:  push af
        ld a,$27
        out ($04),a
        call pause
        ld a,$2A                ; the timer goes on
        out ($05),a
        ld a,(COUNT)
        inc a
        ld (COUNT),a
        pop af
        ei
        ret

command:
        push af
        push bc
        push hl
        in a,($00)
        cp 1
        jr z,.ram
        cp 2
        jr z,.windows
        cp 3
        jr z,.count
        cp 4
        jr z,.voices
        jr .done
.ram:   ld a,(RESULT)
        jr .answer
.windows: ld a,3
        in a,($0B)              ; bank 3 of 16K at 8000h
        ld a,6
        in a,($0A)              ; bank 6 of 8K at C000h: the same place
        ld a,14
        in a,($09)              ; 4K at E000h: 14, the second half of 7
        ld a,31
        in a,($08)              ; 2K at F000h: 31, the last
        ld a,($8000)
        ld b,a
        ld a,($C000)
        add a,b
        ld b,a
        ld a,($E000)
        add a,b
        ld b,a
        ld a,($F000)
        add a,b
        jr .answer
.count: ld a,(COUNT)
        ld b,a
        xor a
        ld (COUNT),a
        ld a,b
        jr .answer
.voices: xor a
        ld (COUNT),a
        ld a,1
        ld (VOICE),a
        ld a,'V'
.answer: out ($0C),a
.done:  pop hl
        pop bc
        pop af
        retn

; the timer B: 18.4 ms
quiet:  db $26,$C0,$27,$2A,$07,$3F,$08,0,$09,0,$0A,0,$28,$01,$28,$02,$28,$05,$28,$06,$10,$01,$10,$00,$FF
        db $00,$BF,$01,$3F,$FF
silence: db $07,$3F,$08,0,$10,$01,$10,$00,$28,$02,$FF,$00,$BF,$FF
tone:   db $00,$80,$01,$00,$08,$0F,$07,$3E,$FF,$FF
noise:  db $06,$10,$07,$37,$08,$0C,$FF,$FF
fm:     db $07,$3F,$08,0
        db $31,$01,$35,$02,$39,$01,$3D,$04      ; the second channel of three: the operators' multiples
        db $41,$20,$45,$28,$49,$24,$4D,$18      ; their levels
        db $51,$1F,$55,$1F,$59,$1F,$5D,$1F
        db $61,0,$65,0,$69,0,$6D,0
        db $71,0,$75,0,$79,0,$7D,0
        db $81,$0F,$85,$0F,$89,$0F,$8D,$0F
        db $B1,$07,$B5,$80,$A5,$22,$A1,$69,$28,$F1
        db $FF,$FF
samples: db $28,$01,$FF
        db $01,$3F,$08,$5F,$10,$00,$18,$00,$20,$07,$28,$00,$00,$01,$FF
anyrate: db $10,$01,$10,$00,$11,$C0,$12,$08,$13,$00,$14,$0F,$15,$00,$19,$00,$1A,$40,$1B,$FF,$10,$90,$FF
        db $00,$81,$FF

        org $C000
        db $10
        org $E000
        db $20
        org $F800
        db $40
        org $FFFF
        db 0
