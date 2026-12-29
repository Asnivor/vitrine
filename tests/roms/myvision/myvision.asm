; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the My Vision, 16K. It tests the RAM and the picture's memory; shows the sixteen
; colours, sprites and each of the picture's modes; counts loops in a frame and the picture's interrupts; plays the
; sound chip; and shows every key.
        cpu z80
VIDEO   equ $E000               ; two addresses, not ports
VIDEOC  equ $E002
SOUNDA  equ 0
SOUNDD  equ 1
SOUNDR  equ 2
AYPORTS equ $80                 ; the keys come in at port A, port B chooses them
FIELD   equ 1
VARS    equ $A000
REPORT  equ $A100
STACK   equ $A800
KEYROW  equ 14
KEYLINES equ 4

        org 0
        di
        jp start

        org $0038
        jp vdp_tick

start:  im 1
        ld d,$A0
        ld c,8
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld a,AYPORTS|$3F
        ld e,7
        call ay_write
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
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

wait:   jp vdp_wait

ay_write:
        push af
        ld a,e
        out (SOUNDA),a
        pop af
        out (SOUNDD),a
        ret
ay_read:
        ld a,e
        out (SOUNDA),a
        in a,(SOUNDR)
        ret

read_line:
        ld b,c
        inc b
        ld a,1                  ; a nought in bit 7 - C
.turn:  rrca
        djnz .turn
        cpl
        push de
        ld e,15
        call ay_write
        ld e,14
        call ay_read
        pop de
        cpl
        ret

vdp_write:
        ld (VIDEO),a
        ret
vdp_read:
        ld a,(VIDEO)
        ret
vdp_command:
        ld (VIDEOC),a
        ret
vdp_status:
        ld a,(VIDEOC)
        ret

        include "../common/font.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_ay.asm"

key_wanted: db $F8,$E8,$F8,$F8
t_title: db "MY VISION TEST",13,"RAM ",0
t_video: db 13,"VIDEO RAM ",0
t_loops: db 13,"LOOPS ",0
t_interrupts: db 13,"INTERRUPTS ",0
t_sound: db 13,"SOUND CHIP ",0
t_done: db 13,"PRESS EACH KEY",0
