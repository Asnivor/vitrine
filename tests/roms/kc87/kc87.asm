; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Robotron Z 9001, KC 85/1 and KC 87: 4K in the operating system's place, and the characters,
; which are the BASIC's and the boot module's ROMs too. It tests the RAM there is and the 64K module's banks, the screen's and
; the colour card's memory, says which ROMs there are at &C000 and whether the boot module goes away when it is told to,
; counts loops between two interrupts of the CTC's, in the RAM and with the screen's memory, whose reads wait for the beam;
; shows every character in every colour, twenty rows and the borders, the graphics boards' pictures and the characters'
; board; plays the beeper, moves the plotter, asks the disk controller; and then shows every key and both sticks.
        cpu z80
CTC     equ $80
PORTA   equ $88                 ; bit 2 twenty rows, 3 to 5 the border, 6 the lamp, 7 the beeper
USER    equ $89
COLUMNS equ $90                 ; the keyboard's, and its rows
ROWS    equ $91
FDC     equ $98
FDCDATA equ $99
FDCEXTRA equ $A0
DOTMODE equ $B8                 ; bit 3 a picture in dots
DOTLOW  equ $B9
DOTDATA equ $BA
FONTSET equ $BB
VARS    equ $0100
COLUMN  equ VARS+8
BANKED  equ VARS+9              ; not 0: the 64K module
key_wanted equ VARS+32
REPORT  equ $0140
STACK   equ $0800
MODULE  equ $C000
COLOURS equ $E800
SCREEN  equ $EC00
MODULE_OFF equ $F800
MODULE_ON equ $FC00
KEYLINES equ 8

        org $F000               ; and at 0 until it is first used here
        jp .here
.here:  di
        ld a,(SCREEN)
        ld de,$0040             ; 16K, 32K or 48K
        ld hl,$4000
.more:  ld (hl),$5A
        ld a,(hl)
        cp $5A
        jr nz,.sized
        ld a,h
        add a,$40
        ld h,a
        ld e,a
        cp $C0
        jr nz,.more
.sized: ld c,e
        ld a,e
        exx
        ld d,a
        exx
        ld ix,.main
        jp ram_test
.main:  ld sp,STACK
        ld a,e
        exx
        ld e,a
        push de                 ; pages, faults
        ld d,SCREEN>>8
        ld c,4
        call test_ram
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,wanted
        ld de,key_wanted
        ld bc,KEYLINES
        ldir

        ld a,$CF                ; the ports: A's pins all go out, the user port too
        out (PORTA+2),a
        xor a
        out (PORTA+2),a
        out (PORTA),a
        ld a,$CF
        out (USER+2),a
        xor a
        out (USER+2),a
        ld a,$CF                ; the keyboard's columns come in, its rows go out
        out (COLUMNS+2),a
        ld a,$FF
        out (COLUMNS+2),a
        ld a,$CF
        out (ROWS+2),a
        xor a
        out (ROWS+2),a

        ld a,VECTORS>>8
        ld i,a
        im 2
        ld a,VECTORS&255
        out (CTC),a
        ld a,$27                ; channel 2: the processor's clock by 256, by 96
        out (CTC+2),a
        ld a,96
        out (CTC+2),a
        ld a,$C7                ; channel 3 counts it, by 2, and interrupts
        out (CTC+3),a
        ld a,2
        out (CTC+3),a

        ld hl,SCREEN
        ld (CURSOR),hl
        ld bc,$0400
.clear: ld (hl),' '
        inc hl
        dec c
        jr nz,.clear
        djnz .clear
        ei
        ld hl,t_title
        call print
        pop bc
        pop de
        push bc
        ld a,d
        call hex
        ld hl,t_pages
        call print
        ld a,e
        or a
        call verdict
        ld hl,t_screen
        call print
        pop de
        ld a,e
        or a
        call verdict
        call colours_test
        call banks_test
        call modules_test

        ld hl,t_loops
        call print
        ld hl,VARS+10
        call count
        ld hl,t_waits
        call print
        ld hl,SCREEN
        call count

        ld hl,t_disk
        call print
        in a,(FDC)
        cp $80
        ld hl,t_none
        jr nz,.nodisk
        ld a,1                  ; the first motor
        out (FDCEXTRA),a
        call fdc_test
        xor a
        out (FDCEXTRA),a
        jr .disked
.nodisk: call print
.disked:
        ld hl,SCREEN+9*40       ; every character, in every colour
        ld de,COLOURS+9*40
        xor a
