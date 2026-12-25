; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the NABU PC, 4K. It tests the RAM, that behind the ROM and the picture's; shows the sixteen
; colours and some sprites; counts loops between two of the picture's interrupts; asks the network adapter for its state,
; the time and a program that it hasn't got; looks for the floppy unit's card; plays each part of the AY; and shows what
; the keyboard (keyboard.asm) sends.
        cpu z80
CONTROL equ $00                 ; 1 the RAM behind the ROM, 4 the printer's strobe at rest
SOUND   equ $40
SELECT  equ $41
NET     equ $80
KEYS    equ $90
KEYCTL  equ $91
VIDEO   equ $A0
VIDEOC  equ $A1
PRINTER equ $B0
DISK    equ $C0
DISKSEL equ $CF

NAMES   equ $1800               ; in the picture's memory
SPRITES equ $1B00
COLOURS equ $2000

RAM_FIRST equ $10
RAM_END equ 0
LOW_RUN equ $E000
LOW_END equ $10
LOW_PORT equ CONTROL
LOW_RAM equ 5
LOW_ROM equ 4
STACK   equ $F000
VARS    equ $F000
CURSOR  equ VARS
FRAMES  equ VARS+2
SEEN    equ VARS+3              ; every bit the picture's status has had
F_HIGH  equ VARS+4
F_LOW   equ VARS+5
F_VIDEO equ VARS+6
HEAD    equ VARS+7              ; where the next character goes in QUEUE
TAIL    equ VARS+8
QUEUE   equ $F100
ANSWER  equ $F300               ; what the adapter says, up to 255 bytes
VECTORS equ $F200

        org $0000
        di
        ld a,LOW_ROM
        out (CONTROL),a
        include "../common/ram8080.asm"
        ld sp,STACK
        ld a,b
        or c
        ld (F_HIGH),a
        call lowram
        ld a,c
        ld (F_LOW),a

; ---- the picture's memory ----
picture:
        ld hl,$4000
        call address
        ld hl,0
.fill:  ld a,l
        xor h
        out (VIDEO),a
        inc hl
        ld a,h
        cp $40
        jr nz,.fill
        ld hl,0
        call address
        ld c,0
.check: ex (sp),hl              ; time for the chip to fetch the byte
        ex (sp),hl
        in a,(VIDEO)
        xor l
        xor h
        jr z,.same
        ld c,1
.same:  inc hl
        ld a,h
        cp $40
        jr nz,.check
        ld a,c
        ld (F_VIDEO),a

        ld hl,$4000
        call address
        ld bc,$4000
.clear: ld a,0
        out (VIDEO),a
        dec bc
        ld a,b
        or c
        jr nz,.clear
        ld hl,$4000+NAMES       ; spaces
        call address
        ld bc,$0300
.space: ld a,32
        out (VIDEO),a
        dec bc
        ld a,b
        or c
        jr nz,.space
        ld hl,$4000+font_first*8
        call address
        ld hl,font
        ld bc,font_count*8
        call copy
        ld d,0                  ; a block for each colour: $80, $88 to $F8
.block: ld l,d                  ; its pattern is at $0400 + colour * 64
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld a,h
        add a,$44
        ld h,a
        call address
        ld b,8
.line:  ld a,$F0
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        djnz .line
        inc d
        ld a,d
        cp 16
        jr nz,.block
        ld hl,$4000+COLOURS
        call address
        ld b,16
.white: ld a,$F4
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        djnz .white
        ld b,16
        ld c,$0F
.pair:  ld a,c                  ; colour n on the left, 15 - n on the right
        out (VIDEO),a
        add a,$0F
        ld c,a
        ex (sp),hl
        ex (sp),hl
        djnz .pair
        ld hl,$4000+NAMES+23*32+8
        call address
        ld a,$80
.colour:
        out (VIDEO),a
        ex (sp),hl
        ex (sp),hl
        add a,8
        jr nz,.colour
        ld hl,$4000+SPRITES
        call address
        ld hl,sprites
        ld bc,sprites_end-sprites
        call copy
        ld hl,registers
        ld bc,16*256+VIDEOC
.register:
        ld a,(hl)
        out (c),a
        inc hl
        djnz .register

