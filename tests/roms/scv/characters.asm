; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The Super Cassette Vision's 128 characters, which are in its picture chip: our letters, by their ASCII codes.
        cpu upd7801
        org 0
        ds $100
        font 8
        ds $400-$
