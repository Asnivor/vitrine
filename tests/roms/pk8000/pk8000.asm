; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the PK8000, 16K. It tests the RAM and what the four quarters of the memory can show; draws
; in each of the picture's four modes, and changes the border while it is drawn; counts loops between two interrupts, with
; a wide border and a narrow one; plays the speaker and the sound card; and shows the keys and the joysticks. Only
; instructions of the 8080, in the Z80's names.
        cpu z80
BANKS   equ $80                 ; two bits for each quarter: 0 ROM, 1 and 2 the slots, 3 RAM
KEYS    equ $81
LINES   equ $82                 ; the keyboard's line, the tape's motor, the lamp, the tape and the speaker
SYSTEM  equ $83
VIDEO   equ $84
SWITCH  equ $86                 ; bit 4 the picture, bit 5 a lamp, bit 7 the printer's strobe at rest
VIDEOC  equ $87
PAIR    equ $88
STICK1  equ $8C
STICK2  equ $8D
TEXT    equ $90                 ; where the picture's parts are
GLYPHS  equ $91
SHAPES  equ $92
TINTS   equ $93
GROUPS  equ $A0
CARD    equ $14
CARDREG equ $15

SHOWN   equ $B0
HIDDEN  equ $A0

RAM_FIRST equ $40
RAM_END equ 0
LOW_RUN equ $E000
LOW_END equ $40
LOW_PORT equ BANKS
LOW_RAM equ $FF
LOW_ROM equ $FC
STACK   equ $F000
VARS    equ $F000
CURSOR  equ VARS                ; where the next character goes
TICKS   equ VARS+2
F_HIGH  equ VARS+3
F_LOW   equ VARS+4
SEEN    equ VARS+8              ; the keys of each line, and the two joysticks

        org $0000
        di
        ld a,$82                ; port B in, the others out
        out (SYSTEM),a
        ld a,LOW_ROM
        out (BANKS),a
        ld a,$80
        out (VIDEOC),a
        ld a,HIDDEN
        out (SWITCH),a
        jp start

        org $0038
        push af
        ld a,(TICKS)
        inc a
        ld (TICKS),a
        pop af
        ei
        ret

start:
        include "../common/ram8080.asm"
        ld sp,STACK
        ld a,b
        or c
        ld (F_HIGH),a
        call lowram
        ld a,c
        ld (F_LOW),a
        xor a
        ld (TICKS),a

; ---- mode 2: each line of a character has its own two colours, from the page at $4000 ----
mode2:
        ld hl,$4000             ; places: every character in turn
.place: ld (hl),l
        inc hl
        ld a,h
        cp $43
        jp nz,.place
        ld hl,$6000             ; shapes: the address's bytes
.shape: ld a,l
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $78
        jp nz,.shape
        ld hl,$4300             ; colours, from $4000 in the page: the places' three quarters of a K serve as both
.tint:  ld a,l
        ld (hl),a
        inc hl
        ld a,h
        cp $58
        jp nz,.tint
        xor a
        out (GLYPHS),a
        out (SHAPES),a          ; $2000 of the page
        ld a,8
        out (TINTS),a           ; $0000
        ld a,$1F
        out (PAIR),a
        ld a,$50
        out (VIDEO),a
        ld a,SHOWN
        out (SWITCH),a
        ei
        ld b,30
        call wait

; ---- mode 3: the border alone, changed while it is drawn ----
border:
        ld a,$70
        out (VIDEO),a
        ld c,20
.frame: halt
        ld b,0
        ld a,c
.next:  out (PAIR),a
        add a,$10
        out (PAIR),a
        add a,$20
        dec b
        jp nz,.next
        dec c
        jp nz,.frame

; ---- mode 0: 40 narrow characters ----
narrow:
        ld hl,$8000             ; the page's names, and our letters after them
.name:  ld a,l
        and 63
        add a,32
        ld (hl),a
        inc hl
        ld a,h
        cp $88
        jp nz,.name
        ld hl,font
        ld de,$8800+font_first*8
        ld bc,font_count*8
        call copy
        xor a
        out (TEXT),a
        ld a,2
        out (GLYPHS),a
        ld a,$4F
        out (PAIR),a
        ld a,$A0
        out (VIDEO),a
        ld b,30
        call wait
        call speed
        push hl                 ; for the report

