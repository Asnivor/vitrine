; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Juku: 16K in the place of its monitor. It draws what it finds:
;   line 0      the title
;   lines 2-3   the RAM beside the ROM, with the picture's, and the RAM under it, which only one memory map shows
;   line 4      the ROM's last 10K where the second map puts them
;   line 5      loops counted between two frame interrupts
;   line 6      the speaker: a low, a middle and a high tone, the last one soft
;   lines 8-11  the keyboard's sixteen columns, in hexadecimal: each keeps the last code that wasn't its first
; Only instructions of the 8080, in the Z80's names.
        cpu z80
PPI     equ $04                 ; port A: column and loudness, B: keys, C: the memory map
FRAMES  equ $4F00               ; frame interrupts so far
CURSOR  equ $4F02
IDLE    equ $4F10               ; what each column gives with no key down
SEEN    equ $4F20               ; and the last that was something else
COPY    equ $5000               ; the text on the screen, 64 to a line
PICTURE equ $D800
RAM_FIRST equ $40
RAM_END equ 0
LOW_RUN equ $4200
MAP_RUN equ $4300
LOW_END equ $40
LOW_PORT equ PPI+2
LOW_RAM equ 3
LOW_ROM equ 0

        org $0000
        di
        jp start

        org $0128               ; the interrupt controller calls here for its input 5
        push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        ld a,$20
        out ($00),a
        pop hl
        pop af
        ei
        ret

start:  ld a,$9B                ; the printer's ports are inputs
        out ($0F),a
        ld a,$82                ; A and C outputs, B an input
        out (PPI+3),a
        ld a,LOW_ROM
        out (PPI+2),a
        ld a,$0F
        out (PPI),a
        include "../common/ram8080.asm"
        ld sp,$4F00
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,0
        ld (FRAMES),hl
        call clear_copy
        ld hl,PICTURE
.clear: ld (hl),0
        inc hl
        ld a,h
        or l
        jp nz,.clear

; ---- the picture's timers: 64 characters by 313 lines, of them 40 by 240 of picture ----
        ld hl,timers
.timer: ld a,(hl)
        inc hl
        or a
        jp z,.timed
        ld b,(hl)
        inc hl
        push hl                 ; an 8080 has its port in the instruction, so OUT is put together in RAM
        ld hl,OUT_RUN
        ld (hl),$D3
        inc hl
        ld (hl),a
        inc hl
        ld (hl),$C9
        pop hl
        ld a,b
        call OUT_RUN
        jp .timer
OUT_RUN equ $4F40
.timed:
        ld hl,0
        ld (CURSOR),hl
        ld hl,t_title
        call print
        ld hl,2*256
        ld (CURSOR),hl
        ld hl,t_ram
        call print
        pop bc
        push bc
        ld a,b                  ; the page after the last RAM
        call hex
        ld a,' '
        call putc
        pop bc
        ld a,c
        or a
        call verdict

        ld hl,3*256
        ld (CURSOR),hl
        ld hl,t_under
        call print
        call lowram
        ld a,c
        or a
        call verdict

; ---- the second memory map: what is at $1800 is at $D800 too ----
        ld hl,4*256
        ld (CURSOR),hl
        ld hl,t_map
        call print
        ld hl,map_code          ; the ROM isn't at 0 in that map, so this runs in RAM
        ld de,MAP_RUN
        ld b,map_code_end-map_code
.copy:  ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.copy
        ld hl,$1800
        ld b,0
.sum:   ld a,(hl)
        add a,b
        rlca
        ld b,a
        inc hl
        ld a,h
        cp $40
        jp nz,.sum
        ld c,b
        call MAP_RUN
        ld a,b
        cp c
        call verdict

; ---- the frame interrupt ----
        ld a,$12                ; one controller, calls eight bytes apart from $0100
        out ($00),a
        ld a,$01
        out ($01),a
        ld a,$DF
        out ($01),a
        ei
        ld hl,5*256
        ld (CURSOR),hl
        ld hl,t_loops
        call print
        ld hl,(FRAMES)
.sync:  ld a,(FRAMES)
        cp l
        jp z,.sync
        ld l,a
        ld de,0
.loops: inc de
        ld a,(FRAMES)
        cp l
        jp z,.loops
        ex de,hl
        call hex4

