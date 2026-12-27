; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for NEC's PC-6001, PC-6001mkII, PC-6601 and the two SRs: 16K, which stands in for BASIC and the SR's
; system ROM alike. It tells the machines apart; tests the RAM, and the banks of ROM of the later ones; shows the characters and
; each graphics mode of the first model, of the mkII and of the SR; counts loops in a field with and without the picture taking the
; bus, and the timer's interrupts; asks the disk controller or the disk unit; plays the sound chip and the speech; and shows
; what the keyboard's processor sends, and the joysticks.
        cpu z80
CLUT    equ $40
PAGES   equ $60                 ; the SR's, eight to read and eight to write
DRIVES  equ $B1
WHICH   equ $B2
VRTC    equ $BC
SUB     equ $90                 ; the 8255 to the keyboard's processor
SOUND   equ $A0
SYSTEM  equ $B0                 ; bit 0 no timer, 1 and 2 the page shown
COLOURS equ $C0
VIDEO   equ $C1
OPTION  equ $C2
SRMODE  equ $C8                 ; bit 0 not the SR's own, 2 ten lines, 3 text
SRPAGE  equ $C9
SCROLL  equ $CA
MOTORS  equ $D6
FDC     equ $DC
FDCDATA equ $DD
UNIT    equ $D0
SPEECH  equ $E0
READLOW equ $F0
WRITES  equ $F2
DIVIDER equ $F6
AYPORTS equ 0
FIELD   equ 1
FAR_PORT equ READLOW
FAR_ROM equ $71
FAR_RUN equ $C800
VARS    equ $C400
KIND    equ VARS+8              ; 0 the first, 1 mkII, bit 1 the PC-6601, bit 2 an SR
CODE    equ VARS+9              ; what the keyboard sent, and that it did
NEW     equ VARS+10
STICK   equ VARS+11             ; what it says of its keys as a joystick, and that it did
STICKNEW equ VARS+12
STICK1  equ VARS+13
STICK2  equ VARS+14
FIELDS  equ VARS+15
CLOCK   equ VARS+16             ; six bytes: how many there are, then they
REPORT  equ $C500
STACK   equ $D000
SCREEN  equ $C200               ; the characters; their attributes begin 200 earlier
PITCH   equ 32
COLUMNS equ 32
ROWS    equ 16

        org 0
        di
        jp start
        align 256
vectors: dw ignore,key,ignore,tick,ignore,ignore,ignore,ignore,ignore,ignore,ignore,stick,ignore,calendar,ignore,field,ignore

start:  xor a
        ex af,af'               ; what the SR's lower RAM has to say
        in a,(PAGES)
        cp $F8
        jr nz,.boot
        ld a,$00                ; 32K in two windows at 4000
        ld ix,.half
.window:
        ld b,a
        out (PAGES+2),a
        out (PAGES+10),a
        add a,2
        out (PAGES+3),a
        out (PAGES+11),a
        ld a,b
        exx
        ld b,a
        exx
        ld d,$40
        ld c,$40
        jp ram_test
.half:  ex af,af'
        or e
        ex af,af'
        exx
        ld a,b
        exx
        add a,4
        cp 8
        jr nz,.window
        ld a,$0D                ; the older machine
        out (SRMODE),a
.boot:  ld a,$C0                ; the 8255's mode 2
        out (SUB+3),a
        ld a,$05                ; the characters aren't in the memory
        out (SUB+3),a
        ld a,$02
        out (VIDEO),a
        ld a,1
        out (SYSTEM),a
        ld d,$C0
        ld c,$40
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        push de
        ex af,af'
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,SCREEN
        ld de,SCREEN+1
        ld bc,$1FF
        ld (hl),' '
        ldir
        ld c,0                  ; which is it?
        in a,(READLOW)
        cp $71
        jr nz,.known
        inc c
        in a,(PAGES)
        cp $F8
        jr nz,.old
        set 2,c
.old:   in a,(WHICH)
        cp $FF
        jr z,.known
        and $0E
        jr z,.known
        set 1,c
.known: ld a,c
        ld (KIND),a

        ld hl,t_title
        call print
        ld a,(KIND)
        ld hl,names
        ld e,a
        ld d,0
        add hl,de
        ld l,(hl)
        ld h,names/256
        call print
        ld hl,t_ram
        call print
        pop af
        pop de
        or e
        call verdict
        ld a,' '
        call putc
        ld a,$55                ; writes go to the RAM everywhere
        out (WRITES),a
        ld d,$80
        ld c,$40
        ld ix,.upper
        jp ram_test
