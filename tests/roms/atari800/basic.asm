; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What stands for the 8K at A000: a letter for the BASIC, and 8K further one for the XE Game System's game.
        org 0
        db "B"
        ds $1FFF,$FF
        db "G"
        ds $1FFF,$FF