.all:   ld (hl),a
        ld (de),a
        inc hl
        inc de
        inc a
        jr nz,.all
        call soft_characters
        out (FONTSET),a         ; the other set, where there is one
        ld b,8
        call wait
        out (FONTSET),a

        ld c,$04                ; twenty rows, all the borders
.border: ld a,c
        out (PORTA),a
        ld b,4
        call wait
        ld a,c
        add a,8
        ld c,a
        cp $44
        jr nz,.border
        ld a,$50                ; the lamp, green around
        out (PORTA),a

        ld b,6                  ; where the plotter's pen goes
        ld hl,strokes
.stroke: ld c,(hl)
        inc hl
        ld d,50
.step:  ld a,c
        out (USER),a
        or 4
        out (USER),a
        dec d
        jr nz,.step
        djnz .stroke
        xor a
        out (USER),a

        ld hl,t_sound
        call print
        ld hl,tones
        ld c,5
.tone:  ld a,(hl)
        inc hl
        out (CTC),a
        ld a,(hl)
        inc hl
        out (CTC),a
        ld a,$90
        out (PORTA),a
        ld b,9
        call wait
        dec c
        jr nz,.tone
        ld a,$03
        out (CTC),a
        ld a,$10
        out (PORTA),a

        call krt_picture
        call board_picture
        ld hl,t_done
        call print
.look:  call keys_look
        jr .look

test_ram:                       ; as ram_test, with a stack
        ld ix,.back
        jp ram_test
.back:  ret

; How often a loop that reads (HL) goes round between two interrupts
count:  push hl
        pop ix
        ld hl,TICKS
        ld a,(hl)
.sync:  cp (hl)
        jr z,.sync
        ld a,(hl)
        ld de,0
.loop:  inc de
        ld b,(ix+0)
        cp (hl)
        jr z,.loop
        ex de,hl
        jp hex16

colours_test:
        ld hl,t_colours
        call print
        di
        ld hl,COLOURS
        ld a,$25
        ld (hl),a
        cp (hl)
        jr nz,.none
        ld d,COLOURS>>8         ; (its last addresses are the characters' board's switches)
        ld c,3
        call test_ram
        ld hl,COLOURS
        ld bc,960
.fill:  ld (hl),$70
        inc hl
        dec bc
        ld a,b
        or c
        jr nz,.fill
        ei
        ld a,e
        or a
        jp verdict
.none:  ei
        ld hl,t_none
        jp print

; The 64K module: a second bank at &4000 (port 5, and 4 for the first), and RAM from &C000 (7, and 6 for the ROMs).
banks_test:
        ld hl,t_banks
        call print
        di
        out (4),a
        ld a,$33
        ld ($4000),a
        out (5),a
        ld a,$CC
        ld ($4000),a
        out (4),a
        ld a,($4000)
        cp $33
        ld hl,t_none
        jr nz,.none
        out (5),a
        ld d,$40
        ld c,$40
        call test_ram
        out (4),a
        ld a,($4000)            ; still there?
        cp $33
        jr z,.kept
        ld e,1
.kept:  ld b,e
        push bc
        out (7),a
        ld d,$C0
        ld c,$28
        call test_ram
        out (6),a
        pop bc
        ei
        ld a,e
        or b
        jp verdict
.none:  ei
        jp print

; What is at &C000: nothing, the BASIC or a module, and whether a module goes away and comes back.
modules_test:
        ld hl,t_rom
        call print
        ld (MODULE_ON),a
        ld hl,MODULE
        call .which
        ld (MODULE_OFF),a
        call .which
        ld (MODULE_ON),a
        ld a,($E7FF)
        jp hex
.which: ld a,(MODULE+$20)       ; (a different part of the characters in each)
        call hex
        ld a,' '
        jp putc

; The board with RAM for the upper half's characters: they get an edge.
soft_characters:
        ld a,(COLOURS+$3FC)
        ld ($EBFC),a            ; now the RAM is where the colours are
        ld hl,COLOURS
        ld a,$C3
        ld (hl),a
        cp (hl)
        ret nz                  ; neither
        ld ($EBFF),a            ; and now the colours
        cp (hl)
        ld (hl),$70
        ret z
        ld ($EBFC),a
        ld hl,COLOURS
        ld c,128
.one:   ld (hl),$FF
        inc hl
        ld b,6
        ld a,c
.line:  ld (hl),a
        inc hl
        rrca
        djnz .line
        ld (hl),$81
        inc hl
        dec c
        jr nz,.one
        ld ($EBFE),a
        ld hl,t_soft
        jp print

