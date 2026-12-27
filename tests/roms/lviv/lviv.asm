; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PK-01 Lviv: 16K in the place of its BASIC. It writes what it finds:
;   line 0      the title
;   lines 2-3   the 48K of RAM and the picture's 16K, tested before anything is written
;   line 4      the page bit: with it low, the RAM of 8000 is at 0 as well
;   line 5      the speaker: a tone from port C, the same from a loop in the RAM, whose accesses wait, and one from port B
;   line 6      the four colours; the palette goes through its 128 values below them, several to a picture
;   line 28     the keyboard's twelve lines and the stick's five contacts, in hexadecimal
; Only instructions of the 8080, in the Z80's names.
        cpu z80
SYSTEM  equ $00                 ; the PPI with the palette (B), and the page and the sound (C)
KEYBOARD equ $10
PAGE    equ $02                 ; port C: high, RAM at 4000, else the picture
RAM_FIRST equ 0
RAM_END equ $C0
COPY    equ $B000
CURSOR  equ $B800
IDLE    equ $B810
SEEN    equ $B830
LOOK    equ $B850
ROWS    equ 13
KEYS_AT equ 28*256
IN_RAM  equ $9000               ; the tone's second place
STACK   equ $BF00

        org $C000
        jp start                ; the ROM is everywhere until the first write to a port
start:  ld a,$88
        out (SYSTEM+3),a
        out (SYSTEM+3),a        ; the palette and the sound out, the upper half of C in
        ld a,PAGE
        out (SYSTEM+2),a
        ld a,$80+$0F
        out (SYSTEM+1),a
        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld hl,$1234             ; for the page bit
        ld ($8010),hl
        ld hl,$5678
        ld ($0010),hl
        xor a
        out (SYSTEM+2),a        ; the picture
        ld hl,($0010)           ; is this the RAM of 8010?
        push hl
        ld h,$40
        ld b,$80
        call region
        push af
        call clear_copy

        call say
        db 0,0,"VITRINE TEST ROM - PK-01 LVIV",0
        call say
        db 0,2,"RAM TO ",0
        pop af                  ; the picture's result
        pop de                  ; the word at 0010
        pop bc
        push de
        push af
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        call say
        db 0,3,"PICTURE'S RAM ",0
        pop af
        call verdict
        call say
        db 0,4,"PAGE BIT ",0
        pop hl
        ld a,h
        xor $12
        ld h,a
        ld a,l
        xor $34
        or h
        call verdict

; ---- the speaker ----
        call say
        db 0,5,"SOUND: THREE TONES",0
        ld bc,60
        call tone
        ld hl,tone_ram          ; the same from the RAM
        ld de,IN_RAM
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        ld a,l
        cp lo(tone_end)
        jp nz,.copy
        ld bc,60
        call IN_RAM
        ld de,120
.port_b: ld a,$0F
        call half
        ld a,$8F
        call half
        dec de
        ld a,d
        or e
        jp nz,.port_b

; ---- the colours: sixteen lines of each ----
        call say
        db 0,6,"FOUR COLOURS, 128 PALETTES",0
        ld hl,$4000+7*512
        ld de,bars
.bar:   ld a,(de)
        inc de
        ld b,0                  ; 256 bytes are four lines
        ld c,4
.paint: ld (hl),a
        inc hl
        dec b
        jp nz,.paint
        dec c
        jp nz,.paint
        ld a,e
        cp lo(bars_end)
        jp nz,.bar
        ld d,8                  ; the palettes, eight times over
.round: ld e,$80
.palette: ld a,e
        out (SYSTEM+1),a
        ld a,120
.wait:  dec a
        jp nz,.wait
        inc e
        jp nz,.palette
        dec d
        jp nz,.round
        ld a,$8F
        out (SYSTEM+1),a

        ld a,$8A                ; the keyboard: A and half of C drive it, B and the other half read it
        out (KEYBOARD+3),a
        call say
        db 0,26,"DONE",0
        include "../common/keys8080.asm"

half:   out (SYSTEM+1),a
        ld b,60
.wait:  dec b
        jp nz,.wait
        ret

; BC waves from port C
tone:   ld a,1
        out (SYSTEM+2),a
        ld d,60
.high:  dec d
        jp nz,.high
        xor a
        out (SYSTEM+2),a
        ld d,60
.low:   dec d
        jp nz,.low
        dec bc
        ld a,b
        or c
        jp nz,tone
        ret

; the same, to run in the RAM
tone_ram:
        ld a,1
        out (SYSTEM+2),a
        ld d,60
.high:  dec d
        jp nz,.high-tone_ram+IN_RAM
        xor a
        out (SYSTEM+2),a
        ld d,60
.low:   dec d
        jp nz,.low-tone_ram+IN_RAM
        dec bc
        ld a,b
        or c
        jp nz,IN_RAM
        ret
tone_end:

; the twelve lines, then the stick: a bit for each of its contacts, and 7 where none is
look:   ld c,$FE
        ld b,8
.main:  ld a,c
        out (KEYBOARD),a
        in a,(KEYBOARD+1)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.main
        ld a,$FF
        out (KEYBOARD),a
        ld c,$FE
        ld b,4
.others: ld a,c
        out (KEYBOARD+2),a
        in a,(KEYBOARD+2)
        and $F0
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.others
        ld a,$0F
        out (KEYBOARD+2),a
        ld bc,$05FE             ; the stick's contacts, one of port A's lines at a time
        ld d,0
.stick: ld a,c
        out (SYSTEM),a
        in a,(SYSTEM+2)
        and $80
        or d
        rrca
        ld d,a
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.stick
        ld (hl),d
        ret

; the character with the pattern at HL, at line D and column E: its four left dots, then the others, in colour 3
glyph:  ld a,d
        add a,a
        add a,$40
        ld b,a
        ld a,e
        add a,a
        ld c,a
        ld d,8
.row:   ld a,(hl)
        and $F0
        ld e,a
        rrca
        rrca
        rrca
        rrca
        or e
        ld (bc),a
        inc bc
        ld a,(hl)
        and $0F
        ld e,a
        rlca
        rlca
        rlca
        rlca
        or e
        ld (bc),a
        inc hl
        ld a,c
        add a,63
        ld c,a
        ld a,b
        adc a,0
        ld b,a
        dec d
        jp nz,.row
        ret

bars:   db $00,$0F,$F0,$FF      ; the byte's halves are its dots' two bits
bars_end:
        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
