; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The disc of the VIS's test: two sectors, the first with a line of text for the ROM to show.
        cpu 8086
        org 0
        db "THE DISC'S OWN WORDS",0
        ds 2027,$11
        ds 2048,$22
