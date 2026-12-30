; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Neo6502, the part in the kernel's place, at FC00: the way to the test program, which
; is in BASIC's place, and the page of vectors.
        cpu 65c02
        org $FC00
start:  jmp $0800
stop:   rti

        ds $FFFA-stop-1,$FF
        dw stop,start,stop
