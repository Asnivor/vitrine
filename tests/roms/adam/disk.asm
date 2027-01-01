; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A disk drive of every board but the one for 1.44 MB: see drive.asm.
RATED   equ $04                 ; a sixteenth of the 6803's own clock
        include "drive.asm"