.upper: ld a,e                  ; a first model without the expansion has nothing here
        ld hl,KIND
        or a
        jr z,.there
        ld a,($8000)
        ld b,a
        cpl
        ld ($8000),a
        ld a,($8000)
        cp b
        ld a,2
        jr z,.there
        ld a,1
.there: call far_say
        ld a,(KIND)
        or a
        jr z,.counts
        ld a,' '
        call putc
        ld a,$DD
        ld d,0
        ld c,$80
        call far_test
        call far_say
        ld a,$50
        out (WRITES),a

        ld hl,t_banks           ; speech and kanji, which hold V, K and L here
        call print
        ld a,$21
        out (READLOW),a
        ld a,($4000)
        call putc
        ld a,$03
        out (OPTION),a
        ld a,($4000)
        push af
        ld a,$01
        out (OPTION),a
        ld a,($4000)
        call putc
        pop af
        call putc
        ld a,$02
        out (OPTION),a
        ld a,$71
        out (READLOW),a
.counts:
        ld a,$04                ; the characters come to 6000
        out (SUB+3),a
        ld a,($6000+16*'A'+1)
        push af
        ld a,$05
        out (SUB+3),a
        ld hl,t_letter
        call print
        pop af
        call hex

        ld hl,t_loops
        call print
        ld a,$02                ; the processor has the bus
        out (SUB+3),a
        call count_field
        ld a,','
        call putc
        ld a,$03                ; the picture takes it
        out (SUB+3),a
        call count_field
        ld a,$02
        out (SUB+3),a
        ld hl,t_timer
        call print
        ld a,vectors/256
        ld i,a
        im 2
        ld a,3
        out (DIVIDER),a
        xor a
        ld (TICKS),a
        out (SYSTEM),a
        ei
        ld b,16
        call wait
        ld a,(TICKS)
        call hex

        ld hl,t_disk
        call print
        ld a,(KIND)
        bit 1,a
        jr z,.unit
        xor a
        out (DRIVES),a
        out (MOTORS),a
        call fdc_test
        ld a,$FF
        out (MOTORS),a
        jr .calendar
.unit:  bit 2,a
        jr z,.nodisk
        ld a,4
        out (DRIVES),a
        call unit_test
        jr .calendar
.nodisk:
        ld hl,t_none
        call print
.calendar:
        ld a,(KIND)
        cp 7
        jr nz,.pictures
        ld hl,t_calendar
        call print
        xor a
        ld (CLOCK),a
        ld a,$32
        out (SUB),a
        ld b,4
        call wait
        ld hl,CLOCK
        ld b,6
.byte:  ld a,(hl)
        inc hl
        call hex
        djnz .byte

.pictures:
        call first
        ld a,(KIND)
        or a
        call nz,second
        ld a,(KIND)
        bit 2,a
        call nz,third
        call letters
        ld hl,t_sound
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld a,(KIND)
        bit 2,a
        ld hl,fm_song
        call nz,ay_play
        ld a,(KIND)
        or a
        call nz,speak
        ld hl,t_done
        call print
        ld hl,$FFFF
        ld (STICK1),hl
        ld a,6                  ; the keyboard's processor is asked for its joystick once
        out (SUB),a
look:   ld hl,NEW
        ld a,(hl)
        or a
        jr z,.asked
        ld (hl),0
        ld a,(CODE)
        call hex
.asked: ld hl,STICKNEW
        ld a,(hl)
        or a
        jr z,.sticks
        ld (hl),0
        ld a,'*'
        call putc
        ld a,(STICK)
        call hex
.sticks:
        ld hl,STICK1
        ld a,$40
        call .stick
        inc hl
        xor a
        call .stick
        jr look
.stick: ld e,15
        call ay_write
        ld e,14
        call ay_read
        and $3F
        cp (hl)
        ret z
        ld (hl),a
        push af
        ld a,'/'
        call putc
        pop af
        jp hex

; ---- interrupts ----
key:    push af
        in a,(SUB)
        ld (CODE),a
        ld a,1
        ld (NEW),a
        pop af
        ei
        ret
stick:  push af
        in a,(SUB)
        ld (STICK),a
        ld a,1
        ld (STICKNEW),a
        pop af
        ei
        ret
calendar:                       ; five bytes follow each other
        push af
        push bc
        push hl
        ld hl,CLOCK
        ld (hl),5
        ld b,5
.byte:  inc hl
        in a,(SUB)
        ld (hl),a
        djnz .byte
        pop hl
        pop bc
        pop af
        ei
        ret
field:  push hl
        ld hl,FIELDS
        inc (hl)
        pop hl
        ei
        ret
ignore: push af
        in a,(SUB)
        pop af
        ei
        ret