; ---- interrupts, whose vectors a 74348 makes ----
        ld hl,VECTORS
        ld b,8
.vector:
        ld (hl),lo(unwanted)
        inc hl
        ld (hl),hi(unwanted)
        inc hl
        djnz .vector
        ld hl,keyboard
        ld (VECTORS+4),hl
        ld hl,frame
        ld (VECTORS+6),hl
        ld a,hi(VECTORS)
        ld i,a
        im 2
        xor a
        ld (FRAMES),a
        ld (SEEN),a
        ld (HEAD),a
        ld (TAIL),a
        ld hl,0
        ld (CURSOR),hl
        ld b,3                  ; the 8251: three empty commands, a reset, then 8 bits and no parity
.empty: xor a
        out (KEYCTL),a
        ex (sp),hl
        ex (sp),hl
        djnz .empty
        ld a,$40
        out (KEYCTL),a
        ex (sp),hl
        ex (sp),hl
        ld a,$4E
        out (KEYCTL),a
        ex (sp),hl
        ex (sp),hl
        ld a,$37
        out (KEYCTL),a
        ld d,7                  ; the AY: port A out and port B in, tones only
        ld e,$78
        call sound
        ld d,14
        ld e,$30                ; the keyboard and the picture may interrupt
        call sound
        ei

        ld hl,t_title
        call print
        ld a,(F_HIGH)
        or a
        call verdict
        ld hl,t_low
        call print
        ld a,(F_LOW)
        or a
        call verdict
        ld hl,t_video
        call print
        ld a,(F_VIDEO)
        or a
        call verdict

        ld hl,t_loops
        call print
        ld hl,FRAMES
        ld a,(hl)
.sync:  cp (hl)
        jr z,.sync
        ld a,(hl)
        ld de,0
.loop:  inc de
        cp (hl)
        jr z,.loop
        ex de,hl
        call hex4
        ld hl,t_sprites
        call print
        ld a,(SEEN)
        call hex

; ---- the adapter ----
        di
        ld hl,t_adapter
        call print
        ld a,$83
        call ask
        call answers
        ld a,$82
        call ask
        call answers
        ld a,1
        call ask
        call answers
        ld hl,t_time
        call print
        ld hl,want_time
        call request
        ld a,$10
        call ask
        ld a,$06
        call ask
        call answers
        ld hl,t_program
        call print
        ld hl,want_program
        call request
        ld a,$10
        call ask
        ld a,$06
        call ask
        call answers
        ld d,14
        ld e,$30
        call sound
        ei

; ---- the floppy unit's card, and its controller's registers ----
        ld hl,t_disk
        call print
        in a,(DISKSEL)
        call hex
        ld a,$55
        out (DISK+1),a
        ld a,$AA
        out (DISK+2),a
        ld b,40
.wait:  djnz .wait
        in a,(DISK+1)
        cp $55
        jr nz,.bad
        in a,(DISK+2)
        cp $AA
.bad:   call verdict
        ld hl,t_paper           ; what a printer would get
.paper: ld a,(hl)
        or a
        jr z,.printed
        out (PRINTER),a
        ld a,0
        out (CONTROL),a
        ld a,4
        out (CONTROL),a
        inc hl
        jr .paper
.printed:

; ---- the sound ----
        ld hl,tune
.note:  ld d,(hl)
        inc hl
        ld a,d
        cp $FF
        jr z,.over
        cp $FE
        jr z,.hold
        ld e,(hl)
        inc hl
        call sound
        jr .note
.hold:  ld b,8
        call wait
        jr .note
.over:
        ld hl,t_done
        call print

; ---- the keyboard ----
show:   ld hl,HEAD
        ld a,(TAIL)
        cp (hl)
        jr z,show
        ld l,a
        ld h,hi(QUEUE)
        ld b,(hl)
        inc a
        ld (TAIL),a
        ld a,b
        call hex
        jr show

; ---- what it calls ----
; B frames
wait:   push hl
        ld hl,FRAMES
.next:  ld a,(hl)
.same:  cp (hl)
        jr z,.same
        djnz .next
        pop hl
        ret

