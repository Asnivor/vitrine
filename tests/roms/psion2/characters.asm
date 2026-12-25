; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The character generator of the display's chip: sixteen bytes to a character, five dots in the bits 4 to 0.
        org 0
        ds $200
        font 16, narrow
        ds $1000-$
