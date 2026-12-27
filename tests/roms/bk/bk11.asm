; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Elektronika BK-0011M, which starts at $C000. The same 8K goes in every socket.

        cpu pdp11
BIG     equ 1
        org $C000
        include "body.asm"
