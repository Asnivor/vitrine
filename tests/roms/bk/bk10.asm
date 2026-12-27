; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Elektronika BK-0010 and BK-0010-01, which start at $8000. The same 8K goes in every socket.

        cpu pdp11
BIG     equ 0
        org $8000
        include "body.asm"