; ---- mode 1: the report ----
report:
        ld a,HIDDEN             ; its colours can only be set while the picture is off
        out (SWITCH),a
        ld a,$C0
        out (VIDEO),a
        ld hl,$C000
.space: ld (hl),' '
        inc hl
        ld a,h
        cp $C4
        jp nz,.space
        ld hl,font
        ld de,$C800+font_first*8
        ld bc,font_count*8
        call copy
        ld hl,$C800+$80*8       ; a block for each group of eight characters
.block: ld (hl),$F0
        inc hl
        ld a,h
        cp $D0
        jp nz,.block
        call paint
        ld a,SHOWN
        out (SWITCH),a

        ld hl,$C000
        ld (CURSOR),hl
        ld hl,t_title
        call print
        ld hl,$C040
        ld (CURSOR),hl
        ld hl,t_high
        call print
        ld a,(F_HIGH)
        or a
        call verdict
        ld hl,$C060
        ld (CURSOR),hl
        ld hl,t_low
        call print
        ld a,(F_LOW)
        or a
        call verdict

        ld hl,$C080
        ld (CURSOR),hl
        ld hl,t_rom
        call print
        ld a,$F0                ; the ROM in the second quarter too
        out (BANKS),a
        ld hl,$0100
        ld de,$4100
        ld c,0
.same:  ld a,(de)
        cp (hl)
        jp z,.next
        ld c,1
.next:  inc de
        inc hl
        ld a,h
        cp $10
        jp nz,.same
        ld a,LOW_ROM
        out (BANKS),a
        ld a,c
        or a
        call verdict

        ld hl,$C0A0
        ld (CURSOR),hl
        ld hl,t_slots
        call print
        ld a,$F4
        call floats
        ld c,a
        ld a,$F8
        call floats
        or c
        call verdict

        ld hl,$C0C0
        ld (CURSOR),hl
        ld hl,t_card
        call print
        ld a,2                  ; a register that keeps every bit
        out (CARDREG),a
        ld a,$5A
        out (CARD),a
        in a,(CARD)
        cp $5A
        jp z,.fitted
        ld hl,t_none
        call print
        jp .counts
.fitted:
        call verdict
.counts:
        ld hl,$C0E0
        ld (CURSOR),hl
        ld hl,t_wide
        call print
        pop hl
        call hex4
        ld hl,$C100
        ld (CURSOR),hl
        ld hl,t_narrow
        call print
        call speed
        call hex4

        ld hl,$C140             ; the thirty-two pairs of colours
        ld a,$80
.blocks:
        ld (hl),a
        inc hl
        add a,4
        jp nz,.blocks

; ---- sound ----
sounds:
        ld hl,$C180
        ld (CURSOR),hl
        ld hl,t_speaker
        call print
        ld d,3
        ld e,60
.tone:  ld c,200                ; the speaker, at three pitches
.half:  ld a,$80
        out (LINES),a
        call pause
        xor a
        out (LINES),a
        call pause
        dec c
        jp nz,.half
        ld a,e
        sub 20
        ld e,a
        dec d
        jp nz,.tone
        ld hl,$C1A0
        ld (CURSOR),hl
        ld hl,t_music
        call print
        ld hl,tune
.write: ld a,(hl)
        cp $FF
        jp z,.quiet
        inc hl
        cp $FE
        jp z,.hold
        out (CARDREG),a
        ld a,(hl)
        inc hl
        out (CARD),a
        jp .write
.hold:  ld b,20
        call wait
        jp .write
.quiet:

; ---- the keys and the joysticks, for ever ----
keyboard:
        ld hl,SEEN
        ld b,12
.clear: ld (hl),0
        inc hl
        dec b
        jp nz,.clear
        ld hl,$C200
        ld (CURSOR),hl
        ld hl,t_keys
        call print
        ld hl,$C260
        ld (CURSOR),hl
        ld hl,t_done
        call print
.again: halt
        ld hl,$C220
        ld (CURSOR),hl
        ld hl,SEEN
        ld b,0
