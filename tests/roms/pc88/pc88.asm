; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for NEC's PC-8001s and PC-8801s: 32K, which stands in for N-BASIC and N88-BASIC, with pages at its end
; that the other banks are filled with. It tells the machines apart; tests the RAM, that beneath the ROM, the text's, the
; graphics' and the four banks more, the window at 8000 and the SR's logic for three planes; reads the calendar and the kanji;
; counts loops in a field and the clock's interrupts; asks the disk unit; shows the text's attributes and each mode of the
; graphics; plays the beeper, or the YM2203 or YM2608; and shows every key and the joystick (as lines 0 and 1 again).
        cpu z80
CALENDAR equ $10
MODE    equ $30                 ; bit 0: 80 columns
SHOWS   equ $31                 ; bit 0 200 lines, 1 RAM below, 2 N-BASIC's ROM, 3 graphics, 4 in colour
MISC    equ $32                 ; 0 and 1 the bank at 6000, 4 main RAM and not the text's, 5 analogue, 6 the logic, 7 no sound interrupt
LOGIC   equ $34
LOGICON equ $35
SYSTEM  equ $40                 ; 1 and 2 the calendar's, 5 the beeper
OPN     equ $44
CRTC    equ $50
MASK    equ $53
PALETTE equ $54
PLANE   equ $5C                 ; and 5F none
DMA     equ $60
SPEED   equ $6E
WINDOW  equ $70
BANKS   equ $71
EXTRA   equ $E2                 ; bit 0 reads the bank E3, and 4 writes it
LEVEL   equ $E4
INTERRUPTS equ $E6              ; bit 0 the clock's, 1 the field's
KANJI   equ $E8
UNIT    equ $FC
AYPORTS equ 0
FIELD   equ 1
FAR_PORT equ SHOWS
FAR_ROM equ $31
FAR_RUN equ $9000
VARS    equ $8400               ; the PC-8001mkII has its graphics here for a moment, and the PC-8801s from C000
KIND    equ VARS+8              ; 0 PC-8001, 1 its mkII, 2 PC-8801, 3 with the SR's sound, 4 with the YM2608
CLOCKS  equ VARS+9
KEPT    equ VARS+10             ; the kind, while the graphics are drawn
HELD    equ VARS+32
REPORT  equ $8500
STACK   equ $9000
SCREEN  equ $F300
PITCH   equ 120                 ; 80 characters and 20 attributes with their columns
COLUMNS equ 80
ROWS    equ 13
LINES   equ 18

        org 0
        di
        jp start
        align 256
vectors: dw ignore,tick,clock,ignore,ignore,ignore,ignore,ignore

start:  xor a
        out (INTERRUPTS),a
        ld a,$80
        out (MISC),a
        ld d,$80
        ld c,$80
        ld ix,.main
        jp ram_test
.main:  ld a,e
        exx
        ld e,a
        ld d,0
        ld c,PLANE
        exx
        in a,(SHOWS)
        inc a
        jr z,.graphics
        ld a,$90                ; the main RAM beneath the text's
        out (MISC),a
        ld d,$F0
        ld c,$10
        ld ix,.beneath
        jp ram_test
.beneath:
        ld a,$80
        out (MISC),a
        ld a,e
        exx
        or e
        ld e,a
        exx
.graphics:
        exx                     ; a plane
        out (c),a
        exx
        in a,(SHOWS)
        inc a
        ld d,$80
        jr z,.where
        ld d,$C0
.where: ld c,$40
        ld ix,.plane
        jp ram_test
.plane: ld a,e
        exx
        or d
        ld d,a
        inc c
        ld a,c
        cp PLANE+3
        out (c),a               ; none, in the end
        exx
        jr nz,.graphics

        ld sp,STACK
        exx
        push de
        exx
        ld hl,REPORT
        ld (RPTR),hl
        in a,(SHOWS)            ; which is it?
        inc a
        jr nz,.pc88
        out (PLANE),a
        ld hl,$8300
        ld (hl),$5A
        out (PLANE+3),a
        ld a,(hl)
        cp $5A
        ld (hl),0
        ld c,0
        jr z,.known
        inc c
        jr .known
