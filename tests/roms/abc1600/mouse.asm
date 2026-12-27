; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own for the ABC 99's other processor, the mouse's 8035 at 6 MHz. Its port 2 holds the keys'
; processor's reset (bit 5), its own serial output (bit 6) and the line that keeps the computer's characters from the
; keys' processor (bit 4): all are left high, as a reset puts them, so that the keys' processor runs and has the line
; to the computer for itself. There is no mouse to report.
        cpu mcs48
        org 0
start:
        orl p2,#$FF
        jmp start
