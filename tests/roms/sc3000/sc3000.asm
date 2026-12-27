; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for Sega's SC-3000, in the place of the SF-7000's 8K: the only ROM that is neither the
; machine's owner's nor in a cartridge. It tests the 64K, that behind the ROM too, and the picture's memory; shows the
; sixteen colours, sprites and each of the picture's modes; counts loops in a frame and the picture's interrupts; asks the
; uPD765 for its drive; plays the sound chip; and shows every key and stick, and how often the reset key was pressed,
; which is the processor's NMI.
        cpu z80
SOUND   equ $7F
VIDEO   equ $BE
VIDEOC  equ $BF
KEYS_A  equ $DC
KEYS_B  equ $DD
COLUMN  equ $DE
FDC     equ $E0
FDCDATA equ $E1
UNIT    equ $E4                 ; the SF-7000's 8255
VARS    equ $C000
RESETS  equ VARS+12
REPORT  equ $C100
STACK   equ $F000
LOW_RUN equ $E000
LOW_END equ $40
LOW_PORT equ UNIT+2
LOW_RAM equ $43                 ; the drive's motor off
LOW_ROM equ $03
KEYROW  equ 12
KEYLINES equ 16

        org 0
        di
        jp start
        org $0038
        jp vdp_tick
        org $0066
        push af
        ld a,(RESETS)
        inc a
        ld (RESETS),a
        pop af
        retn

start:  im 1
        ld a,$90                ; its port A reads, C writes
        out (UNIT+3),a
        ld a,LOW_ROM
        out (LOW_PORT),a
        ld d,$40
        ld c,$C0
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        ld a,e
        push af
        ld a,$92                ; the keyboard's columns out, its lines in
        out (COLUMN+1),a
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
        ld hl,t_low
        call print
        call lowram
        ld a,c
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

        ld hl,t_disk
        call print
        ld a,$09                ; the controller reset, the motor on
        out (LOW_PORT),a
        ld a,$01
        out (LOW_PORT),a
        ld b,30
        call vdp_wait
        call fdc_test
        ld a,LOW_ROM
        out (LOW_PORT),a
        ld hl,t_sound
        call print
        call sn_play
        ld hl,t_done
        call print
keys:   call keys_look
        ld hl,(KEYROW-1)*32+28
        ld (CURSOR),hl
        ld hl,(RPTR)            ; the report has no need of it
        ld a,(RESETS)
        call hex
        ld (RPTR),hl
        jr keys

pause:  ld b,8
        jp vdp_wait

sn_write:
        out (SOUND),a
        ret

; each column has a line of eight and one of four
read_line:
        ld a,c
        srl a
        out (COLUMN),a
        in a,(KEYS_A)
        cpl
        ret nc
        in a,(KEYS_B)
        cpl
        and 15
        ret

key_wanted: db $FF,$01,$FF,$01,$FF,$01,$FF,$01,$EF,$01,$6F,$09,$6F,$0F,$FF,$0F

t_title: db "VITRINE TEST ROM - SC-3000",13,13,"RAM ",0
t_low:  db 13,"BEHIND THE ROM ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_interrupts: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_disk: db 13,"DISK CONTROLLER ",0
t_sound: db 13,"SOUND ",0
t_done: db "DONE",13,0

        include "../common/z80_ram_test.asm"
        include "../common/lowram.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_sn76489.asm"
        include "../common/z80_upd765.asm"
        include "../common/font.asm"
