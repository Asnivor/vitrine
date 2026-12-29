; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; In place of a game's cartridge: a program that calls one in the cartridge's second half from the processor's RAM, and
; reads a design cartridge at the same time.
; python tools/testrom/asm.py tests/roms/mangajuku/game.asm tests/roms/mangajuku/game.bin --size 0x10000 --scattered

        cpu h8300

        org 0
        dwbe start
        ds 30, $FF
        dwbe tick
        ds 46, $FF

        org $0050
start:
        mov.w #$FF80, sp
        ldc #0, ccr
        jsr set_up
        mov.w #title, r1
        jsr print
        mov.w #carried, r5
        mov.w #$FC80, r6
        mov.b #carried_end-carried, r4l
        eepmov
        sub.w r3, r3
        orc #$80, ccr
        mov.b #1, r0l
        jsr $FC80
        andc #$7F, ccr
        mov.w #$4321, r2
        cmp.w r2, r3
        beq .right
        jsr fault
.right:
        mov.w #window_ok, r1
        mov.w #window_bad, r2
        jsr verdict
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
        mov.w #end, r1
        jsr print
.done:
        sleep
        bra .done

; Runs at FC80h: the window's number is in r0l.
carried:
        mov.b r0l, @$FF84
        jsr 0
        mov.b #0, r0l
        mov.b r0l, @$FF84
        rts
carried_end:

title:          db "GAME CARTRIDGE", 0
window_ok:      db "WINDOW OK", 0
window_bad:     db "WINDOW FAIL", 0
no_design:      db "NO DESIGN", 0
end:            db "END", 0
        align 2
        include "screen.asm"

; ---- the second half, which the processor sees at 0000h ----
        org $8000
        mov.w #$4321, r3
        rts