.line:  ld a,b
        out (LINES),a
        in a,(KEYS)
        cpl
        or (hl)
        ld (hl),a
        call hex
        inc hl
        inc b
        ld a,b
        cp 10
        jp nz,.line
        ld a,' '
        call putc
        in a,(STICK1)
        and $3F
        or (hl)
        ld (hl),a
        call hex
        inc hl
        in a,(STICK2)
        and $3F
        or (hl)
        ld (hl),a
        call hex
        ld a,(SEEN+6)           ; the lamps follow the first shift
        rrca
        sbc a,a
        and $20
        or $90
        out (SWITCH),a
        jp .again

; ---- parts ----

; B frames
wait:   halt
        dec b
        jp nz,wait
        ret

; HL = the loops between two interrupts
speed:  ld hl,0
        halt
        ld a,(TICKS)
        ld b,a
.loop:  inc hl
        ld a,(TICKS)
        cp b
        jp z,.loop
        ret

; A = 0 if the second quarter floats with these banks
floats: out (BANKS),a
        ld hl,$4000
        ld b,0
.next:  ld a,(hl)
        cpl
        or b
        ld b,a
        inc hl
        ld a,h
        cp $50
        jp nz,.next
        ld a,LOW_ROM
        out (BANKS),a
        ld a,b
        ret

; BC bytes from HL to DE
copy:   ld a,(hl)
        ld (de),a
        inc hl
        inc de
        dec bc
        ld a,b
        or c
        jp nz,copy
        ret

pause:  ld b,e
.next:  dec b
        jp nz,.next
        ret

; the colours of mode 1's groups: the letters' white on blue, then every pair of a sort
paint:  ld a,$4F
        out (GROUPS+4),a
        out (GROUPS+5),a
        out (GROUPS+6),a
        out (GROUPS+7),a
        out (GROUPS+8),a
        out (GROUPS+9),a
        out (GROUPS+10),a
        out (GROUPS+11),a
        ld a,$F0
        out (GROUPS+16),a
        ld a,$E1
        out (GROUPS+17),a
        ld a,$D2
        out (GROUPS+18),a
        ld a,$C3
        out (GROUPS+19),a
        ld a,$B4
        out (GROUPS+20),a
        ld a,$A5
        out (GROUPS+21),a
        ld a,$96
        out (GROUPS+22),a
        ld a,$87
        out (GROUPS+23),a
        ld a,$78
        out (GROUPS+24),a
        ld a,$69
        out (GROUPS+25),a
        ld a,$5A
        out (GROUPS+26),a
        ld a,$4B
        out (GROUPS+27),a
        ld a,$3C
        out (GROUPS+28),a
        ld a,$2D
        out (GROUPS+29),a
        ld a,$1E
        out (GROUPS+30),a
        ld a,$0F
        out (GROUPS+31),a
        ret

putc:   push hl
        ld hl,(CURSOR)
        ld (hl),a
        inc hl
        ld (CURSOR),hl
        pop hl
        ret

        include "../common/text8080.asm"
        include "../common/lowram.asm"
        include "../common/font.asm"

t_title: db "VITRINE TEST ROM FOR THE PK8000",0
t_high: db "RAM FROM 4000 ",0
t_low:  db "RAM BEHIND THE ROM ",0
t_rom:  db "ROM IN ANOTHER QUARTER ",0
t_slots: db "EMPTY SLOTS ",0
t_card: db "SOUND CARD ",0
t_none: db "NONE",0
t_wide: db "LOOPS A FRAME, WIDE   ",0
t_narrow: db "LOOPS A FRAME, NARROW ",0
t_speaker: db "SPEAKER",0
t_music: db "SOUND CARD: A, B, C, NOISE",0
t_keys: db "KEYS",0
t_done: db "DONE",0

; the sound card's registers and what they get; $FE is a rest of twenty frames
tune:   db 0,$FA,1,0,7,$3E,8,15,$FE,8,0
        db 2,$C8,3,0,7,$3D,9,15,$FE,9,0
        db 4,$96,5,0,7,$3B,10,15,$FE,10,0
        db 6,16,7,$37,8,16,11,0,12,16,13,0,$FE,8,0,$FF
