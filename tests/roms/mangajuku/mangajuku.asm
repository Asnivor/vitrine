; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own in place of the ROM in the Denshi Mangajuku's processor: sums, both kinds of timer against each
; other, the serial port's time for a byte, a design cartridge by its window, a tone, the pen in the middle, the seven
; keys beside the display, and the switch that asks for the pen to be adjusted.
; python tools/testrom/asm.py tests/roms/mangajuku/mangajuku.asm tests/roms/mangajuku/mangajuku.bin --size 0x2000

        cpu h8300

        org 0
        dwbe start
        ds 28, $FF
        dwbe through                    ; at 001Eh, for jsr @@
        dwbe tick
        ds 46, $FF

        org $0050
start:
        mov.w #$FF80, sp
        ldc #0, ccr
        jsr set_up
        mov.w #title, r1
        jsr print

; ---- the processor ----
        mov.b #$7F, r0l
        add.b #1, r0l
        bvs .past1
        jsr fault
.past1:
        bmi .past2
        jsr fault
.past2:
        mov.b #$38, r0l
        add.b #$45, r0l
        daa r0l
        cmp.b #$83, r0l
        beq .past3
        jsr fault
.past3:
        mov.b #$12, r0l
        mov.b #$34, r0h
        sub.b r0h, r0l
        bcs .past4
        jsr fault
.past4:
        das r0l
        cmp.b #$78, r0l
        beq .past5
        jsr fault
.past5:
        mov.w #200, r1
        mov.b #100, r2l
        mulxu r2l, r1
        mov.w #20000, r2
        cmp.w r2, r1
        beq .past6
        jsr fault
.past6:
        mov.w #1000, r1
        mov.b #7, r2l
        divxu r2l, r1
        mov.w #$068E, r2                ; 142, and 6 left
        cmp.w r2, r1
        beq .past7
        jsr fault
.past7:
        mov.w #$1234, r1                ; a difference of two bytes keeps Z
        cmp.b #$34, r1l
        subx #$12, r1h
        beq .past8
        jsr fault
.past8:
        mov.b #$81, r1l
        shar r1l
        rotxl r1l
        cmp.b #$81, r1l
        beq .past9
        jsr fault
.past9:
        mov.w #$FC40, r1
        mov.b #0, r2l
        mov.b r2l, @r1
        bset #5, @r1
        mov.b @$FC40, r2l
        cmp.b #$20, r2l
        beq .past11
        jsr fault
.past11:
        bld #5, r2l
        bist #0, r2l
        bst #1, r2l
        cmp.b #$22, r2l
        beq .past12
        jsr fault
.past12:
        mov.w #title, r5
        mov.w #$FC40, r6
        mov.b #9, r4l
        eepmov
        mov.w @$FC40, r1
        mov.w @title, r2
        cmp.w r2, r1
        beq .past13
        jsr fault
.past13:
        mov.w #$FC49, r1
        cmp.w r1, r6
        beq .past14
        jsr fault
.past14:
        sub.w r3, r3
        jsr @@$1E
        mov.w r3, r3
        bne .past15
        jsr fault
.past15:
        mov.w #processor_ok, r1
        mov.w #processor_bad, r2
        jsr verdict

; ---- the second byte timer against the free-running one ----
        mov.b #$13, r0l                 ; every 2048 states, cleared by B
        mov.b r0l, @$FFD0:8
        mov.b #249, r0l                 ; B at the end of 250 counts: 64 ms
        mov.b r0l, @$FFD3:8
        mov.b #0, r0l
        mov.b r0l, @$FFD4:8
        mov.b @$FFD1:8, r0l
        mov.b #0, r0l
        mov.b r0l, @$FFD1:8
        mov.w @TICKS, r1
.count:
        btst #7, @$FFD1:8
        beq .count
        mov.w @TICKS, r0
        sub.w r1, r0
        add.b #-5, r0l
        cmp.b #3, r0l
        bcs .timed
        jsr fault
.timed:
        mov.w #timer_ok, r1
        mov.w #timer_bad, r2
        jsr verdict

; ---- the serial port: ten bits at 2400 a second, by eight ----
        mov.b #0, r0l
        mov.b r0l, @$FFDA:8
        mov.b r0l, @$FFD8:8
        mov.b #$67, r0l
        mov.b r0l, @$FFD9:8
        mov.b #$20, r0l
        mov.b r0l, @$FFDA:8
        mov.w @TICKS, r1
        mov.b #8, r2l
