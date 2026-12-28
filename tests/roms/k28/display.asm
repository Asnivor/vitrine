; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our program for the K-2-8's SMC1112. At first every bar is dark. The timer's interrupts then clear the display, and from there
; on each message of the TMS1400 is moved into it: one bar pattern for each common.
; Cell 0 of the RAM has the interrupts that the timer still has to give.

        cpu smc1102
        org 0
        ds $380, $0F

; ---- page 14: the interrupts ----
        org $380
        ldx 0
        tcy 0
        mnez
        br count
        tka
        br show
count:  dman
        tam
        cla
show:   tasr
        tsg 0
        tasr
        tsg 1
        tasr
        tsg 2
        tasr
        tsg 3
held:   knez                    ; until the message is taken back
        br held
        inten
        intrtn

; ---- page 15: the start ----
        org $3C0
        tcy 15
        tya
        tasr
        tasr
        tasr
        tasr
        tasr
        tasr
        tasr
        tasr
        tsg 0
        tsg 1
        tsg 2
        tsg 3
        ldx 0
        tcy 0
        tcmiy 4
        tcy 3                   ; by the timer, every 512 clocks
        tya
        selin
        tcy 8
        tya
        tmset
        inten
wait:   ldx 0
        tcy 0
        mnez
        br wait
        intdis
        cla                     ; by the line
        selin
        inten
idle:   br idle
