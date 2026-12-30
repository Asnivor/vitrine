; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sharp MZ-2500 and MZ-2520: 32K, which stands in for the initial program loader. It tests each 8K
; bank of the RAM, the graphics, the text and the characters through one window, and the graphics' window for all planes at
; once; shows the text's attributes in both widths, and the graphics in 16 and 256 colours; counts loops between the field's
; interrupts, and the timer's; asks the clock, the disk controller and the kanji ROM; plays the beeper and the YM2203; and shows the
; keys and the joysticks.
        cpu z80
GPALETTE equ $AE                ; the port's high part is the number
BANK    equ $B4                 ; which of the eight, then its number: 00 RAM, 20 graphics, 30 their window, 34 ROM, 38 text,
BANKS   equ $B5                 ; 39 characters or kanji, 3A dictionary, 3C telephone
KANJI   equ $B8
CG      equ $BC
IRQ     equ $C6
YM      equ $C8
CLOCK   equ $CC
KANJIBANK equ $CF
DISK    equ $D8
PPI     equ $E0
TIMER   equ $E4
PIO     equ $E8                 ; A the keyboard's line and bit 5 80 columns, control, B its keys, control
STICKS  equ $EF
CRTC    equ $F4
VARS    equ $8000
CLOCKS  equ VARS+8
HELD    equ VARS+32
REPORT  equ $8100
STACK   equ $8A00
SCREEN  equ $C000
WINDOW  equ $E000
PITCH   equ 80
COLUMNS equ 80
ROWS    equ 15
LINES   equ 16
AYPORTS equ $40
FIELD   equ 1

        org 0
start:  di
        ld d,$80
        ld c,$20
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        ld hl,REPORT
        ld (RPTR),hl
        push de
        ld a,$82
        out (PPI+3),a
        ld a,$CF                ; the PIO by the bit: A goes out, B comes in
        out (PIO+1),a
        xor a
        out (PIO+1),a
        ld a,$CF
        out (PIO+3),a
        ld a,$FF
        out (PIO+3),a
        ld a,$30
        out (PIO),a
        ld a,6
        out (BANK),a
        ld a,$38
        out (BANKS),a
        ld de,$3801             ; the text and the characters
        call banks
        push af
        ld hl,crtc
.crtc:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.colours
        out (CRTC),a
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        jr .crtc
.colours:
        ld a,1                  ; 200 lines
        out (CRTC+3),a
        ld bc,GPALETTE
        ld hl,palette
        ld e,32
.colour:
        ld a,(hl)
        out (c),a
        inc hl
        inc b
        dec e
        jr nz,.colour
        ld a,$39
        call window
        ld hl,letters
        ld de,WINDOW
        ld bc,$0800
        ldir
        ld hl,WINDOW+$0800      ; three planes for the characters in colours
.plane: ld a,l
        ld b,h
        srl b
        jr nc,.plain
        rlca
.plain: bit 4,h
        jr z,.first
        cpl
.first: ld (hl),a
        inc hl
        ld a,h
        or a
        jr nz,.plane
        ld hl,SCREEN+$07FF
.clear: ld a,' '
        call cell
        dec hl
        bit 7,h
        jr z,.cleared
        ld a,h
        cp SCREEN/256
        jr nc,.clear
.cleared:
        ld hl,t_title
        call print
        pop af
        pop hl
        ld h,a
        ld a,l                  ; the first 8K
        push hl
        ld hl,t_ram
        call print
        pop hl
        push hl
        ld a,l
        or a
        call verdict
        ld hl,t_text
        call print
        pop af
        or a
        call verdict
        ld hl,t_banks
        call print
        ld de,$0004             ; 32K less than all, from the bank 0
        call banks
        ld b,a
        push bc
        ld de,$051B
        call banks
        pop bc
        or b
        call verdict
        ld hl,t_graphics
        call print
        ld hl,raw
        call gset
        ld de,$2010
        call banks
        call verdict
        call planes

        ld a,vectors/256
        ld i,a
        im 2
        ld a,$88                ; a vector for the field, and it may interrupt
        out (IRQ),a
        ld a,vectors&$FF
        out (IRQ+1),a
        ei
        ld hl,t_loops
        call print
        call count_loops
        ld hl,t_timer
        call print
        ld a,$34
        out (TIMER+3),a
        ld hl,312               ; 31,250 Hz / 312
        ld a,l
        out (TIMER),a
        ld a,h
        out (TIMER),a
        xor a
        ld (CLOCKS),a
        di
        ld a,$4C
        out (IRQ),a
        ld a,vectors+2&$FF
        out (IRQ+1),a
        ei
        ld b,60
        call wait
        ld a,$08
        out (IRQ),a
        ld a,(CLOCKS)
        call hex
        ld hl,t_clock
        call print
        ld bc,$0C00+CLOCK       ; its digits, from the year to the second
