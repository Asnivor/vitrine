; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The part that the test ROMs of the Radio-86RK's family share. An 8275 shows 78 characters by 30 lines that an 8257 brings
; it from the RAM. What this writes, from the second column on:
;   line 0      the title; its first cell has the attribute the rest of the picture keeps
;   line 2      the RAM, tested before anything is written
;   line 3      how often a loop goes round from one end of the 8275's picture to the next
;   line 4      three tones on INTE, which is a speaker, or another set of characters, or nothing
;   lines 5-12  what only this machine has
;   line 14     each attribute with the same three letters: none, reverse, underline, highlight, blinking, the two pins
;   lines 16-17 the 128 characters
;   line 28     the keyboard's eight lines, and its three shift keys
; The program that includes this gives the ports (CRT, DMA, KEY_OUT, KEY_IN, KEY_C, KEY_CONTROL, KEY_MODE), PARAMETER4,
; NORMAL, RAM_FIRST and RAM_END, the title and `extra`. Only instructions of the 8080, in the Z80's names.
COLUMNS equ 78
CELLS   equ $3000               ; in every machine's RAM
CELLS_END equ CELLS+COLUMNS*30
CURSOR  equ $3E00
IDLE    equ $3E10
SEEN    equ $3E30
LOOK    equ $3E50
TICKS   equ $3E70
STACK   equ $3F80
ROWS    equ 9
KEYS_AT equ 28*256+1

        include "../common/ram8080.asm"
        ld sp,STACK
        push bc
        ld hl,CELLS
.clear: ld (hl),' '
        inc hl
        ld a,h
        cp $3E
        jp nz,.clear
        ld a,NORMAL
        ld (CELLS),a
        ld a,KEY_MODE
        ld (KEY_CONTROL),a
        call picture

        ld hl,1
        ld (CURSOR),hl
        ld hl,title
        call print
        call say
        db 1,2,"RAM TO ",0
        pop bc
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict

        call say
        db 1,3,"A PICTURE LASTS ",0
        ld b,3                  ; the first is not a whole one
.picture: ld hl,0
.wait:  inc hl
        ld a,(CRT+1)            ; reading the status takes the flag away
        and $20
        jp nz,.ended
        ld a,h
        or a
        jp p,.wait
        jp .none                ; it never comes
.ended: dec b
        jp nz,.picture
.none:  call hex4

        call say
        db 1,4,"INTE: THREE TONES",0
        ld d,60
.inte:  ld bc,150
.wave:  ei
        ld a,d
.high:  dec a
        jp nz,.high
        di
        ld a,d
.low:   dec a
        jp nz,.low
        dec bc
        ld a,b
        or c
        jp nz,.wave
        ld a,d
        sub 20
        ld d,a
        jp nz,.inte
        call extra

        ld hl,CELLS+14*COLUMNS
        ld de,attributes
.attribute: inc hl
        ld a,(de)
        ld (hl),a
        inc hl
        ld (hl),'A'
        inc hl
        ld (hl),'B'
        inc hl
        ld (hl),'C'
        inc de
        inc a
        jp nz,.attribute
        ld (hl),' '             ; the last isn't one, so that the text before it goes too
        dec hl
        ld (hl),' '
        dec hl
        ld (hl),' '
        dec hl
        ld (hl),NORMAL
        ld hl,CELLS+16*COLUMNS+1
        xor a
.first: ld (hl),a
        inc hl
        inc a
        cp 64
        jp nz,.first
        ld hl,CELLS+17*COLUMNS+1
.second: ld (hl),a
        inc hl
        inc a
        jp p,.second

        call say
        db 1,26,"DONE",0
        include "../common/keys8080.asm"

attributes: db $80,$90,$A0,$81,$82,$84,$88,$FF

; the 8275 and the 8257 as this program wants them
picture: ld hl,CRT+1
        ld (hl),0
        dec hl
        ld (hl),COLUMNS-1
        ld (hl),29
        ld (hl),$99
        ld (hl),PARAMETER4
        inc hl
        ld (hl),$80             ; the cursor out of the picture
        dec hl
        ld (hl),$7F
        ld (hl),$3F
        inc hl
        ld (hl),$27
        ld hl,DMA+8
        ld (hl),$80
        ld l,lo(DMA)+4
        ld (hl),lo(CELLS)
        ld (hl),hi(CELLS)
        inc l
        ld (hl),lo(COLUMNS*30-1)
        ld (hl),hi(COLUMNS*30-1)+$40
        ld l,lo(DMA)+8
        ld (hl),$A4
        ret

look:   ld c,$FE
        ld b,8
.line:  ld a,c
        ld (KEY_OUT),a
        ld a,(KEY_IN)
        ld (hl),a
        inc hl
        ld a,c
        rlca
        ld c,a
        dec b
        jp nz,.line
        ld a,(KEY_C)
        ld (hl),a
        ret

; A at the cursor
putc:   push af
        push bc
        push de
        push hl
        push af
        ld hl,(CURSOR)
        ld b,h
        ld e,l
        ld d,0
        ld hl,CELLS
        add hl,de
        ld de,COLUMNS
        inc b
.line:  dec b
        jp z,.there
        add hl,de
        jp .line
.there: pop af
        ld (hl),a
        ld hl,(CURSOR)
        inc l
        ld (CURSOR),hl
        pop hl
        pop de
        pop bc
        pop af
        ret

        include "../common/region8080.asm"
        include "../common/say8080.asm"
        include "../common/text8080.asm"