; ---- the speaker ----
        ld hl,6*256
        ld (CURSOR),hl
        ld hl,t_sound
        call print
        ld a,$1F                ; loud
        out (PPI),a
        ld a,$76                ; the third timer's channel 1 makes a square wave of 2 MHz over what it is given
        out ($1B),a
        ld a,lo(9091)           ; 220 Hz
        out ($19),a
        ld a,hi(9091)
        out ($19),a
        call wait
        ld a,lo(4545)           ; 440 Hz
        out ($19),a
        ld a,hi(4545)
        out ($19),a
        call wait
        ld a,$0F                ; soft
        out (PPI),a
        ld a,lo(2273)           ; 880 Hz
        out ($19),a
        ld a,hi(2273)
        out ($19),a
        call wait
        ld a,$70                ; and low until it is given a number
        out ($1B),a

; ---- the keyboard, for ever: a look a frame ----
        ld hl,IDLE
        call look
        ld hl,IDLE
        ld de,SEEN
        ld b,16
.start: ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec b
        jp nz,.start
        ld hl,13*256
        ld (CURSOR),hl
        ld hl,t_done
        call print
keys:   halt
        ld hl,LOOK
        call look
        ld b,16                 ; what isn't the first look's is kept
        ld hl,LOOK
        ld de,IDLE
.keep:  ld a,(de)
        cp (hl)
        jp z,.idle
        ld c,(hl)
        push hl
        ld a,l
        add a,SEEN-LOOK
        ld l,a
        ld (hl),c
        pop hl
.idle:  inc hl
        inc de
        dec b
        jp nz,.keep
        ld hl,8*256
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,16
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        dec b
        jp z,keys
        ld a,b
        cp 8
        jp nz,.show
        push hl
        ld hl,10*256
        ld (CURSOR),hl
        pop hl
        jp .show
LOOK    equ $4F30

; copied to MAP_RUN: the sum of $D800 to the top in the second map
map_code:
        ld a,1
        out (PPI+2),a
        ld hl,PICTURE
        ld b,0
.sum:   ld a,(hl)
        add a,b
        rlca
        ld b,a
        inc hl
        ld a,h
        or l
        jp nz,.sum+MAP_RUN-map_code
        ld a,LOW_ROM
        out (PPI+2),a
        ret
map_code_end:

; the sixteen columns' codes, to HL
look:   ld b,16
        ld c,0
.next:  ld a,c
        out (PPI),a
        in a,(PPI+1)
        ld (hl),a
        inc hl
        inc c
        dec b
        jp nz,.next
        ret

; twelve frames
wait:   push bc
        ld b,12
.frame: halt
        dec b
        jp nz,.frame
        pop bc
        ret

; line D, column E: 40 bytes to a line of dots, 320 to a line of text
glyph:  push hl
        ld l,d
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl               ; 64 lines
        ld a,h
        add a,d                 ; and 256
        add a,hi(PICTURE)
        ld h,a
        ld d,0
        add hl,de
        pop de                  ; the pattern
        ld b,8
.row:   ld a,(de)
        ld (hl),a
        inc de
        push bc
        ld bc,40
        add hl,bc
        pop bc
        dec b
        jp nz,.row
        ret

timers: db $13,$15,$13,$53,$13,$93,$17,$73,$17,$93,$17,$34      ; how each channel counts
        db $14,$39,$14,$01                                      ; 313 lines from 0
        db $1B,$1F,$1B,$76,$1B,$B0
        db $10,$64,$18,$32,$1A,$FF,$1A,$FF                      ; 64 characters
        db $11,$24,$12,$08                                      ; 24 without a picture, 8 before the pulse
        db $15,$72,$15,$00,$16,$25                              ; 72 lines without a picture, 25 before the pulse
        db 0

t_title: db "VITRINE TEST ROM - JUKU",0
t_ram:  db "RAM FROM 40 TO ",0
t_under: db "RAM UNDER THE ROM ",0
t_map:  db "ROM AT D800 ",0
t_loops: db "LOOPS A FRAME ",0
t_sound: db "SOUND: THREE TONES",0
t_done: db "DONE",0

        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/lowram.asm"
        include "../common/font.asm"