.digit: in a,(c)
        and 15
        add a,'0'
        call putc
        dec b
        ld a,b
        inc a
        jr nz,.digit
        call disk
        call roms

        ld hl,SCREEN+80*16
.attribute:
        ld a,l
        and 63
        add a,' '
        call cell
        set 3,h
        ld (hl),l
        res 3,h
        bit 7,l                 ; half of them kanji
        jr z,.done
        ld a,l
        rlca
        and $80
        rrca
        or $80
        set 4,h
        ld (hl),a
        res 4,h
.done:  inc hl
        ld a,l
        or a
        jr nz,.attribute
        call bars
        call modes

        ld hl,t_sound
        call print
        ld c,60
.pitch: ld d,150
.click: ld a,d
        rrca
        ld a,4
        jr nc,.low
        inc a
.low:   out (PPI+3),a
        ld b,c
.hold:  djnz .hold
        dec d
        jr nz,.click
        ld a,c
        add a,60
        ld c,a
        jr nc,.pitch
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,fm_song
        call ay_play
        ld hl,t_done
        call print
        jp matrix

readline:
        ld a,c
        cp 14
        jr nc,.sticks
        or $30
        out (PIO),a
        in a,(PIO+2)
        ret
.sticks:
        ld a,$0F                ; the first, all lines
        jr z,.stick
        ld a,$4F
.stick: out (STICKS),a
        in a,(STICKS)
        ret

; The bank A at the window
window: push af
        ld a,7
        out (BANK),a
        pop af
        out (BANKS),a
        ret

; Tests E banks from D on through the window, then whether each still has its own number; A = 0, Z: good
banks:  push de
        ld b,e
        ld e,0
.test:  ld a,d
        call window
        push bc
        push de
        ld d,WINDOW/256
        ld c,$20
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        ld a,d
        ld (WINDOW),a
        inc d
        djnz .test
        ld a,e
        pop de
        ld b,e
        ld e,a
.look:  ld a,d
        call window
        ld a,(WINDOW)
        cp d
        jr z,.right
        ld e,1
.right: inc d
        djnz .look
        ld a,e
        or a
        ret

; A into the graphics' register B
gwrite: push af
        ld a,b
        out (CG),a
        pop af
        out (CG+1),a
        ret

; The window that writes all planes: what is written goes to the planes of the colour 5, and the one that compares finds that
; colour again. Then the command that clears them.
planes: ld hl,t_window
        call print
        ld hl,.registers
        call gset
        ld a,$30
        call window
        ld a,$3C
        ld (WINDOW+5),a
        ld a,(WINDOW+5)
        cp $3C
        ld c,0
        ld hl,raw
        jr nz,.set
        inc c
.set:   call gset
        ld a,$24                ; green has it, and red has none
        call window
        ld a,(WINDOW+5)
        cp $3C
        jr nz,.no
        ld a,$22
        call window
        ld a,(WINDOW+5)
        or a
        jr nz,.no
        inc c
.no:    bit 1,c
        push af
        ld a,$8F
        ld b,5
        call gwrite
        ld a,$24
        call window
        pop af
        jr z,.bad
        ld a,(WINDOW+5)
        or a
        jp verdict
.bad:   or 1
        jp verdict
.registers: db $0E,$14, 0,$FF, 1,$FF, 2,$FF, 3,$FF, 4,5, 5,$0F, 6,$FF, 7,$15, $FF
; Planes one by one, which the window for all of them lets through too
raw:    db $0E,$14, 0,$FF, 4,1, 5,$01, 6,$FF, 7,0, $FF

; Pairs of register and value from HL for the graphics
gset:   ld a,(hl)
        inc hl
        cp $FF
        ret z
        ld b,a
        ld a,(hl)
        inc hl
        call gwrite
        jr gset

disk:   ld hl,t_disk            ; its data are upside down
        call print
        ld a,$D0^$FF
        out (DISK),a
        ld a,$55
        out (DISK+1),a
        cpl
        out (DISK+2),a
        ex (sp),hl
        ex (sp),hl
        in a,(DISK+2)
        cp $AA
        jr nz,.bad
        in a,(DISK+1)
        cp $55
.bad:   call verdict
        ld a,$08^$FF            ; to track 0
        out (DISK),a
        ld a,' '
        call putc
        ld b,10
        call wait
        in a,(DISK)
        cpl
        call hex
        in a,(DISK+1)
        cpl
        jp hex

; The kanji in the ports and in the window, the dictionary and the telephone's: the first word in each
roms:   ld hl,t_roms
        call print
        xor a
        out (KANJI),a
        inc a                   ; 0100
        out (KANJI+1),a
        in a,(KANJI)
        call hex
        in a,(KANJI+1)
        call hex
        ld a,$81
        out (KANJIBANK),a
        ld a,$39
        call .word
        xor a
        out (KANJIBANK),a
        ld a,$3A
        call .word
        ld a,$3C
