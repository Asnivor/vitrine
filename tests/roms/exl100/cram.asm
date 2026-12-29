; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A program for the Exelmemoire's memory, with the mark that starts it. It goes to our ROM in the same cartridge (cros.asm).

        cpu tms7000
        org $8000
        db $AA
        br @$D010
