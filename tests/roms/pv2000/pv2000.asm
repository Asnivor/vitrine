; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Casio PV-2000, 16K. It tests the RAM and the picture's memory; shows the sixteen
; colours, sprites and each of the picture's modes; counts loops in a frame and the picture's interrupts, which are the
; processor's NMI here; takes the time of the cassette's bits at both speeds; plays the sound chip; and shows every key,
; with the number of interrupts that new keys have caused.
        cpu z80
VIDEO   equ $4000               ; two addresses, not ports
VIDEOC  equ $4001
CASSETTE equ $00
COLUMN  equ $20
KEYS_HIGH equ $10
KEYS_LOW equ $20
MODIFIERS equ $40
SOUND   equ $40
TAPE    equ $60
VARS    equ $7000
KEYINTS equ VARS+12
REPORT  equ $7100
STACK   equ $7F00
KEYROW  equ 12
KEYLINES equ 11

        org 0
        di
        jp start

        org $0038               ; a new key, while column 15 is chosen
        push af
        push hl
        ld hl,KEYINTS
        inc (hl)
        ld a,15
        out (COLUMN),a          ; which takes the request back
        pop hl
        pop af
        ei
        ret

        org $0066
        jp vdp_tick

start:  im 1
        ld d,$70
        ld c,$10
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

        ld hl,t_tape
        call print
        ld a,1                  ; the motor on, and four times slower
        call bits
        ld a,' '
        call putc
        ld a,5
        call bits
        xor a
        out (CASSETTE),a
        ld hl,t_sound
        call print
        call sn_play
        xor a
        ld (KEYINTS),a
        ld hl,t_done
        call print

keys:   call keys_look
        ld a,15                 ; now the picture's interrupt looks for new keys
        out (COLUMN),a
        ld a,$E0
        call vdp_control
        ld hl,TICKS
        ld a,(hl)
        ei
.wait:  cp (hl)
        jr z,.wait
        di
        ld a,$C0
        call vdp_control
        ld hl,(KEYROW-1)*32+29
        ld (CURSOR),hl
        ld hl,(RPTR)            ; the report has no need of it
        ld a,(KEYINTS)
        call hex
        ld (RPTR),hl
        jr keys

; how many frames 256 of the interface's half bits take, a square wave to the tape: A = the cassette's settings
bits:   out (CASSETTE),a
        ld bc,0
        call vdp_frame
.next:  ld a,b
        and 1
        out (TAPE),a            ; it waits for the interface's clock
        call vdp_status
        rlca
        jr nc,.same
        inc c
.same:  djnz .next
        ld a,c
        jp hex

pause:  ld b,8
        jp vdp_wait

sn_write:
        out (SOUND),a
        ret

read_line:
        ld a,c
        cp 10
        jr z,.modifiers
        out (COLUMN),a
        in a,(KEYS_HIGH)
        rlca
        rlca
        rlca
        rlca
        and $F0
        ld h,a
        in a,(KEYS_LOW)
        and 15
        or h
        ret
.modifiers:
        in a,(MODIFIERS)
        and 15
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

key_wanted: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$08,$07

t_title: db "VITRINE TEST ROM - PV-2000",13,13,"RAM ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_tape: db 13,"CASSETTE BITS ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",13,0

        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/font.asm"
