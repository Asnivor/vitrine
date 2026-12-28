; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Sharp MZ-80K, MZ-80A, MZ-700, MZ-800 and MZ-1500: 4K, which stands in for the monitor of each. It
; finds out which it is, tests the RAM, with what is beneath the ROM and the devices, and the picture's; shows the text in every
; colour, on the MZ-1500 its tiles, and on the MZ-800 the graphics' modes; counts loops in a field, and the interrupts of the timer
; and the printer's PIO; asks the disk interfaces, the Quick Disk's and the RAM file; plays the timer and the SN76489; and shows
; the keys and the joysticks.
        cpu z80
PPI     equ $E000               ; A the keyboard's line, B its keys, C: 7 the picture's gap, 2 lets the timer interrupt
TIMER   equ $E004
GATE    equ $E008               ; written: the timer's sound; read: the joysticks
TILES   equ $D400               ; the MZ-1500's second screen, with its colours at DC00
PIO     equ $FC                 ; the channel of the machine's own signals, control
MONO    equ 0
MZ700   equ 1
MZ1500  equ 2
MZ800   equ 3
VARS    equ $2200
KIND    equ VARS+8
CLOCKS  equ VARS+9
HELD    equ VARS+32
REPORT  equ $2300
STACK   equ $2800
FAR     equ $3000
SCREEN  equ $D000
PITCH   equ 40
COLUMNS equ 40
ROWS    equ 16
LINES   equ 13

        org 0
        di
        im 1
        jp start
        ds $38-$,$FF
timer:  push af                 ; its third counter reached the end: start it again
        push hl
        ld hl,CLOCKS
        inc (hl)
        call timer_go
        pop hl
        pop af
        ei
        ret
        ds ($+15)/16*16-$,$FF
vectors:
        dw printer
printer:                        ; the PIO
        push af
        push hl
        ld hl,CLOCKS
        inc (hl)
        pop hl
        pop af
        ei
        reti

start:  ld d,$10
        ld c,$C0
        ld ix,.tested
        jp ram_test
.tested:
        ld sp,STACK
        push de
        ld a,$8A
        ld (PPI+3),a
        ld hl,REPORT
        ld (RPTR),hl
        call which
        ld (KIND),a
        cp MZ800
        call z,font_ram
        ld ix,.screen
        ld de,$D000
        ld c,$10
        ld a,(KIND)
        or a
        jr nz,.test
        ld c,$04                ; the MZ-80K has 1K
.test:  jp ram_test
.screen:
        push de
        ld hl,SCREEN+999
.clear: ld a,' '
        call cell
        dec hl
        bit 4,h
        jr nz,.clear

        ld hl,t_title
        call print
        ld a,(KIND)
        ld hl,names
        ld b,a
        inc b
        jr .name
.other: ld a,(hl)
        inc hl
        or a
        jr nz,.other
.name:  djnz .other
        call print
        ld hl,t_ram
        call print
        pop hl
        pop de
        push hl
        ld a,e
        or a
        call verdict
        ld a,(KIND)
        or a
        jr z,.picture
        ld hl,t_beneath
        call print
        call beneath
        call verdict
.picture:
        ld hl,t_picture
        call print
        pop de
        ld a,e
        or a
        call verdict
        ld a,(KIND)
        cp MZ1500
        call z,planes
        ld a,(KIND)
        cp MZ800
        call z,graphics_ram

        ld hl,t_loops
        call print
        ld b,2
        call wait
        ld de,0
        ld hl,PPI+2
.high:  inc de
        bit 7,(hl)
        jr nz,.high
.low:   inc de
        bit 7,(hl)
        jr z,.low
        ex de,hl
        call hex16
        ld hl,t_timer
        call print
        xor a
        ld (CLOCKS),a
        ld a,$74                ; the second counts 16 lines (on the MZ-80 as many of 32 microseconds)
        ld (TIMER+3),a
        ld hl,16
        ld a,l
        ld (TIMER+1),a
        ld a,h
        ld (TIMER+1),a
        ld a,$B0
        ld (TIMER+3),a
        call timer_go
        ld a,$05
        ld (PPI+3),a
        call ten_fields
        ld a,$04
        ld (PPI+3),a
        ld a,(KIND)
        cp MZ1500
        call nc,interfaces
        call disks

        ld a,(KIND)
        or a
        jr nz,.colours
        call desktop
        ld hl,SCREEN+17*40      ; every character
        xor a
