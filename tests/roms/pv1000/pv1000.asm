; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Casio PV-1000, 8K. It tests the RAM; shows its letters, which have one of the three
; planes, and the eight colours from characters in the RAM; counts loops in a frame with the picture and without, which
; shows how long the gate array keeps the bus, and both kinds of interrupt in four frames; plays each voice, all three,
; and the first two mixed with their neighbours; and shows every contact of the two sticks.
        cpu z80
VOICE1  equ $F8
VOICE2  equ $F9
VOICE3  equ $FA
MIXER   equ $FB
ENABLE  equ $FC                 ; read: the requests
STICKS  equ $FD                 ; written: the lines, and an end to the frame's request; read: an end to the others'
PLACE   equ $FE
LOOK    equ $FF
SCREEN  equ $B802               ; the first two columns aren't shown
PITCH   equ 32
COLUMNS equ 28
ROWS    equ 24
OWN     equ $BC00
REPORT  equ $BD00
VARS    equ $BB00
SCANS   equ VARS+8
STACK   equ $BC00
KEYROW  equ 14
KEYLINES equ 4

        org 0
        di
        jp start

        org $0038
        push af
        push hl
        in a,(ENABLE)
        rrca
        jr nc,.scan
        xor a
        out (STICKS),a
        ld hl,TICKS
        inc (hl)
        jr .end
.scan:  in a,(STICKS)
        ld hl,SCANS
        inc (hl)
.end:   pop hl
        pop af
        ei
        ret

        org 32*32+8             ; the first eight bytes of a pattern aren't shown
        font 32
        org $1000

start:  im 1
        ld a,$08                ; dark
        out (LOOK),a
        ld a,$B8
        out (PLACE),a
        xor a
        out (MIXER),a
        ld d,$B8
        ld c,8
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,$B800
.blank: ld (hl),32
        inc hl
        ld a,h
        cp $BB
        jr nz,.blank
        ld hl,OWN+8             ; the colours
        ld c,0
.colour:
        ld b,c
        call plane
        call plane
        call plane
        ld de,8
        add hl,de
        inc c
        ld a,c
        cp 8
        jr nz,.colour
        ld hl,$B800+21*32+6
        ld a,$E0
.bar:   ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        inc a
        cp $E8
        jr nz,.bar

        ld a,3
        out (ENABLE),a
        ei
        ld a,4                  ; blue round it, and the light on
        out (LOOK),a
        ld hl,t_title
        call print
        pop af
        or a
        call verdict
        ld hl,t_loops
        call print
        call loops
        ld a,' '
        call putc
        ld a,$0C
        out (LOOK),a
        call loops
        ld a,4
        out (LOOK),a
        ld hl,t_interrupts
        call print
        call frame
        xor a
        ld (SCANS),a
        ld b,4
        call frames
        ld a,(SCANS)
        call hex

        ld hl,t_sound
        call print
        ld hl,tune
.note:  ld a,(hl)
        inc hl
        cp $FF
        jr z,.over
        out (VOICE1),a
        ld a,(hl)
        inc hl
        out (VOICE2),a
        ld a,(hl)
        inc hl
        out (VOICE3),a
        ld a,(hl)
        inc hl
        out (MIXER),a
        ld b,8
        call frames
        jr .note
.over:  ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

; eight bytes at HL, by B's lowest bit
plane:  xor a
        srl b
        jr nc,.put
        dec a
.put:   ld d,8
.next:  ld (hl),a
        inc hl
        dec d
        jr nz,.next
        ret

loops:  call frame
        ld de,0
        ld hl,TICKS
        ld a,(hl)
.next:  inc de
        cp (hl)
        jr z,.next
        ex de,hl
        jp hex16

frames: call frame
        djnz frames
        ret
frame:  push hl
        push af
        ld hl,TICKS
        ld a,(hl)
.wait:  cp (hl)
        jr z,.wait
        pop af
        pop hl
        ret

read_line:
        ld b,c
        inc b
        xor a
        scf
.turn:  rla
        djnz .turn
        di
        out (STICKS),a
        in a,(STICKS)
        ei
        and 15
        ret

at_line:
        ld a,c
        add a,KEYROW
        ld h,a
        ld l,0
        ld (CURSOR),hl
        ret

cell:   ld (hl),a
        ret

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_text.asm"

key_wanted: db 15,15,15,15
t_title: db "PV-1000 TEST",13,"RAM ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 4 FRAMES ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",0
; the three periods, the other way, and the mixer
tune:   db $E0,$FF,$FF,2, $FF,$E8,$FF,2, $FF,$FF,$EC,2, $E0,$E8,$EC,2, $E0,$E8,$EC,3, $E0,$E8,$EC,0
        db $FF,$FF,$FF,0, $FF
