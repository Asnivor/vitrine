; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of ours for the PocketStation as a card holds it: its title, and Thumb code that plays a tone for a tenth of a
; second and reads the second letter of its title through the whole card, a halfword at a time.
; python tools/testrom/asm.py tests/roms/pockstat/program.asm tests/roms/pockstat/program.bin --size 0x2000

        cpu arm7tdmi
        org $02000000
        db "SC",$11,1
        db "VITRINE TEST",0
        align 64
        ds 16
        dw 1                            ; a picture for the list
        db "MCX0"
        dw 1
        ds 4
        word start+1
        ds $180-$60
        cpu thumb
start:  push r4,lr
        ldr r1,.timer
        mov r0,#99                      ; 4 MHz by 32 by 100 by two halves: 625 Hz
        str r0,[r1,#0]
        str r0,[r1,#4]
        mov r0,#5
        str r0,[r1,#8]
        ldr r2,.sound
        mov r0,#$20
        str r0,[r2,#8]
        mov r0,#1
        str r0,[r2,#16]
        ldr r4,.long
.wait:  sub r4,#1
        bne .wait
        mov r0,#0
        str r0,[r1,#8]
        str r0,[r2,#16]
        ldr r1,.mark
        ldrh r0,[r1,#0]
        lsr r0,r0,#8
        pop r4
        pop r3
        bx r3
        align 4
.timer: db $20,$00,$80,$0A
.sound: db $00,$00,$80,$0D
.long:  db $40,$9C,$00,$00              ; 40000 by ten cycles or so
.mark:  db $00,$20,$00,$08