.word:  call window
        ld a,' '
        call putc
        ld hl,(WINDOW+$0108)
        jp hex16

; Sixteen bars in both halves of the graphics, whose planes are 16K; the lowest bit is the leftmost dot
bars:   ld hl,raw
        call gset
        ld d,$20
.bank:  ld a,d
        call window
        ld hl,WINDOW
        bit 0,d                 ; a plane is two banks: the second goes on
        jr nz,.next
        ld bc,$0005             ; the bar, and its bytes left
.next:  ld a,d                  ; the plane's number
        rrca
        and 3
        inc a
        push bc
        bit 3,d                 ; in the second half the other way round
        ld c,a
        ld a,b
        jr z,.bit
        cpl
.bit:   rrca
        dec c
        jr nz,.bit
        sbc a,a
        and $FE
        ld (hl),a
        pop bc
        dec c
        jr nz,.same
        ld c,5
        inc b
        res 4,b
.same:  inc hl
        ld a,h
        or l
        jr nz,.next
        inc d
        ld a,d
        cp $30
        jr nz,.bank
        ret

; The graphics' modes with the text in each of its own
modes:  ld hl,.standard
        call gset
        ld hl,.clut
        ld b,$80
.next:  ld a,b
        out (CRTC),a
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        inc b
        bit 4,b
        jr z,.next
        ld hl,.list
.mode:  ld a,(hl)
        inc hl
        or a
        jr z,.end
        ld b,$0E                ; the graphics' mode, the text's, 200 lines or 400, and the columns
        call gwrite
        xor a
        out (CRTC),a
        ld a,(hl)
        inc hl
        out (CRTC+1),a
        ld a,(hl)
        inc hl
        out (CRTC+3),a
        ld a,(hl)
        inc hl
        out (PIO),a
        ld b,10
        call wait
        jr .mode
.end:   ld a,4                  ; colours that don't change, by the sound's port
        ld e,14
        call ay_write
        ld b,10
        call wait
        xor a
        call ay_write
        ld b,$0F                ; moved, and only half of the planes
        ld a,5
        call gwrite
        ld b,$18
        ld a,3
        call gwrite
        ld a,9
        out (CRTC),a
        ld a,3
        out (CRTC+1),a
        ld b,10
        call wait
        ld b,$0F
        xor a
        call gwrite
        out (CRTC+1),a
        ld b,$18
        ld a,$FF
        call gwrite
        ld a,1                  ; no picture
        out (PPI+3),a
        ld b,5
        call wait
        xor a
        out (PPI+3),a
        ret
.standard: db 8,100, 9,0, $0A,200, $0B,0, $0C,0, $0D,80, $0F,0, $10,0, $11,0, $12,$7F, $13,$3E, $18,$FF, $FF
.clut:  db 0,1,2,3,4,5,6,7,$18,$19,$1A,$1B,$1C,$1D,$1E,$1F  ; the bright ones before the text
.list:  db $14,0,1,$10, $15,$08,1,$10, $1D,$0C,1,$10, $03,0,1,$30, $97,$10,1,$30, $17,0,0,$30, $17,0,1,$30, 0

; B fields; the timer's interrupts don't count
wait:   push af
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

; The character A at HL, white
cell:   ld (hl),a
        set 3,h
        ld (hl),7
        res 3,h
        set 4,h
        ld (hl),0
        res 4,h
        ret

ay_write:
        push af
        ld a,e
        out (YM),a
        pop af
        out (YM+1),a
        ret
ay_read:
        ld a,e
        out (YM),a
        in a,(YM+1)
        ret

timer:  push af
        push hl
        ld hl,CLOCKS
        inc (hl)
        pop hl
        pop af
        ei
        ret

        align 16
vectors:
        dw tick,timer
crtc:   db 0,0, 1,0, 2,0, 3,17, 5,217, 7,9, 8,89, 9,0, $0A,0, $0F,0, $FF
palette:                        ; red and blue, then green: dark, then bright
        db $00,0,$08,0,$80,0,$88,0,$00,8,$08,8,$80,8,$88,8
        db $00,0,$0F,0,$F0,0,$FF,0,$00,15,$0F,15,$F0,15,$FF,15
t_title: db "VITRINE TESTS THE MZ-2500",0
t_ram:  db 13,"RAM ",0
t_text: db 13,"TEXT AND CHARACTERS ",0
t_banks: db 13,"BANKS ",0
t_graphics: db 13,"GRAPHICS ",0
t_window: db "  ALL PLANES ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_timer: db 13,"TIMER ",0
t_clock: db 13,"CLOCK ",0
t_disk: db 13,"DISK ",0
t_roms: db 13,"ROMS ",0
t_sound: db 13,"SOUND ",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_tick.asm"
        include "../common/z80_loops.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_fm.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
        align $800
letters:                        ; what a kanji ROM of the same bytes has at 0100 too
        ds $100,$81
        font 8
        ds $400,$3C
