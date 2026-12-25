; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The 8048 that turns the Victor 9000's disks, only far enough to show that it runs: both motors stay stopped, and the
; first two lines from the processor (port 1) go back to it turned over (port 2, bits 6 and 7).
        cpu mcs48
        org 0
        mov a,#$FF
        outl p1,a
.next:
        in a,p1
        cpl a
        rr a
        rr a
        anl a,#$C0
        orl a,#$0A
        outl p2,a
        jmp .next