.all:   ld (hl),a
        inc hl
        inc a
        jr nz,.all
        jr .sound
.colours:
        ld hl,SCREEN+17*40
.attribute:
        push hl
        ld a,l
        and 63
        add a,' '
        call cell
        ld a,l
        sub (SCREEN+17*40)&$FF
        set 3,h
        ld (hl),a
        pop hl
        inc hl
        inc a
        jr nz,.attribute
        ld a,(KIND)
        cp MZ1500
        call z,tiles
        ld a,(KIND)
        cp MZ800
        call z,modes

.sound: ld hl,t_sound
        call print
        ld a,$36
        ld (TIMER+3),a
        ld a,1
        ld (GATE),a
        ld d,8
.note:  xor a
        ld (TIMER),a
        ld a,d
        ld (TIMER),a
        ld b,8
        call wait
        dec d
        jr nz,.note
        xor a
        ld (GATE),a
        ld a,(KIND)
        cp MZ1500
        jr c,.quiet
        call sn_quiet
        call sn_play
.quiet: ld hl,t_done
        call print
        jp matrix

; Line C of the keyboard; 10 the joysticks at E008, whose bits are high, 11 and 12 those at the ports F0 and F1
readline:
        ld a,c
        cp 10
        jr nc,.sticks
        ld (PPI),a
        ld a,(PPI+1)
        ret
.sticks:
        jr z,.pulses
        cp 11
        ld a,(KIND)
        jr nz,.second
        cp MZ1500
        jr c,.none
        in a,($F0)
        ret
.second:
        cp MZ1500
        jr c,.none
        in a,($F1)
        ret
.pulses:
        ld a,(KIND)
        or a
        jr z,.none
        ld a,(GATE)
        and $1E
        cpl
        ret
.none:  ld a,$FF
        ret

; Which machine: A = one of the four. The screen's RAM isn't needed yet.
which:  ld hl,$D900             ; the MZ-80A's ends below that; the MZ-80K shows its one kilobyte again
        ld a,$5A
        ld (hl),a
        cp (hl)
        ld a,MONO
        ret nz
        ld a,$A5
        ld ($D100),a
        cp (hl)
        ld a,MONO
        ret z
        in a,($CE)              ; the MZ-800's display controller, whose lowest bit is nought
        rrca
        ld a,MZ800
        ret nc
        ld hl,$E800             ; the MZ-1500 has RAM there for its tiles
        ld a,1
        out ($E5),a
        ld (hl),$5A
        ld a,(hl)
        cp $5A
        out ($E6),a
        ld a,MZ1500
        ret z
        ld a,MZ700
        ret

; The RAM beneath the ROM, and at D000 to FFFF, from a copy at FAR. Z: good
beneath:
        ld hl,.code
        ld de,FAR
        ld bc,.end-.code
        ldir
        ld hl,ram_test
        ld bc,ram_test_end-ram_test
        ldir
        jp FAR
.code:  out ($E0),a             ; which bits doesn't matter
        out ($E1),a
        ld d,$D0
        ld c,$30
        ld ix,FAR+.upper-.code
        jr .end
.upper: ld a,e
        ex af,af'
        ld d,0
        ld c,$10
        ld ix,FAR+.lower-.code
        jr .end
.lower: out ($E4),a
        ex af,af'
        or e
        ret
.end:

timer_go:
        ld a,4                  ; five of the second counter's
        ld (TIMER+2),a
        xor a
        ld (TIMER+2),a
        ret

ten_fields:
        ei
        ld b,10
        call wait
        di
        ld a,(CLOCKS)
        jp hex

; B fields, to where the picture ends
wait:   push hl
        ld hl,PPI+2
.gap:   bit 7,(hl)
        jr nz,.gap
.field: bit 7,(hl)
        jr z,.field
        djnz .gap
        pop hl
        ret

; The character A at HL, white on black
cell:   ld (hl),a
        ld a,(KIND)
        or a
        ret z
        set 3,h
        ld (hl),$70
        res 3,h
        ret

sn_write:
        out ($F2),a
        out ($F3),a             ; the MZ-1500's other one
        ret
pause:  push bc
        ld b,8
        call wait
        pop bc
        ret

; The MZ-1500 and 800: the ROM above the devices, the PIO, and the Quick Disk's SIO
interfaces:
        ld hl,t_upper
        call print
        ld hl,$F000
        ld de,0
.sum:   ld a,(hl)
        add a,e
        ld e,a
        jr nc,.same
        inc d
