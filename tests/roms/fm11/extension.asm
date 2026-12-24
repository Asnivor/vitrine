; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What stands in the place of the FM-11AD2's second display ROM: display.asm shows its name if it is there.
        cpu 6809
        org $B000
        db "EXTENSION ROM",0
