; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A disk drive of the board for 1.44 MB, whose 6803 runs twice as fast: see drive.asm.
RATED   equ $0C                 ; the clock that comes in from the board
        include "drive.asm"