.pc88:  ld c,2
        xor a
        out (OPN),a
        ld a,$5A
        out (OPN+1),a
        ex (sp),hl
        ex (sp),hl
        in a,(OPN+1)
        cp $5A
        jr nz,.known
        inc c
        in a,(SPEED)
        inc a
        jr z,.known
        inc c
.known: ld a,c
        ld (KIND),a
        call screen

        ld hl,t_title
        call print
        ld a,(KIND)
        ld l,a
        ld h,names/256
        ld l,(hl)
        call print
        in a,(SYSTEM)           ; which of the monitors
        and 2
        ld a,(KIND)
        jr nz,.low
        cp 2
        ld hl,t_high
        call nc,print
.low:   ld a,(KIND)
        cp 4
        jr c,.slow
        in a,(SPEED)
        rlca
        ld hl,t_fast
        call nc,print
.slow:  ld hl,t_ram
        call print
        pop de
        push de
        ld a,e
        or a
        call verdict
        ld hl,t_graphics
        call print
        pop de
        ld a,(KIND)
        or a
        jr z,.none
        ld a,d
        or a
        call verdict
        jr .low32
.none:  ld hl,t_none
        call print
.low32: ld hl,t_beneath
        call print
        ld a,$33
        ld d,0
        ld c,$80
        call far_test
        call far_say
        ld a,(KIND)
        cp 2
        jp c,.counts

        ld hl,t_extra
        call print
        call extra
        call far_say
        ld hl,t_banks           ; pages that say which ROM they are in
        call print
        ld a,($7F00)
        call putc
        ld a,$35
        out (SHOWS),a
        ld a,($7F00)
        call putc
        ld a,$31
        out (SHOWS),a
        xor a
        out (BANKS),a
        ld b,4
        ld c,$80
.bank:  ld a,c
        out (MISC),a
        ld a,($7F00)
        call putc
        inc c
        djnz .bank
        ld a,$FF
        out (BANKS),a
        ld a,$80
        out (MISC),a
        ld hl,t_window
        call print
        ld a,$5A
        ld (REPORT+$1234),a
        ld a,(REPORT+$1234)/256
        out (WINDOW),a
        ld a,($8034)
        cp $5A
        jr nz,.windowed
        out ($78),a             ; the next page
        ld ($8035),a
        ld a,(REPORT+$1335)
        cp $5A
.windowed:
        push af
        ld a,$80
        out (WINDOW),a
        pop af
        call verdict
        ld a,(KIND)
        cp 3
        jr c,.kanji
        ld hl,t_logic
        call print
        call logic
        call verdict
.kanji: ld hl,t_kanji
        call print
        ld c,KANJI
        call .word
        ld c,KANJI+4
        call .word
.counts:
        ld hl,t_calendar
        call print
        call calendar
        ld hl,t_loops
        call print
        ld a,vectors/256
        ld i,a
        im 2
        ld a,8
        out (LEVEL),a
        ld a,2
        out (INTERRUPTS),a
        ei
        call count_loops
        ld a,3
        out (INTERRUPTS),a
        ld hl,t_clock
        call print
        ld b,1
        call wait
        xor a
        ld (CLOCKS),a
        ld b,16
        call wait
        ld a,(CLOCKS)
        push af
        ld a,2
        out (INTERRUPTS),a
        pop af
        call hex
        ld hl,t_disk
        call print
        ld a,(KIND)
        or a
        jr nz,.unit
        ld hl,t_none
        call print
        jr .show
.unit:  call unit_test
.show:  call pictures

        ld hl,t_sound
        call print
        ld a,(KIND)
        cp 3
        jr c,.beeper
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,fm_song
        call ay_play
        ld a,(KIND)
        cp 4
        jr c,.beeper
        ld hl,.drums            ; the YM2608's own rhythm, from its ROM
        call ay_play
.beeper:
        ld a,$20
        out (SYSTEM),a
        call pause
        xor a
        out (SYSTEM),a
        ld a,(KIND)             ; the PC-8801's speaker by itself
        cp 2
        jr c,.done
        ld c,40