; E to the AY's register D
sound:  ld a,d
        out (SELECT),a
        ld a,e
        out (SOUND),a
        ret

; HL to the VDP, with $4000 to write there
address:
        ld a,l
        out (VIDEOC),a
        ld a,h
        out (VIDEOC),a
        ret

copy:   ld a,(hl)
        out (VIDEO),a
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,copy
        ret

; A at the cursor, whether or not there are interrupts
putc:   push af
        push bc
        push hl
        ld b,a
        ld a,i
        push af
        di
        ld hl,(CURSOR)
        push hl
        ld a,h
        add a,$40+hi(NAMES)
        ld h,a
        call address
        ld a,b
        out (VIDEO),a
        pop hl
        inc hl
        ld (CURSOR),hl
        pop af
        jp po,.still            ; P/V is the interrupts' flag
        ei
.still: pop hl
        pop bc
        pop af
        ret

; A to the adapter, once there is room
ask:    push af
        ld d,14
        ld e,$40
        call sound
        ld a,15
        out (SELECT),a
.wait:  in a,(SOUND)
        rrca
        jr nc,.wait
        pop af
        out (NET),a
        ret

; the four bytes at HL that ask for a packet, with $84 before them, and what comes back
request:
        ld a,$84
        call ask
        push hl
        call answers
        pop hl
        ld b,4
.next:  ld a,(hl)
        inc hl
        call ask
        djnz .next

; what the adapter says until it is silent for a while
answers:
        ld d,14
        ld e,$80
        call sound
        ld a,15
        out (SELECT),a
        ld hl,ANSWER            ; they come faster than they can be shown
.first: ld bc,3000
.wait:  in a,(SOUND)
        rrca
        jr c,.there
        dec bc
        ld a,b
        or c
        jr nz,.wait
        ld b,l                  ; how many there were
        ld hl,ANSWER
        inc b
.show:  dec b
        ret z
        ld a,(hl)
        inc hl
        call hex
        jr .show
.there: in a,(NET)
        ld (hl),a
        inc l
        jr .first

frame:  push af
        push hl
        in a,(VIDEOC)
        ld hl,SEEN
        or (hl)
        ld (hl),a
        dec hl
        inc (hl)
        pop hl
        pop af
        ei
        reti

keyboard:
        push af
        push hl
        ld a,(HEAD)
        ld l,a
        ld h,hi(QUEUE)
        in a,(KEYS)
        ld (hl),a
        ld hl,HEAD
        inc (hl)
        pop hl
        pop af
        ei
        reti

unwanted:
        ei
        reti

; ---- what it says ----
; 32 to a line
t_title: db "NABU PC                         "
         db "RAM FROM 1000 ",0
t_low:   db "              RAM BEHIND THE ROM ",0
t_video: db "           PICTURE MEMORY ",0
t_loops: db "             LOOPS IN A FRAME ",0
t_sprites: db "           STATUS ",0
t_adapter: db "        ADAPTER ",0
t_time:  db "  TIME ",0
t_program: db "  PROGRAM 1 ",0
t_disk:  db "  DISK CARD ",0
t_done:  db "  DONE  KEYS ",0
t_paper: db "VITRINE",13,10,0

want_time: db 0,$FF,$FF,$7F
want_program: db 0,1,0,0

registers:
        db $00,$80, $E0,$81, hi(NAMES)/4,$82, $80,$83
        db $00,$84, $36,$85, $00,$86, $F4,$87

; five on one line, of which the first two touch, and the end
sprites: db 159,40,'A',8, 159,43,'B',10, 159,80,'C',11, 159,120,'D',2, 159,160,'E',13, 208
sprites_end:

; the AY's registers and what goes there; $FE holds it for eight frames
tune:   db 0,$FC, 1,1, 8,12, $FE, 8,0
        db 2,$C5, 3,1, 9,12, $FE, 9,0
        db 4,$94, 5,1, 10,12, $FE, 10,0
        db 6,9, 7,$47, 8,10, $FE, 8,0
        db 0,$FC, 7,$78, 11,0, 12,8, 13,14, 8,16, $FE, 8,0, $FF

        include "../common/lowram.asm"
        include "../common/text8080.asm"
        include "../common/font.asm"
