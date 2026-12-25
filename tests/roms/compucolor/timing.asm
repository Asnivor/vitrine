; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; 32 bytes in the place of V6.78's timing PROM, which our ROM only reads and shows.
        cpu z80
        org $0000
        db "OUR OWN TIMING PROM, 32 BYTES IN"
