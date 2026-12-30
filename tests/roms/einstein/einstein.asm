; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Tatung Einstein and the Einstein 256, in the place of their MOS. It tests the RAM, that
; under the ROM and the picture's memory; shows the sixteen colours, sprites and each of the picture's modes; counts loops
; in a frame, the CTC's interrupts and those of the 256's picture; asks for the disk controller, the serial port and the
; joysticks' ADC; plays each part of the AY; and shows every key and the sticks' switches.
        cpu z80
VIDEO   equ $08
VIDEOC  equ $09
SERIAL  equ $10
DISK    equ $18
KEYSTATUS equ $20
DRIVES  equ $23
ROMSWITCH equ $24               ; whatever touches it turns the ROM on or off
MODELPORT equ $26               ; the 256's switches: bit 7 low
CTC     equ $28
ADC     equ $38
PICTUREMASK equ $80             ; the 256's
AYPORTS equ $40                 ; the AY's port A out, its port B in
FIELD   equ 1
VARS    equ $C000
IS256   equ VARS+$30
TIMES   equ VARS+$31
SLOW    equ VARS+$32
key_wanted equ VARS+$40
REPORT  equ $C100
VECTORS equ $C400
LOW_RUN equ $C600
LOW_END equ $80
LOW_PORT equ ROMSWITCH
LOW_RAM equ 0
LOW_ROM equ 0
STACK   equ $FF00
KEYROW  equ 16
KEYLINES equ 11

        org 0
        di
        jp start
        org $0066
        retn

start:  in a,(0)                ; the AY and the disk controller reset
        ld a,1
        out (KEYSTATUS),a       ; no interrupts but the CTC's
        out ($21),a
        out ($25),a
        out (PICTUREMASK),a
        ld d,$80
        ld c,$80
        ld ix,.done
        jp ram_test
.done:  ld sp,STACK
        push de
        ld hl,REPORT
        ld (RPTR),hl
        ld hl,keys_256
        ld de,key_wanted
        ld bc,KEYLINES
        ldir
        in a,(MODELPORT)
        and $80
        xor $80
        ld (IS256),a
        jr nz,.model
        ld (key_wanted+9),a     ; the TC-01's sticks have no switches but their buttons
        ld (key_wanted+10),a
.model: ld a,7
        out (2),a
        ld a,AYPORTS|$3F
        out (3),a
        call vdp_memory
        push af
        call vdp_screen
        ld hl,t_title
        call print
        ld a,(IS256)
        or a
        ld hl,t_256
        call nz,print
        ld hl,t_ram
        call print
        pop bc
        pop hl
        push bc
        ld a,l
        or a
        call verdict
        ld hl,t_under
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

        ld hl,t_ctc
        call print
        ld hl,VECTORS
        ld a,hi(VECTORS)
        ld i,a
        im 2
        ld de,ctc_time
        ld (VECTORS),de
        ld de,ctc_slow
        ld (VECTORS+6),de
        ld de,picture
        ld (VECTORS+$FE),de
        xor a
        ld (TIMES),a
        ld (SLOW),a
        out (CTC),a             ; the vectors
        ld a,$A7                ; a timer by 256, interrupts, a count of 0
        out (CTC),a
        xor a
        out (CTC),a
        ld a,$47                ; a counter of the 2 MHz clock
        out (CTC+2),a
        xor a
        out (CTC+2),a
        ld a,$C7                ; a counter of the counter before it, interrupts
        out (CTC+3),a
        ld a,125
        out (CTC+3),a
        ei
        ld b,32
        call vdp_wait
        di
        ld a,(TIMES)
        call hex
        ld a,' '
        call putc
        ld a,(SLOW)
        call hex
        ld a,3
        out (CTC),a
        out (CTC+3),a
        ld a,(IS256)
        or a
        jr z,.serial
        ld hl,t_picture
        call print
        xor a
        out (PICTUREMASK),a
        call vdp_interrupts
        ld a,1
        out (PICTUREMASK),a

.serial: ld hl,t_serial
        call print
        xor a                   ; into its commands wherever it was, then a reset
        out (SERIAL+1),a
        out (SERIAL+1),a
        out (SERIAL+1),a
        ld a,$40
        out (SERIAL+1),a
        ld a,$4E                ; 8 bits, no parity, by 16
        out (SERIAL+1),a
        ld a,$37                ; receive and transmit
        out (SERIAL+1),a
        in a,(SERIAL+1)
        call hex
        ld hl,t_adc
        call print
        ld c,4
.adc:   ld a,c
        out (ADC),a
        ld b,40
.wait:  djnz .wait
        in a,(ADC)
        call hex
        inc c
        ld a,c
        cp 8
        jr nz,.adc

        ld hl,t_disk
        call print
        ld a,1
        out (DRIVES),a
        ld c,DISK
        call wd_test
        xor a
        out (DRIVES),a

        ld hl,t_ay
        call print
        call ay_check
        call verdict
        ld hl,ay_song
        call ay_play
        ld hl,t_done
        call print
.keys:  call keys_look
        jr .keys

ctc_time:
        push hl
        ld hl,TIMES
        inc (hl)
        pop hl
        ei
        reti
ctc_slow:
        push hl
        ld hl,SLOW
        inc (hl)
        pop hl
        ei
        reti
picture:
        call vdp_tick
        reti

ay_write:
        push af
        ld a,e
        out (2),a
        pop af
        out (3),a
        ret
ay_read:
        ld a,e
        out (2),a
        in a,(2)
        ret
wait:   jp vdp_wait

; the AY's eight lines, then the keys and buttons that have bits of their own, then the 256's two sticks
read_line:
        ld a,c
        cp 8
        jr z,.own
        jr nc,.sticks
        ld a,14
        out (2),a
        push bc
        inc c
        ld b,c
        ld a,$7F
.shift: rlca
        djnz .shift
        pop bc
        out (3),a
        ld a,15
        out (2),a
        in a,(2)
        cpl
        ret
.own:   in a,(KEYSTATUS)
        cpl
        and $E3
        ret
.sticks: ld a,(IS256)
        or a
        ret z
        ld a,c
        cp 9
        in a,($30)
        jr z,.first
        in a,($32)
.first: cpl
        and $1F
        ret

keys_256: db $FD
        ds 7,$FF
        db $E3,$1F,$1F

t_title: db "VITRINE TEST ROM - EINSTEIN",0
t_256:  db " 256",0
t_ram:  db 13,13,"RAM ",0
t_under: db ", UNDER THE ROM ",0
t_video: db 13,"PICTURE MEMORY ",0
t_loops: db 13,"LOOPS IN A FRAME ",0
t_ctc:  db 13,"CTC IN 32 FRAMES ",0
t_picture: db 13,"INTERRUPTS IN 32 FRAMES ",0
t_serial: db 13,"SERIAL ",0
t_adc:  db ", STICKS ",0
t_disk: db 13,"DISK CONTROLLER ",0
t_ay:   db 13,"AY ",0
t_done: db ", DONE",13,0

        include "../common/lowram.asm"
        include "../common/z80_ram_test.asm"
        include "../common/z80_report.asm"
        include "../common/z80_vdp.asm"
        include "../common/z80_vdp_ports.asm"
        include "../common/z80_ay.asm"
        include "../common/z80_wd.asm"
        include "../common/font.asm"