.pitch: ld d,150
.click: ld a,d
        rrca
        and $80
        out (SYSTEM),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,60
        ld c,a
        jr nc,.pitch
.done:  ld hl,t_done
        call print
        jp matrix
.drums: db $11,$30, $18,$DF, $19,$9F, $1A,$5F, $1B,$DF, $1C,$DF, $1D,$DF, $10,$01, $FE,10, $10,$3E, $FE,10, $10,$BF, $FF
.word:  ld a,$88                ; the word 0888 is in its characters
        out (c),a
        inc c
        ld a,$08
        out (c),a
        in a,(c)
        call hex
        dec c
        in a,(c)
        jp hex

; ---- interrupts and time ----
clock:  push hl
        ld hl,CLOCKS
        inc (hl)
        pop hl
ignore: push af
        ld a,8
        out (LEVEL),a
        pop af
        ei
        ret
wait:   push af                 ; B fields, in place of z80_wait.asm's: other interrupts don't count
        push hl
.field: ld hl,TICKS
        ld a,(hl)
.tick:  halt
        cp (hl)
        jr z,.tick
        djnz .field
        pop hl
        pop af
        ret
pause:  push af
        push bc
        ld b,8
        call wait
        pop bc
        pop af
        ret

ay_write:
        push af
        ld a,e
        out (OPN),a
        pop af
        out (OPN+1),a
        push af
        pop af
        ret
ay_read:
        ld a,e
        out (OPN),a
        in a,(OPN+1)
        ret

readline:
        push bc
        ld a,c
        sub 16
        jr nc,.joystick
        in a,(c)
        pop bc
        ret
.joystick:
        add a,14                ; directions, buttons
        ld e,a
        ld a,(KIND)
        cp 3
        ld a,$FF
        call nc,ay_read
        pop bc
        ret
cell:   ld (hl),a
        ret

; ---- memory ----
; The four banks: written from here, and a seventh of it read from RAM; A for far_say
extra:  ld hl,.code
        ld de,FAR_RUN
        ld bc,.end-.code
        ldir
        ld c,0
.write: ld a,c
        out (EXTRA+1),a
        ld a,$10
        out (EXTRA),a
        ld hl,0
.fill:  ld a,h
        rlca
        xor l
        xor c
        ld (hl),a
        inc hl
        bit 7,h
        jr z,.fill
        inc c
        bit 2,c
        jr z,.write
        ld d,0
.read:  dec c
        ld a,c
        out (EXTRA+1),a
        ld hl,0
        call FAR_RUN
        ld a,c
        or a
        jr nz,.read
        ld a,d
        ret
.code:  ld a,1
        out (EXTRA),a
.next:  ld a,h
        rlca
        xor l
        xor c
        cp (hl)
        jr z,.good
        ld d,1
.good:  ld a,l
        add a,7
        ld l,a
        jr nc,.next
        inc h
        bit 7,h
        jr z,.next
        xor a
        out (EXTRA),a
        ret
.end:

; The SR's logic on three planes at once; Z: good. The stack is lower down.
logic:  xor a
        out (PLANE+3),a
        ld a,$C0
        out (MISC),a
        ld a,$21                ; sets in the first, inverts in the second, clears in the third
        out (LOGIC),a
        ld a,$80
        out (LOGICON),a
        ld hl,$C000
        ld (hl),$F0
        ld a,$83                ; where are the first two set, and the third not?
        out (LOGICON),a
        ld a,(hl)
        cp $F0
        jr nz,.done
        ld a,$97                ; what was read is written elsewhere, all three
        out (LOGICON),a
        ld a,(hl)
        inc hl
        ld (hl),0
        ld a,$84                ; the third's alone nowhere
        out (LOGICON),a
        ld a,(hl)
        or a
        jr nz,.done
        ld a,$83
        out (LOGICON),a
        ld a,(hl)
        cp $F0
        ld a,$22                ; and all of them cleared again: set nothing, and invert the second
        ld a,$00
        out (LOGIC),a
        ld a,$80
        out (LOGICON),a
        ld (hl),$FF
        dec hl
        ld (hl),$FF
