; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Spectravideo SVI-318 and SVI-328, in the place of their 32K. It tests the RAM, that of each
; bank and the picture's memory; shows the sixteen colours, sprites and each of the picture's modes; counts loops in a
; frame and the picture's interrupts; asks for the SV-801's disk controller; plays each part of the AY, whose port B
; chooses the banks, and clicks; and shows every key and stick.
        cpu z80
VIDEO   equ $80                 ; to write; four more to read
VIDEOC  equ $81
AY_SELECT equ $88
AY_DATA equ $8C
AY_READ equ $90
PPI     equ $94                 ; to write; four more to read
DISK    equ $30
AYPORTS equ $80                 ; the AY's port B out, its port A in
FIELD   equ 1
VARS    equ $C000
REPORT  equ $C100
FAR_RUN equ $F000
FAR_PORT equ AY_DATA            ; with the AY's register 15 selected
FAR_ROM equ $FF
STACK   equ $FF00
KEYROW  equ 15
KEYLINES equ 13

        org 0
        di
        jp start
        org $0038
        jp vdp_tick

start:  im 1
        ld a,15                 ; every bank off
        out (AY_SELECT),a
        ld a,$FF
        out (AY_DATA),a
        ld a,7
        out (AY_SELECT),a
        ld a,AYPORTS|$3F
        out (AY_DATA),a
        ld a,$92                ; the 8255: A and B in, C out
        out (PPI+3),a
        ld a,$10                ; the tape's motor off
        out (PPI+2),a
        ld d,$C0
        ld c,$40
        ld ix,.done
        jp ram_test
.done:  ld a,e
        exx
        ld e,a
        ld d,2                  ; the upper half of the 64K card, where the stack would be
        exx
        ld hl,$8000
        ld a,15
        out (AY_SELECT),a
        ld a,$FB
        out (AY_DATA),a
        ld (hl),$5A
        ld a,$FF                ; is it another memory than the one that is there without it?
        out (AY_DATA),a
        ld (hl),$A5
        ld a,$FB
        out (AY_DATA),a
        ld a,(hl)
        cp $5A
        jr nz,.upper
        ld d,$80
        ld c,$80
        ld ix,.tested
        jp ram_test
.tested: ld a,e
        exx
        ld d,a
        exx
.upper: ld a,$FF
        out (AY_DATA),a

        ld sp,STACK
        exx
        push de
        ld hl,REPORT
        ld (RPTR),hl
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        pop bc
        pop hl
        push bc
        push hl
        ld a,l
        or a
        call verdict
        ld hl,t_8000
        call print
        ld a,$FF
        ld d,$80
        ld c,$40
        call far_test
        call far_say
        ld hl,t_21
        call print
        ld a,$FD
        ld d,0
        ld c,$80
        call far_test
        call far_say
        ld hl,t_31
        call print
        ld a,$F7
        ld d,0
        ld c,$80
        call far_test
        call far_say
        ld hl,t_22
        call print
        pop af                  ; what D' had
        call far_say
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

        ld hl,t_disk
        call print
        ld a,1                  ; drive A and its motor
        out (DISK+4),a
        ld a,$55
        out (DISK+1),a
        ld b,40
.wait:  djnz .wait
        in a,(DISK+1)
        cp $55
        ld hl,t_none
        jr nz,.none
        ld c,DISK
        call wd_test
        jr .sound
.none:  call print

.sound: ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,300               ; the key's click
.click: ld a,l
        rrca
        and $80
        or $10
        out (PPI+2),a
        ld b,120
.half:  djnz .half
        dec hl
        ld a,h
        or l
        jr nz,.click
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

ay_write:
        push af
        ld a,e
        out (AY_SELECT),a
        pop af
        out (AY_DATA),a
        ret
ay_read:
        ld a,e
        out (AY_SELECT),a
        in a,(AY_READ)
        ret
wait:   jp vdp_wait

; eleven rows, then the sticks and their buttons
read_line:
        ld a,c
        cp 11
        jr z,.sticks
        jr nc,.buttons
        or $10
        out (PPI+2),a
        in a,(PPI+5)
        cpl
        ret
.sticks: ld a,14
        out (AY_SELECT),a
        in a,(AY_READ)
        cpl
        ret
.buttons: in a,(PPI+4)
        cpl
        and $30
        ret

vdp_write:
        out (VIDEO),a
        ret
vdp_read:
        in a,(VIDEO+4)
        ret
vdp_command:
        out (VIDEOC),a
        ret
vdp_status:
        in a,(VIDEOC+4)
        ret

key_wanted: ds 12,$FF
        db $30

t_title: db "VITRINE TEST ROM - SVI",13,13,"RAM ",0
t_8000: db ", AT 8000 ",0
t_21:   db 13,"BANK 21 ",0
t_31:   db ", 31 ",0
t_22:   db ", 22 ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_disk: db 13,"DISK CONTROLLER ",0
t_ay:   db 13,"AY ",0
t_done: db ", DONE",13,0

        include "../common/z80_ram_test.asm"
        include "../common/z80_far.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_wd.asm"
        include "../common/font.asm"