; ---- time, by bit 7 of the first joystick's port, high while the picture isn't drawn ----
wait:   ld a,14                 ; B fields
        out (SOUND),a
.high:  in a,(SOUND+2)
        rlca
        jr c,.high
.low:   in a,(SOUND+2)
        rlca
        jr nc,.low
        djnz .high
        ret
count_field:
        ld b,2
        call wait
        ld hl,0
.high:  inc hl
        in a,(SOUND+2)
        rlca
        jr c,.high
.low:   inc hl
        in a,(SOUND+2)
        rlca
        jr nc,.low
        jp hex16
pause:  push af
        push bc
        ld b,8
        call wait
        pop bc
        pop af
        ret

; ---- the sound ----
ay_write:
        push af
        ld a,e
        out (SOUND),a
        pop af
        out (SOUND+1),a
        ret
ay_read:
        ld a,e
        out (SOUND),a
        in a,(SOUND+2)
        ret
; Twelve frames of 20 ms for the speech: pulses, with formants that move, and then noise
speak:  ld hl,t_speech
        call print
        in a,(SPEECH)
        call hex
        ld a,4
        out (SPEECH+2),a
        ld a,$FE
        out (SPEECH+3),a
        ld b,2
.time:  push bc
        ld hl,.frames
        ld b,7*12
.byte:  ld de,0
.ready: in a,(SPEECH)           ; bit 7 busy, bit 6 wants a byte
        and $C0
        cp $C0
        jr z,.send
        dec de
        ld a,d
        or e
        jr nz,.ready
.send:  ld a,(hl)
        inc hl
        out (SPEECH),a
        push hl
        pop hl
        djnz .byte
        pop bc
        djnz .time
        xor a                   ; no more of them
        out (SPEECH),a
        ld a,' '
        call putc
        in a,(SPEECH)
        call hex
        ld a,$FF
        out (SPEECH+3),a
        ret
.frames:
        db $09,$08,$10,$F8,$00,$00,$80, $09,$08,$10,$F8,$00,$00,$C0, $09,$00,$08,$00,$08,$00,$C1, $09,$F8,$F0,$08,$00,$00,$C1
        db $09,$F8,$F0,$08,$00,$00,$E0, $09,$10,$00,$F8,$F8,$00,$E7, $09,$F0,$08,$00,$08,$00,$C7, $09,$F8,$F8,$08,$00,$00,$80
        db $08,$08,$00,$08,$00,$00,$80, $08,$00,$08,$F8,$00,$00,$A0, $08,$F0,$F0,$00,$00,$00,$60, $08,$00,$F8,$F0,$00,$00,$00

; ---- the picture of the first model ----
; The modes of its graphics, from E000: a cell's attribute chooses for itself
first:  ld a,2
        out (SYSTEM),a
        ld hl,$E200
.fill:  ld a,h                  ; 6K that differ everywhere
        add a,l
        rlca
        xor h
        ld (hl),a
        inc hl
        ld a,h
        cp $FA
        jr nz,.fill
        ld b,16
.mode:  ld a,b                  ; three bits for the mode and one for the colours, and the other half of the cells isn't graphics
        dec a
        rlca
        ld c,a
        and $1C
        bit 4,c
        jr z,.colour
        or 2
.colour:
        bit 1,c
        jr z,.set
        xor $02
.set:   or $80
        ld hl,$E000
.cell:  ld (hl),a
        inc hl
        bit 1,h
        jr z,.cell
        push bc
        ld b,4
        call wait
        pop bc
        djnz .mode
        ld hl,$E000             ; and blocks, characters and everything at once, each attribute 16 times
.mixed: ld a,l
        rrca
        rrca
        rrca
        rrca
        and $0F
        ld c,a
        ld a,h
        rlca
        rlca
        rlca
        rlca
        and $10
        or c
        rlca
        rlca
        rlca
        or c
        ld (hl),a
        inc hl
        bit 1,h
        jr z,.mixed
        ld b,16
        call wait
        xor a
        out (SYSTEM),a
        ret
; The last seven rows of the text's page: the characters, with colours and inverted, and blocks
letters:
        ld hl,SCREEN+32*13
        ld a,32
.letter:
        ld (hl),a
        inc hl
        inc a
        cp 128
        jr nz,.letter
        ld hl,SCREEN-$200+32*13
        ld b,96
.attribute:
        ld a,b
        rrca
        rrca
        rrca
        rrca
        and 3
        bit 3,b
        jr z,.plain
        or $40
.plain: ld (hl),a
        inc hl
        djnz .attribute
        ret

; ---- the mkII's ----
second: ld a,1
        out (SYSTEM),a
        ld hl,$8000             ; 40 columns: attributes, and the characters 400 later