.done:  push af
        xor a
        out (LOGICON),a
        ld a,$80
        out (MISC),a
        pop af
        ret

; The calendar's five bytes, by the uPD1990A's strobe and clock
calendar:
        ld a,3
        call .command
        ld a,1
        call .command
        ld d,5
.byte:  ld b,8
.bit:   in a,(SYSTEM)
        rrca
        rrca
        rrca
        rrca
        rrca
        rr e
        ld a,4
        out (SYSTEM),a
        xor a
        out (SYSTEM),a
        djnz .bit
        ld a,e
        call hex
        dec d
        jr nz,.byte
        ret
.command:
        out (CALENDAR),a
        ld a,2
        out (SYSTEM),a
        xor a
        out (SYSTEM),a
        ret

; ---- the picture ----
; Sets the uPD3301 for 80 by 25 with coloured attributes, and the DMA to feed it, and clears the text
screen: xor a
        out (CRTC+1),a
        ld hl,.format
        in a,(SYSTEM)
        and 2
        jr nz,.given
        ld hl,.high
.given: ld a,(KIND)
        cp 2
        jr nc,.send
        ld hl,.format
.send:  ld bc,$0500+CRTC
        otir
        ld a,1
        out (MODE),a
        ld a,$31
        out (SHOWS),a
        ld hl,SCREEN
        ld c,25
.row:   ld b,80
.space: ld (hl),' '
        inc hl
        djnz .space
        ld a,0                  ; from the first column white, and nothing else
        ld (hl),a
        inc hl
        ld (hl),$E8
        inc hl
        ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        ld b,18
.never: ld (hl),$80
        inc hl
        ld (hl),$E8
        inc hl
        djnz .never
        dec c
        jr nz,.row
        xor a
        out (DMA+8),a
        ld c,DMA+4              ; its third channel, and the fourth, from which that starts again
.channel:
        ld a,SCREEN&$FF
        out (c),a
        ld a,SCREEN/256
        out (c),a
        inc c
        ld a,(PITCH*25-1)&$FF
        out (c),a
        ld a,$80+(PITCH*25-1)/256
        out (c),a
        inc c
        bit 3,c
        jr z,.channel
.shown: in a,(SYSTEM)           ; from the gap between two pictures, or the first row would not be at the top
        and $20
        jr nz,.shown
.gap:   in a,(SYSTEM)
        and $20
        jr z,.gap
        ld a,$20
        out (CRTC+1),a
        ld a,$84
        out (DMA+8),a
        ret
.format: db $CE,$98,$07,$C0,$53
.high:  db $CE,$98,$0F,$40,$53

pictures:
        ld hl,SCREEN+PITCH*13   ; a row with colours, a row with effects, and one with blocks
        ld b,80
        ld a,'0'
.letter:
        ld (hl),a
        push hl
        ld de,PITCH
        add hl,de
        ld (hl),a
        add hl,de
        ld (hl),a
        pop hl
        inc hl
        inc a
        djnz .letter
        ld b,20
        ld c,0
.pair:  ld a,c                  ; each four columns
        rlca
        rlca
        ld (hl),a
        push hl
        ld de,PITCH
        add hl,de
        ld (hl),a
        inc hl
        ld a,c
        and 7
        bit 3,c
        jr z,.effect
        rlca
        rlca
        rlca
        rlca
        and $37
.effect:
        dec b                   ; the last has none, which the next row would keep
        jr nz,.some
        xor a
.some:  inc b
        ld (hl),a
        dec hl
        add hl,de
        ld a,c
        rlca
        rlca
        ld (hl),a
        inc hl
        ld a,c
        cpl
        rrca
        rrca
        rrca
        and $E0
        or $18
        ld (hl),a
        pop hl
        inc hl
        ld a,c
        rrca
        rrca
        rrca
        and $E0
        or $08
        ld (hl),a
        inc hl
        inc c
        djnz .pair
        ld a,$81                ; the cursor
        out (CRTC+1),a
        ld a,4
        out (CRTC),a
        ld a,14
        out (CRTC),a

        ld a,(KIND)
        or a
        jp z,.wide
        di                      ; the graphics: stripes, and dots between them
        ld d,0
        dec a
        ld hl,$8000+80*136
        ld b,$BE
        jr z,.first
        ld hl,$C000+80*136
        ld b,$FE
