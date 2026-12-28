; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own boot ROM for testing the LaserActive with a LaserDisc, 8K. The second processor has the disc of
; laserdisc.py started, goes to a picture by its number, has it stop at another, takes one step, and plays on until a
; code on the disc itself stops it. That picture stays, behind the text.
        include "laser_console.asm"

sub:    lea IN,a0
        lea OUT,a1
        lea SANSWER+2,a2
        clr.w SANSWER
        move.b #$80,(a0)
; a LaserDisc is in, and it doesn't turn yet
        move.b 4(a1),d0
        lsl.w #8,d0
        move.b 16(a1),d0
        bsr give
; it starts: its kind and its side
        move.b #$05,4(a0)
.spin:  move.b 12(a1),d0
        bmi .spin
        move.b 4(a1),d0
        lsl.w #8,d0
        move.b 6(a1),d0
        bsr give
; the console's picture before the disc's first field, both sounds
        move.b #$C0,2(a0)
        move.b #$02,24(a0)
        move.b #$FF,30(a0)
        move.b #$FC,52(a0)
        move.b #$40,54(a0)      ; a quarter of the backdrop
        move.b #$02,60(a0)
        move.b #$40,62(a0)      ; the analogue one a little softer
; to picture 50, to stand there
        move.b #$06,12(a0)
        move.b #$00,16(a0)
        move.b #$00,18(a0)
        move.b #$50,20(a0)
        move.b #$35,4(a0)
.seek:  move.b 12(a1),d0
        bmi .seek
        lsl.w #8,d0
        move.b 48(a1),d0
        bsr give
; on, up to picture 60
        move.b #$07,12(a0)
        move.b #$60,20(a0)
        move.b #$05,4(a0)
.play:  move.b 18(a1),d0
        beq .play
        lsl.w #8,d0
        move.b 48(a1),d0
        bsr give
; one more
        move.b #$21,6(a0)
.step:  move.b 14(a1),d0
        cmp.b #$20,d0
        bne .step
        lsl.w #8,d0
        move.b 48(a1),d0
        bsr give
; and on, until the disc says to stop: its picture 101
        move.b #$00,6(a0)
.code:  move.b 18(a1),d0
        beq .code
        lsl.w #8,d0
        move.b 14(a1),d0
        bsr give
        move.b 46(a1),d0
        lsl.w #8,d0
        move.b 48(a1),d0
        bsr give
.stop:  bra .stop

names:  dwbe t_disc,t_spin,t_seek,t_stop,t_step,t_code,t_where
t_title: db 10,"VITRINE LASERDISC TEST",10,0
t_disc: db 10,"THE DISC       ",0
t_spin: db 10,"KIND, SIDE     ",0
t_seek: db 10,"TO PICTURE 50  ",0
t_stop: db 10,"IT STOPS AT 60 ",0
t_step: db 10,"ONE MORE       ",0
t_code: db 10,"THE DISC STOPS ",0
t_where: db 10,"AT PICTURE     ",0
        include "laser_end.asm"