; The board that hobbyists built: eight banks of the screen, one for each line of a row.
krt_picture:
        ld a,$08
        out (DOTMODE),a
        ld hl,SCREEN+24*40      ; (behind the text)
        ld a,$A7
        ld (hl),a
        ld a,$09
        out (DOTMODE),a
        ld a,(hl)
        ld (hl),$58
        ld b,a
        ld a,$08
        out (DOTMODE),a
        ld a,(hl)
        cp $A7
        jr nz,.not
        ld a,b
        cp $A7
        jr z,.not
        ld c,$08
.bank:  ld a,c
        out (DOTMODE),a
        ld hl,SCREEN
        ld de,960
.byte:  ld a,l
        add a,c
        rrca
        xor h
        ld (hl),a
        inc hl
        dec de
        ld a,d
        or e
        jr nz,.byte
        inc c
        ld a,c
        cp $10
        jr nz,.bank
        ld b,12
        call wait
        xor a
        out (DOTMODE),a
        ld hl,t_krt
        jp print
.not:   xor a
        out (DOTMODE),a
        ret

; Robotron's own: 256 x 192 through three ports.
board_picture:
        ld c,DOTDATA
        ld b,0
        xor a
        out (DOTLOW),a
        ld a,$96
        out (c),a
        ld a,1
        out (DOTLOW),a
        ld a,$69
        out (c),a
        xor a
        out (DOTLOW),a
        in a,(c)
        cp $96
        ret nz
        ld a,$38+$08            ; yellow on black, a black border
        out (DOTMODE),a
        ld b,0                  ; pages: the high half of the address
.page:  ld l,0
.byte:  ld a,l
        out (DOTLOW),a
        rrca
        rrca
        rrca
        xor b
        add a,l
        out (c),a
        inc l
        jr nz,.byte
        inc b
        ld a,b
        cp $18
        jr nz,.page
        ld a,$C9                ; in other colours, with the border
        ld b,12
        call wait
        out (DOTMODE),a
        ld b,12
        call wait
        xor a
        out (DOTMODE),a
        ld hl,t_board
        jp print

tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        pop hl
        pop af
        ei
        reti

; ---- the screen ----
putscr: push hl
        push de
        ld hl,(CURSOR)
        cp 13
        jr z,.new
        ld (hl),a
        inc hl
        ld a,(COLUMN)
        inc a
        cp 40
        jr nz,.put
        xor a
        jr .put
.new:   ld a,(COLUMN)
        ld e,a
        ld a,40
        sub e
        ld e,a
        ld d,0
        add hl,de
        xor a
.put:   ld (COLUMN),a
        ld (CURSOR),hl
        pop de
        pop hl
        ret

; ---- the keys ----
read_line:
        push bc
        ld b,c
        inc b
        ld a,$7F
.bit:   rlca
        djnz .bit
        out (ROWS),a
        in a,(COLUMNS)
        cpl
        pop bc
        ret

at_line:
        ld a,c                  ; four to a row
        and 3
        ld l,a
        add a,a
        add a,a
        add a,a
        add a,l
        ld l,a
        ld h,0
        ld de,SCREEN+19*40
        add hl,de
        ld a,c
        rrca
        rrca
        and 3
        ld de,40
        jr z,.done
.down:  add hl,de
        dec a
        jr nz,.down
.done:  ld (CURSOR),hl
        ret

        include ../common/z80_ram_test.asm
        include ../common/z80_report.asm
        include ../common/z80_wait.asm
        include ../common/z80_upd765.asm

        align 8
VECTORS: dw tick,tick,tick,tick
wanted: db $FF,$FF,$FF,$FF,$FF,$7F,$FF,$7F
strokes: db $80,$81,$82,$83,$02,$00     ; the pen down and round, then away
tones:  db $07,150,$07,100,$07,60,$27,20,$27,10

t_title: db "VITRINE TEST ROM - ROBOTRON KC 87",13,0
t_pages: db " PAGES OF RAM ",0
t_screen: db ", SCREEN ",0
t_colours: db 13,"COLOURS ",0
t_banks: db 13,"BANKS ",0
t_rom:  db 13,"ROMS ",0
t_loops: db 13,"LOOPS A TICK ",0
t_waits: db ", ON THE SCREEN ",0
t_disk: db 13,"DISK ",0
t_none: db "NONE",0
t_soft: db 13,"CHARACTERS IN RAM",0
t_sound: db 13,"SOUND",0
t_krt:  db ", KRT",0
t_board: db ", GRAPHICS BOARD",0
t_done: db ", DONE",0
        org $FFFF
        db 0