.send:
        btst #7, @$FFDC:8
        beq .send
        mov.b r2l, @$FFDB:8
        bclr #7, @$FFDC:8
        dec r2l
        bne .send
.sent:
        btst #2, @$FFDC:8
        beq .sent
        mov.w @TICKS, r0
        sub.w r1, r0
        add.b #-2, r0l
        cmp.b #3, r0l
        bcs .rated
        jsr fault
.rated:
        mov.w #serial_ok, r1
        mov.w #serial_bad, r2
        jsr verdict

; ---- a design cartridge ----
        mov.w #no_design, r1
        btst #6, @$FFBE:8
        bne .without
        mov.b #0, r0l
        mov.b r0l, @$FF86
        mov.w #$8040, r5
        mov.w #$FC40, r6
        mov.b #16, r4l
        bset #0, @$FFB7:8
        eepmov
        bclr #0, @$FFB7:8
        mov.w #$FC40, r1
.without:
        jsr print

; ---- the batteries ----
        mov.w #battery_ok, r1
        btst #4, @$FFBE:8               ; low if they are good
        beq .good
        mov.w #battery_bad, r1
.good:
        jsr print

; ---- a tone ----
        mov.b #$06, r0l
        mov.b r0l, @$FFC9:8
        mov.w #20, r0
        jsr wait
        mov.b #$05, r0l
        mov.b r0l, @$FFC9:8

; ---- the pen and the keys ----
        mov.w #touch, r1
        jsr print
        mov.b #0, r5h                   ; keys seen
        sub.w r6, r6                    ; the pen was in the middle: 1, and 2 when that is said
look:
        mov.b #$09, r0l
        mov.b r0l, @$FFBB:8
        mov.b #2, r0l
        jsr convert
        mov.b r0l, r3l                  ; across
        cmp.b #10, r3l
        bcs switch
        mov.b #$06, r0l
        mov.b r0l, @$FFBB:8
        mov.b #0, r0l
        jsr convert
        cmp.b #10, r0l                  ; let go in between
        bcs switch
        cmp.b #44, r0l                  ; above the display
        bcs above
        cmp.b #44, r3l
        bcs left
        cmp.b #204, r3l
        bcc right
        cmp.b #104, r0l                 ; line 60
        bne switch
        cmp.b #124, r3l                 ; column 80
        bne switch
        mov.b r6l, r6l                  ; only once
        bne switch
        mov.b #1, r6l
        bra switch
left:
        bset #5, r5h
        bra switch
right:
        bset #6, r5h
        bra switch
above:
        add.b #-44, r3l
        mov.b #0, r3h
        mov.b #32, r0l
        divxu r0l, r3
        bset r3l, r5h
switch:
        cmp.b #$7F, r5h
        bne .no_keys
        mov.w #keys_ok, r1
        jsr print
        mov.b #0, r5h
.no_keys:
        cmp.b #1, r6l
        bne .no_pen
        mov.w #pen_ok, r1
        jsr print
        mov.b #2, r6l
.no_pen:
        btst #2, @$FFBA:8
        bne look
        mov.w #adjust_ok, r1
        jsr print
        mov.w #end, r1
        jsr print
.done:
        sleep
        bra .done

; Channel r0l to r0l.
convert:
        or #$20, r0l
        mov.b r0l, @$FFE8:8
.wait:
        mov.b @$FFE8:8, r1l
        btst #7, r1l
        beq .wait
        and #7, r0l
        mov.b r0l, @$FFE8:8
        mov.b #2, r1l
        mulxu r1l, r0
        mov.w #$FFE0, r1
        add.w r0, r1
        mov.b @r1, r0l
        rts

through:
        adds #1, r3
        rts

title:          db "MANGAJUKU TEST", 0
        align 2
processor_ok:   db "PROCESSOR OK", 0
processor_bad:  db "PROCESSOR FAIL", 0
timer_ok:       db "TIMERS OK", 0
timer_bad:      db "TIMERS FAIL", 0
serial_ok:      db "SERIAL OK", 0
serial_bad:     db "SERIAL FAIL", 0
no_design:      db "NO DESIGN", 0
battery_ok:     db "BATTERIES OK", 0
battery_bad:    db "BATTERIES FAIL", 0
touch:          db "TOUCH THE PANEL", 0
keys_ok:        db "KEYS OK", 0
pen_ok:         db "PEN OK", 0
adjust_ok:      db "SWITCH OK", 0
end:            db "END", 0
        align 2
        include "screen.asm"
