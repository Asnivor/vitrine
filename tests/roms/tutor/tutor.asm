; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Tomy Tutor, Pyuuta and Pyuuta Jr: 16K in the place of the system's ROM (its first half where that
; has 32K). It tests the processor's own memory and the video chip's, counts the loops of a frame, tries the decrementer, the
; BASIC ROM's switch, the sound, the printer's port and the tape's lines, goes through the video chip's modes, and then shows
; the rows of the keyboard, both as the Tutor has them and as the Jr does.
        cpu tms9900
VDATA   equ $E000
VCTRL   equ $E002
VREAD   equ VDATA
VSTATUS equ VCTRL
BASIC   equ $E108               ; written: BASIC's ROM at 8000h
CART    equ $E10C               ; the cartridge there
SOUND   equ $E200
PRINT   equ $E810
STROBE  equ $E840
TAPEOUT equ $EE00               ; 20h further on for the other level, and so with the motor
TAPEMOTOR equ $EE80
KEYS    equ $EC00               ; on the serial bus, eight rows of eight
CELLS   equ $1800

        org 0
        include "../common/tms9995.asm"

video:                          ; whose interrupt isn't connected
start:  limi 0
        li r10,STACK
        bl @ownmemory
        mov r5,r7
        bl @videotest
        mov r5,r8
        bl @videostart

        li r1,t_title
        bl @lineat
        li r1,t_own
        bl @lineat
        mov r7,r5
        bl @verdict
        li r1,t_video
        bl @lineat
        mov r8,r5
        bl @verdict

        li r1,t_loops           ; from this ROM, and in the processor's own memory
        bl @lineat
        bl @count
        mov r3,r0
        bl @hexspace
        li r2,LOOP
        bl @countat

        li r1,t_timer
        bl @lineat
        li r7,671               ; a thousand times a second
        bl @decrementer

        li r1,t_roms            ; what is in the other places for a ROM
        bl @lineat
        mov @$4000,r0
        bl @hexspace
        movb r0,@BASIC
        mov @$8000,r0
        bl @hexspace
        movb r0,@CART
        mov @$8000,r0
        bl @hexspace

        li r1,t_sound
        bl @lineat
        bl @tones
        li r1,t_good
        bl @print

; ---- a line to the printer, and the tape's motor and output ----
        li r1,t_title+2
.letter: movb *r1+,r0
        jeq .printed
        bl @printer
        jmp .letter
.printed: li r0,$0D00
        bl @printer
        li r0,$0A00
        bl @printer
        movb r0,@TAPEMOTOR
        li r3,100
.wave:  movb r0,@TAPEOUT
        li r2,200
.low:   dec r2
        jne .low
        movb r0,@TAPEOUT+$20
        li r2,200
.high:  dec r2
        jne .high
        dec r3
        jne .wave
        movb r0,@TAPEMOTOR+$20

        bl @spritetest
        mov r0,r8
        li r1,t_sprites
        bl @lineat
        mov r8,r0
        bl @hexbyte
        li r3,20
        bl @wait
        bl @modes

; ---- what is pressed, for ever ----
        li r1,t_keys
        bl @lineat
.again: li r1,t_matrix
        bl @lineat
        li r12,KEYS
.row:   stcr r0,8
        bl @hexbyte
        bl @space
        ai r12,16
        ci r12,KEYS+128
        jne .row
        li r1,t_junior
        bl @lineat
        li r6,$E800
.rowjr: movb *r6,r0
        bl @hexbyte
        bl @space
        ai r6,$0200
        ci r6,$F000
        jne .rowjr
        bl @nextframe
        jmp .again

; R0's high byte
printer: movb r0,@PRINT
        li r2,$8000
        movb r2,@STROBE
        clr r2
        movb r2,@STROBE
        rt
        include "../common/text9900.asm"
        include "../common/tms9918_9900.asm"
        include "../common/sn76489_9900.asm"

t_title: dwbe 0
        db "VITRINE TEST ROM - TOMY TUTOR",0
        align 2
t_own:  dwbe 64
        db "OWN MEMORY   ",0
        align 2
t_video: dwbe 96
        db "VIDEO MEMORY ",0
        align 2
t_loops: dwbe 128
        db "LOOPS        ",0
        align 2
t_timer: dwbe 160
        db "DECREMENTER  ",0
        align 2
t_roms: dwbe 192
        db "OTHER ROMS   ",0
        align 2
t_sound: dwbe 224
        db "SOUND        ",0
        align 2
t_sprites: dwbe 256
        db "SPRITES      ",0
        align 2
t_keys: dwbe 320
        db "KEYS, AND THE JR S",0
        align 2
t_matrix: dwbe 352
        db 0
        align 2
t_junior: dwbe 384
        db 0
        align 2
letters: font 8
        ds $3FFE-$,$FF
        dwbe $1234
        dwbe $4000              ; the second half, as BASIC's ROM too
        ds $8000-$,$55
