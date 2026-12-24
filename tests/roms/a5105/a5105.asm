; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Robotron A 5105: its system's 32K, whose first bytes also stand for the ROMs above and in
; the disk unit. It shows the two graphics modes for a moment, then writes what it finds, 40 characters to a line:
;   line 0      the title
;   lines 2-3   the RAM at the top, and the RAM under the ROM, which another slot shows
;   line 4      whether the disk unit's ROM is in its slot
;   line 5      loops counted between two interrupts of the timer, 20 ms apart
;   line 6      the sound: three voices, one after the other and then together, and the noise
;   lines 8-9   the keyboard's nine columns, in hexadecimal: each keeps the last code that wasn't its first
;   line 13     the sixteen inks, and line 14 the eight backgrounds
        cpu z80
GDC     equ $98                 ; status and parameters; commands go to the next
VISCHAR equ $9C                 ; the characters' patterns
VISREG  equ $9D                 ; upper four bits: the register, lower: its value
VISNUM  equ $9E                 ; the character whose pattern comes
SLOTS   equ $A8
KEYS    equ $A9
COLUMN  equ $AA
VAR     equ $8100
FRAMES  equ VAR                 ; interrupts so far
CURSOR  equ VAR+2
IDLE    equ VAR+$10             ; what each column gives with no key down
SEEN    equ VAR+$20             ; and the last that was something else
LOOK    equ VAR+$30
COPY    equ $8800               ; the text on the screen, 64 to a line
RAM_FIRST equ $80
RAM_END equ 0
LOW_RUN equ $8200
LOW_END equ $80
LOW_PORT equ SLOTS
LOW_RAM equ $AA                 ; all four pages from the slot of the RAM
LOW_ROM equ $A0                 ; the two lower ones from the ROM's

        org $0000
        di
        ld a,LOW_ROM
        out (SLOTS),a
        jp start

        org $0044               ; the timer's vector for its channel 2
        dw frame

frame:  push af
        push hl
        ld hl,(FRAMES)
        inc hl
        ld (FRAMES),hl
        pop hl
        pop af
        ei
        reti

start:  include "../common/ram8080.asm"
        ld sp,VAR
        push bc                 ; C = a fault, B = where the RAM ends
        ld hl,0
        ld (FRAMES),hl
        call clear_copy
        call lowram
        push bc

; ---- the timer: channel 0 divides by 16 and 43, channel 2 counts it 109 times. The keyboard's switch is on port B ----
        xor a
        ld i,a
        im 2
        ld a,$40
        out ($80),a
        ld a,$07
        out ($80),a
        ld a,43
        out ($80),a
        ld a,$C7
        out ($82),a
        ld a,109
        out ($82),a
        ld a,$66
        out ($91),a
        ld a,$CF
        out ($93),a
        ld a,$99
        out ($93),a
        ld a,$07
        out ($93),a
        ld a,$82
        out ($AB),a
        ld a,$50
        out (COLUMN),a

; ---- the picture: 312 lines, of them 200 of 40 words ----
        ld a,$00                ; register 0: text
        out (VISREG),a
        ld a,$13                ; 1: 40 characters, and the patterns may be written
        out (VISREG),a
        ld a,$20                ; 2: the border, black
        out (VISREG),a
        ld b,4                  ; 3 to 6: the colours of the mode with four
        ld a,$30
.inks:  out (VISREG),a
        add a,$13
        djnz .inks
        ld hl,setup
.gdc:   ld a,(hl)
        inc hl
        cp $FF
        jr z,.set
        call command
        ld b,(hl)               ; its parameters
        inc hl
        inc b
.more:  dec b
        jr z,.gdc
        ld a,(hl)
        inc hl
        call parameter
        jr .more
.set:
; the patterns: a character's leftmost dot is bit 0
        ld c,0
.char:  ld a,c
        out (VISNUM),a
        ld b,8
        sub font_first
        cp font_count
        jr nc,.own
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,font
        add hl,de
.row:   ld d,(hl)
        inc hl
        ld e,8
.turn:  rl d
        rra
        dec e
        jr nz,.turn
        out (VISCHAR),a
        djnz .row
        jr .next
.own:   ld a,c                  ; the others are patterns of their own
.lines: out (VISCHAR),a
        rlca
        djnz .lines
.next:  inc c
        jr nz,.char
        ld a,$12                ; no more patterns
        out (VISREG),a

; ---- both graphics modes, over the same words ----
        ei
        ld hl,0
        call position
        ld bc,8192
        ld a,$20                ; write words
        call command
.word:  ld a,c
        call parameter
        ld a,b
        xor c
        call parameter
        dec bc
        ld a,b
        or c
        jr nz,.word
        ld a,$01
        out (VISREG),a
        call wait
        ld a,$02
        out (VISREG),a
        call wait
        ld hl,0
        call position
        ld bc,8192
        ld a,$20
        call command
.blank: ld a,' '
        call parameter
        ld a,$07
        call parameter
        dec bc
        ld a,b
        or c
        jr nz,.blank
        xor a
        out (VISREG),a

; ---- what the memory test found ----
        ld de,0
        ld hl,t_title
        call print_at
        ld de,$0200
        ld hl,t_ram
        call print_at
        pop de                  ; E = a fault under the ROM
        pop bc
        push de
        ld a,b
        call hex
        ld a,' '
        call putc
        ld a,c
        or a
        call verdict
        ld de,$0300
        ld hl,t_under
        call print_at
        pop de
        ld a,e
        or a
        call verdict
        ld de,$0400
        ld hl,t_disk
        call print_at
        ld a,$A4                ; the second page from the disk unit's slot
        out (SLOTS),a
        ld hl,(t_title+$4000)   ; its ROM is a copy of this one
        ld a,LOW_ROM
        out (SLOTS),a
        ld de,(t_title)
        or a
        sbc hl,de
        ld hl,t_there
        jr z,.disk
        ld hl,t_none