.same:  inc hl
        ld a,h
        or l
        jr nz,.sum
        ex de,hl
        call hex16
        ld hl,t_pio
        call print
        xor a
        ld (CLOCKS),a
        ld a,$36                ; on the 1500 it watches the first counter, on the 800 the picture's gap
        ld (TIMER+3),a
        ld a,$42
        ld (TIMER),a
        ld a,$3A
        ld (TIMER),a
        ld a,1
        ld (GATE),a
        ld hl,.pio
        ld bc,5*256+PIO
        otir
        ld a,vectors/256
        ld i,a
        im 2
        call ten_fields
        ld a,$07                ; no more of them
        out (PIO),a
        xor a
        ld (GATE),a
        im 1
        ld hl,t_quick
        call print
        in a,($F6)
        call hex
        in a,($F7)
        call hex
        ld a,(KIND)
        cp MZ1500
        ret nz
        ld hl,t_file            ; 64K behind a port: the address goes up by itself
        call print
        ld bc,$00EB
        xor a
        out (c),a
        ld a,$5A
        out ($EA),a
        xor a
        out (c),a
        in a,($EA)
        cp $5A
        jp nz,far_none
        xor a
        out (c),a
        ld h,a
        ld l,a
.write: ld a,h
        rlca
        xor l
        out ($EA),a
        inc hl
        ld a,h
        or l
        jr nz,.write
        ld e,a
.read:  ld a,h
        rlca
        xor l
        ld d,a
        in a,($EA)
        cp d
        jr z,.right
        ld e,1
.right: inc hl
        ld a,h
        or l
        jr nz,.read
        ld a,e
        or a
        jp verdict
.pio:   db vectors&$FF,$CF,$3F,$B7,$EF ; its bit 4, as it goes up

far_none:
        ld hl,t_none
        jp print

; The MZ-1E05 has a controller whose data are upside down; the MZ-80FD a processor of its own
disks:  ld hl,t_disk
        call print
        ld a,$D0^$FF
        out ($D8),a
        ld a,$55
        out ($D9),a
        cpl
        out ($DA),a
        ex (sp),hl
        ex (sp),hl
        in a,($DA)
        cp $AA
        jr nz,.other
        in a,($D9)
        cp $55
        jr nz,.other
        ld a,$08^$FF            ; to track 0
        out ($D8),a
        ld b,3
        call wait
        in a,($D8)
        cpl
        call hex
        in a,($D9)
        cpl
        call hex
        jr .rom
.other: in a,($F9)
        ld b,a
        ld a,(KIND)
        or a
        jr nz,far_none
        ld a,b
        inc a
        jr z,far_none
        dec a
        call hex
.rom:   ld a,' '
        call putc
        ld a,($F220)            ; the interface's ROM
        jp hex

; The MZ-1500's three planes of tiles: tests them, and leaves sixteen in the first of the four blocks
planes: ld hl,t_planes
        call print
        ld b,3
        ld e,0
.bank:  ld a,b
        out ($E5),a
        push bc
        push de
        ld d,$D0
        ld c,$20
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        ld a,b                  ; tile 0's eight lines, then tile 1's: each plane has other stripes
        ld hl,$D000
.tile:  rrca
        ld (hl),a
        inc l
        bit 7,l
        jr z,.tile
        djnz .bank
        out ($E6),a
        ld a,e
        or a
        jp verdict

; The second screen over and under the text, then other colours
tiles:  ld hl,TILES+18*40
        ld b,160
.tile:  ld a,l
        and 15
        ld (hl),a
        set 3,h
        ld (hl),$08
        res 3,h
        inc hl
        djnz .tile
        ld a,1
        out ($F0),a
        ld b,20
        call wait
        ld a,3
        out ($F0),a
        ld b,10
        call wait
        ld b,8                  ; the eight colours the other way round
.colour:
        ld a,b
        dec a
        ld c,a
        rlca
        rlca
        rlca
        rlca
        or c
        xor 7
        out ($F1),a
        djnz .colour
        ld b,10
        call wait
        ld b,8
.back:  ld a,b
        dec a
        ld c,a
        rlca
        rlca
        rlca
        rlca
        or c
        out ($F1),a
        djnz .back
        ret