.cell:  ld (hl),l
        set 2,h
        ld a,l
        rrca
        rrca
        rrca
        and $1F
        add a,$40
        ld (hl),a
        res 2,h
        inc hl
        bit 2,h
        jr z,.cell
        ld a,$04
        out (VIDEO),a
        xor a
        out (COLOURS),a
        call pause
        ld a,2
        out (COLOURS),a
        call pause
        ld hl,$8000             ; 320 dots, then 160, two planes 2000 apart
.dots:  ld a,l
        and h
        ld (hl),a
        set 5,h
        ld a,l
        rlca
        rlca
        xor h
        ld (hl),a
        res 5,h
        inc hl
        ld a,h
        cp $A0
        jr nz,.dots
        ld b,4
.bank:  ld a,b
        dec a
        out (COLOURS),a
        xor a
        out (VIDEO),a
        call pause
        djnz .bank
        ld a,8
        out (VIDEO),a
        call pause
        ld a,2
        out (VIDEO),a
        xor a
        out (SYSTEM),a
        ret

; ---- the SR's ----
third:  xor a
        ld (FIELDS),a
        ld a,30
        out (VRTC),a
        ld a,127
        out (DIVIDER),a
        ld a,8                  ; the text at 8000: a character and its attribute
        out (SRPAGE),a
        ld hl,$8000
        ld c,0
.cell:  ld a,c
        and $3F
        add a,$20
        ld (hl),a
        inc hl
        ld a,c
        rrca
        rrca
        and $7F
        ld (hl),a
        inc c
        inc hl
        bit 4,h
        jr z,.cell
        xor a                   ; 80 columns, and lines of eight and of ten
        out (VIDEO),a
        ld a,$08
        out (SRMODE),a
        call pause
        ld a,$0C
        out (SRMODE),a
        call pause
        ld a,2                  ; 40 columns
        out (VIDEO),a
        call pause
        ld bc,$0400+CLUT        ; four of its colours others
.clut:  ld a,b
        add a,8
        out (c),a
        inc c
        djnz .clut
        call pause
        ld a,(FIELDS)
        push af

        xor a                   ; dots: a window on the bitmap comes to 0000 of the RAM's pages, here at 4000
        out (SRMODE),a
        out (PAGES+10),a
        ld (FIELDS),a
        out ($CE),a
        ld b,0
.sixteen:
        ld a,b                  ; which sixteen lines
        out ($CF),a
        ld hl,$4000
.dot:   ld a,h                  ; every line has 320 dots
        rrca
        ld a,l
        rra
        rrca
        rrca
        and $0F
        xor b
        ld (hl),a
        inc hl
        ld a,h
        cp $54
        jr nz,.dot
        inc b
        ld a,b
        cp 13
        jr nz,.sixteen
        ld a,4
        out (VIDEO),a
        call pause
        ld b,40                 ; it moves
.scroll:
        ld a,b
        out (SCROLL),a
        out (SCROLL+2),a
        push bc
        ld b,1
        call wait
        pop bc
        djnz .scroll
        xor a                   ; 640
        out (SCROLL),a
        out (SCROLL+2),a
        out (VIDEO),a
        call pause
        ld a,$C0
        out (PAGES+10),a
        xor a
        out (VRTC),a
        ld a,2
        out (VIDEO),a
        ld a,$0D
        out (SRMODE),a
        ld a,3
        out (DIVIDER),a
        ld hl,t_fields
        call print
        pop af
        jp hex

cell:   ld (hl),a
        ret

        align 256
names:  db n0-names,n1-names,n2-names,n3-names,n4-names,n5-names,n6-names,n7-names
n0:
n2:
n4:
n6:     db "PC-6001",0
n1:     db "PC-6001MKII",0
n3:     db "PC-6601",0
n5:     db "PC-6001MKIISR",0
n7:     db "PC-6601SR",0
t_title: db "VITRINE TESTS THE ",0
t_ram:  db 13,"RAM ",0
t_banks: db 13,"BANKS ",0
t_letter: db 13,"LETTER ",0
t_loops: db 13,"LOOPS ",0
t_timer: db 13,"TIMER ",0
t_disk: db 13,"DISK ",0
t_calendar: db 13,"CALENDAR ",0
t_fields: db 13,"FIELDS ",0
t_sound: db 13,"SOUND ",0
t_speech: db 13,"SPEECH ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_upd765.asm"
        include "../common/z80_unit.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_fm.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
        ds $3C00-$,$FF
        ds $100,'V'             ; what the speech's and kanji's ROMs are filled with
        ds $100,'K'
        ds $100,'L'