.disk:  call print

; ---- the timer's interrupt ----
        ld de,$0500
        ld hl,t_loops
        call print_at
        ld a,(FRAMES)
        ld l,a
.sync:  ld a,(FRAMES)
        cp l
        jr z,.sync
        ld l,a
        ld de,0
.loops: inc de
        ld a,(FRAMES)
        cp l
        jr z,.loops
        ex de,hl
        call hex4

; ---- the sound: registers and values, a pause (254), the end (255) ----
        ld de,$0600
        ld hl,t_sound
        call print_at
        ld hl,sounds
.sound: ld a,(hl)
        inc hl
        cp 255
        jr z,.silent
        cp 254
        jr nz,.register
        call wait
        jr .sound
.register:
        out ($A0),a
        ld a,(hl)
        inc hl
        out ($A1),a
        jr .sound
.silent:

; ---- the colours ----
        ld hl,13*40
        call position
        ld a,$20
        call command
        ld b,16
        ld c,0
.ink:   ld a,'A'
        call parameter
        ld a,c
        inc c
        call parameter
        djnz .ink
        ld hl,14*40
        call position
        ld a,$20
        call command
        ld b,8
        ld c,$0F
.paper: ld a,'A'
        call parameter
        ld a,c
        add a,$20
        ld c,a
        sub $20
        call parameter
        djnz .paper

; ---- the keyboard, for ever: a look a frame ----
        ld hl,IDLE
        call look
        ld hl,SEEN
        call look
        ld de,$0B00
        ld hl,t_done
        call print_at
keys:   halt
        ld hl,LOOK
        call look
        ld b,9                  ; what isn't the first look's is kept
        ld hl,LOOK
        ld de,IDLE
        ld ix,SEEN
.keep:  ld a,(de)
        cp (hl)
        jr z,.idle
        ld a,(hl)
        ld (ix+0),a
.idle:  inc hl
        inc de
        inc ix
        djnz .keep
        ld de,$0800
        ld (CURSOR),de
        ld hl,SEEN
        ld b,9
.show:  ld a,(hl)
        inc hl
        call hex
        ld a,' '
        call putc
        djnz .show
        jr keys

; the nine columns, to HL
look:   ld bc,$0950             ; the recorder's motor stays off
.next:  ld a,c
        out (COLUMN),a
        in a,(KEYS)
        ld (hl),a
        inc hl
        inc c
        djnz .next
        ret

; twelve interrupts
wait:   push bc
        ld b,12
.frame: halt
        djnz .frame
        pop bc
        ret

; to the picture's controller, when it has room
command:
        push af
        call room
        pop af
        out (GDC+1),a
        ret
parameter:
        push af
        call room
        pop af
        out (GDC),a
        ret
room:   in a,(GDC)
        and 2
        jr nz,room
        ret

; the word at which to write, HL, and that the next ones follow to its right
position:
        ld a,$4C
        call command
        ld a,2
        call parameter
        ld a,$49
        call command
        ld a,l
        call parameter
        ld a,h
        jr parameter

; line D, column E; the pattern isn't needed, since the VIS has its own
glyph:  ld l,d
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld b,h
        ld c,l
        add hl,hl
        add hl,hl
        add hl,bc               ; 40 times the line
        ld d,0
        add hl,de
        call position
        ld a,$20
        call command
        ld hl,(CURSOR)          ; the character is in the copy: line * 64 + column
        ld a,h
        rrca
        rrca
        ld c,a
        and 63
        add a,hi(COPY)
        ld h,a
        ld a,c
        and 192
        add a,l
        ld l,a
        ld a,(hl)
        call parameter
        ld a,$07
        jr parameter

; HL's text at line D, column E
print_at:
        ld (CURSOR),de
        jp print

; commands of the uPD7220, each with the number of its parameters
setup:  db $00,8, $14,$26,$C1,$13,$0C,$29,$C8,$A4       ; 40 words, 200 lines and what is round them
        db $6F,0                                        ; it makes the synchronisation
        db $47,1, 40                                    ; words to a line
        db $4B,3, $07,$A0,$39                           ; characters of eight lines, no cursor
        db $46,1, 0
        db $70,4, 0,0,$80,$0C                           ; one area of 200 lines from word 0
        db $49,3, 0,0,0
        db $4A,2, $FF,$FF
        db $6B,0                                        ; show it
        db $FF

; 440, 880 and 220 Hz of 1.875 MHz over 16; in register 7 a set bit lets a voice through
sounds: db 7,$07, 0,lo(266),1,hi(266), 2,133,3,0, 4,lo(533),5,hi(533), 6,8
        db 8,12,254, 8,0,9,12,254, 9,0,10,12,254, 8,12,9,12,254
        db 9,0,10,0,7,$08,254, 8,0, 7,$07, 255

t_title: db "VITRINE TEST ROM - A 5105",0
t_ram:  db "RAM FROM 80 TO ",0
t_under: db "RAM UNDER THE ROM ",0
t_disk: db "DISK UNIT ROM ",0
t_there: db "THERE",0
t_none: db "NONE",0
t_loops: db "LOOPS IN 20 MS ",0
t_sound: db "SOUND: THREE VOICES, NOISE",0
t_done: db "DONE",0

        include "../common/screen8080.asm"
        include "../common/text8080.asm"
        include "../common/lowram.asm"
        include "../common/font.asm"