; The MZ-800's characters are in a RAM: `in` from E0 brings it to C000 and the ROM's to 1000
; The MZ-80A's switches are reads: its picture starts five eights of cells on, then is reversed; and the monitor changes places
; with the RAM at C000. The MZ-80K has none of them.
desktop:
        ld a,($E205)
        ld b,10
        call wait
        ld a,($E200)
        ld a,($E015)
        ld b,10
        call wait
        ld a,($E014)
        ld hl,t_exchange
        call print
        ld hl,.away             ; from RAM, since the ROM goes
        ld de,FAR
        ld bc,.end-.away
        ldir
        ld hl,$C000
        ld (hl),$5A
        jp FAR
.away:  ld a,($E00C)
        ld a,(0)
        ld h,a
        ld a,($C000)
        ld l,a
        ld a,($E010)
        jp .back
.end:
.back:  ld a,h
        cp $5A
        jr nz,.none
        ld a,(0)
        cp l
        ld hl,t_exchanged
        jp z,print
.none:  ld hl,t_none
        jp print

font_ram:
        ld a,8
        out ($CE),a
        in a,($E0)
        ld hl,$1000
        ld de,$C000
        ld b,h
        ld c,l
        ldir
        in a,($E1)
        ret

; Its four planes of graphics, 8K each, one at a time in 16 colours; then bars in them
graphics_ram:
        ld hl,t_planes
        call print
        ld a,2
        out ($CE),a
        in a,($E0)
        out ($E4),a
        ld b,8
        ld e,0
.plane: ld a,b
        out ($CC),a
        out ($CD),a
        push bc
        push de
        ld d,$80
        ld c,$20
        ld ix,.tested
        jp ram_test
.tested:
        ld a,e
        pop de
        or e
        ld e,a
        pop bc
        srl b
        jr nz,.plane
        push de
        ld b,8
.bars:  ld a,b
        out ($CC),a
        ld hl,$8000
        ld de,200*256+0         ; lines, column
.byte:  ld a,e
        rrca
        and b
        jr z,.dark
        ld a,$7F
.dark:  ld (hl),a
        inc hl
        inc e
        ld a,e
        cp 40
        jr nz,.byte
        ld e,0
        dec d
        jr nz,.byte
        srl b
        jr nz,.bars
        in a,($E1)
        out ($E4),a
        ld a,8
        out ($CE),a
        in a,($E1)
        pop de
        ld a,e
        or a
        jp verdict

; Each of its modes for a while: 320 dots in 4 colours (either half of the RAM) and in 16, 640 in 2 and in 4; then the border, the
; other colours, and the picture 40 lines higher
modes:  ld hl,.list
.next:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.more
        out ($CE),a
        ld b,10
        call wait
        jr .next
.list:  db 0,1,4,5,6,2,$FF
.more:  ld bc,$06CF
        ld a,9
        out (c),a
        ld a,$41                ; the palette has colours 4 to 7
        out ($F0),a
        ld a,$1E
        out ($F0),a
        ld b,10
        call wait
        ld a,$40
        out ($F0),a
        ld a,$11
        out ($F0),a
        ld hl,.scroll
        ld b,5
.set:   ld c,(hl)
        inc hl
        push bc
        dec b
        ld a,c
        ld c,$CF
        out (c),a
        pop bc
        djnz .set
        ld b,10
        call wait
        ld a,8
        out ($CE),a
        ld bc,$06CF
        xor a
        out (c),a
        ret
.scroll: db 125,0,125,0,200     ; the end, the beginning, the width, and how far: from register 4 to 0

t_title: db "VITRINE TESTS THE MZ-",0
names:  db "80",0,"700",0,"1500",0,"800",0
t_ram:  db 13,"RAM 48K ",0
t_beneath: db "  BENEATH ",0
t_picture: db 13,"SCREEN RAM ",0
t_planes: db "  PLANES ",0
t_loops: db 13,"LOOPS A FIELD ",0
t_timer: db 13,"TIMER ",0
t_upper: db 13,"UPPER ROM ",0
t_pio:  db 13,"PIO ",0
t_quick: db 13,"QUICK DISK ",0
t_file: db 13,"RAM FILE ",0
t_disk: db 13,"DISK ",0
t_none: db "NONE",0
t_exchange: db 13,"EXCHANGE ",0
t_exchanged: db "DONE",0
t_sound: db 13,"SOUND",0
t_done: db " DONE",13,0
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"
        include "../common/z80_matrix.asm"
        include "../common/z80_sn76489.asm"
read_line:                      ; keys_look isn't used
at_line:
key_wanted equ 0
KEYLINES equ 1
