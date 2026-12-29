; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own boot ROM for testing the LaserActive's player, 8K. The second processor asks the player's registers:
; that inputs wait until they are let through, that the disc of disc.asm is found and starts, what is on it, a seek, a
; point to stop at, and an error. The page ends in the console's RAM as well, as bytes.
        include "laser_console.asm"

sub:    lea IN,a0
        lea OUT,a1
        lea SANSWER+2,a2
        clr.w SANSWER
; an input waits, and is let through
        move.b #$00,(a0)
        move.b #$12,14(a0)
        move.b 22(a1),d0        ; not yet
        lsl.w #8,d0
        move.b #$80,(a0)
        move.b 22(a1),d0
        bsr give
; the disc is in: its kind, and what is known of it
        move.b 4(a1),d0
        lsl.w #8,d0
        move.b 16(a1),d0
        bsr give
; it starts, and is ready
        move.b #$05,4(a0)
        move.b 12(a1),d0        ; busy, with the tray closed
        lsl.w #8,d0
.spin:  move.b 12(a1),d0
        bmi .spin
        bsr give
; its first and last track, and the kind of the first
        move.b #$A0,10(a0)
        move.b 38(a1),d0
        lsl.w #8,d0
        move.b #$01,10(a0)
        move.b 34(a1),d0
        bsr give
; to 2 seconds and 5 blocks
        move.b #$02,12(a0)
        move.b #$00,18(a0)
        move.b #$02,20(a0)
        move.b #$05,22(a0)
        move.b #$25,4(a0)
        move.b 12(a1),d0        ; it seeks
        lsl.w #8,d0
.seek:  move.b 12(a1),d0
        bmi .seek
        bsr give
; and it stops at 2 seconds and 20 blocks
        move.b #$03,12(a0)
        move.b #$20,22(a0)
.play:  move.b 18(a1),d0        ; the errors say so
        beq .play
        lsl.w #8,d0
        move.b #$00,10(a0)
        move.b 40(a1),d0        ; the block
        bsr give
; a request that there isn't
        move.b #$28,4(a0)
        move.b 14(a1),d0
        lsl.w #8,d0
        move.b 18(a1),d0
        bsr give
.stop:  bra .stop

names:  dwbe t_hold,t_disc,t_spin,t_tracks,t_seek,t_stop,t_error
t_title: db 10,"VITRINE LASERACTIVE TEST",10,0
t_hold: db 10,"HELD BACK      ",0
t_disc: db 10,"THE DISC       ",0
t_spin: db 10,"IT STARTS      ",0
t_tracks: db 10,"TRACKS, KIND   ",0
t_seek: db 10,"A SEEK         ",0
t_stop: db 10,"IT STOPS AT    ",0
t_error: db 10,"NO SUCH THING  ",0
        include "laser_end.asm"
