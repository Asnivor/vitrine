; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Model I's characters, 128 of eight lines of six dots. The LNW80's are the same, but its socket's lines are crossed.
        cpu z80
        org 0
        ds 256,$15
        font 8, narrow
        ds 256,$2A