.first: ld c,PLANE
.plane: out (c),a
        push hl
        push bc
.byte:  ld a,h
        cp b
        jr z,.filled
        ld a,l
        rrca
        ld c,d
        inc c
.bit:   rrca
        dec c
        jr nz,.bit
        sbc a,a
        bit 0,l
        jr z,.solid
        and $B4
.solid: ld (hl),a
        inc hl
        jr .byte
.filled:
        pop bc
        pop hl
        inc d
        inc c
        ld a,c
        cp PLANE+3
        jr z,.drawn
        ld a,(hl)
        bit 6,h                 ; the PC-8001mkII has one
        jr nz,.plane
        ld c,PLANE+3
.drawn: out (c),a
        ei
        ld hl,.modes
.mode:  ld a,(hl)
        inc hl
        or a
        jr z,.moded
        ld c,a
        ld a,(hl)
        inc hl
        out (c),a
        ld b,6
        call wait
        jr .mode
.moded: ld a,(KIND)
        cp 3
        jr c,.wide
        ld a,$A0                ; the SR's analogue colours
        out (MISC),a
        ld bc,$0800+PALETTE
.colour:
        ld a,b
        out (c),a
        ld a,b
        cpl
        and 7
        or $40
        out (c),a
        inc c
        djnz .colour
        call pause
        ld a,$80
        out (MISC),a
        ld bc,$0800+PALETTE
.back:  ld a,c
        sub PALETTE
        out (c),a
        inc c
        djnz .back
.wide:  xor a                   ; 40 columns
        out (MODE),a
        call pause
        inc a
        out (MODE),a
        ld a,$21                ; all of the text reversed
        out (CRTC+1),a
        call pause
        ld a,$20
        out (CRTC+1),a
        ret
.modes: db SHOWS,$39, SHOWS,$3D, PALETTE+1,5, PALETTE,1, PALETTE,0, PALETTE+1,1, SHOWS,$29, MASK,$02, MASK,$08, CRTC+2,$20
        db CRTC+2,$00, MASK,$01, MASK,$00, SHOWS,$28, SHOWS,$39, 0

        align 256
names:  db n0-names,n1-names,n2-names,n3-names,n4-names
n0:     db "PC-8001",0
n1:     db "PC-8001MKII",0
n2:     db "PC-8801",0
n3:     db "PC-8801MKIISR",0
n4:     db "PC-8801MA",0
t_title: db "VITRINE TESTS THE ",0
t_high: db ", 24 KHZ",0
t_fast: db ", 8 MHZ",0
t_ram:  db 13,"RAM ",0
t_graphics: db "  GRAPHICS ",0
t_beneath: db "  BENEATH THE ROM ",0
t_extra: db "  FOUR BANKS ",0
t_banks: db 13,"ROMS ",0
t_window: db 13,"WINDOW ",0
t_logic: db "  LOGIC ",0
t_kanji: db 13,"KANJI ",0
t_calendar: db 13,"CALENDAR ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_clock: db 13,"CLOCK ",0
t_disk: db 13,"DISK UNIT ",0
t_sound: db 13,"SOUND ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_unit.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_fm.asm"
        include "../common/z80_matrix.asm"
tick:   push af
        push hl
        ld hl,TICKS
        inc (hl)
        ld a,8
        out (LEVEL),a
        pop hl
        pop af
        ei
        ret
read_line equ readline          ; keys_look isn't used
at_line equ readline
key_wanted equ HELD
KEYLINES equ LINES
        ds $7800-$,$FF
        ds $100,'0'
        ds $100,'1'
        ds $100,'2'
        ds $100,'3'
        ds $7E00-$,$FF
        ds $100,'N'
        ds $100,'8'
