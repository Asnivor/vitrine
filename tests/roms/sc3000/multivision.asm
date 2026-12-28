; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Othello Multivision FG-1000 and FG-2000, in the place of their 16K. It tests the RAM and
; the picture's memory; shows the sixteen colours, sprites and each of the picture's modes; counts loops in a frame and the
; picture's interrupts; plays the sound chip; and shows every key and stick.
        cpu z80
SOUND   equ $7F
VIDEO   equ $BE
VIDEOC  equ $BF
KEYS    equ $C0
VARS    equ $C000
REPORT  equ $C100
STACK   equ $C800
KEYROW  equ 14
KEYLINES equ 6

        org 0
        di
        jp start
        org $0038
        jp vdp_tick

start:  im 1
        ld d,$C0
        ld c,8
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        call sn_quiet
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        pop bc
        pop af
        push bc
        or a
        call verdict
        ld hl,t_video
        call print
        pop af
        call verdict
        call vdp_modes
        ld hl,t_loops
        call print
        call vdp_loops
        ld hl,t_interrupts
        call print
        call vdp_interrupts
        ld hl,t_sound
        call print
        call sn_play
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

pause:  ld b,8
        jp vdp_wait

sn_write:
        out (SOUND),a
        ret

read_line:
        ld b,c
        ld a,KEYS
        add a,c
        ld c,a
        in a,(c)
        ld c,b
        cpl
        ret

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/font.asm"

key_wanted: db $3F,$0F,$3F,$03,$FF,$0F
t_title: db "OTHELLO MULTIVISION TEST",13,"RAM ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",13,0
