; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the BBC Bridge Companion, 16K, in its ROM's place. It tests the RAM and the picture's memory; shows the sixteen
; colours, sprites and each of the picture's modes; counts loops in a frame and the picture's interrupts; looks at a
; cartridge; and shows every button.
        cpu z80
VIDEO   equ $80
VIDEOC  equ $81
PIOB    equ $20
PIOBC   equ $60
FIELD   equ 1
VARS    equ $E000
REPORT  equ $E100
STACK   equ $E800
KEYROW  equ 12
KEYLINES equ 3

        org 0
        di
        jp start

        org $0038
        jp vdp_tick

start:  im 1
        ld d,$E0
        ld c,8
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld hl,REPORT
        ld (RPTR),hl
        ld a,$CF                ; port B bit by bit, its lower half read
        out (PIOBC),a
        ld a,$0F
        out (PIOBC),a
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
        ld hl,t_cartridge
        call print
        ld hl,t_none
        ld a,($4000)
        cp $5A
        jr nz,.told
        ld hl,t_found
.told:  call print
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

wait:   jp vdp_wait

read_line:
        ld b,c
        inc b
        ld a,$08                ; a nought in bit 4 + C
.turn:  rlca
        djnz .turn
        cpl
        out (PIOB),a
        in a,(PIOB)
        cpl
        and $0F
        ret

vdp_write:
        out (VIDEO),a
        ret
vdp_read:
        in a,(VIDEO)
        ret
vdp_command:
        out (VIDEOC),a
        ret
vdp_status:
        in a,(VIDEOC)
        ret

        include "../common/font.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"

key_wanted: db $0F,$0F,$0F
t_title: db "BRIDGE COMPANION TEST",13,"RAM ",0
t_video: db 13,"VIDEO RAM ",0
t_loops: db 13,"LOOPS ",0
t_interrupts: db 13,"INTERRUPTS ",0
t_cartridge: db 13,"CARTRIDGE ",0
t_none: db "NONE",0
t_found: db "FOUND",0
t_done: db 13,"PRESS EACH KEY",0
