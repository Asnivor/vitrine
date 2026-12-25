; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our letters (../common/font.asm) for the Ivel Ultra: the first six dots of each row from bit 2 up, the last in bit 1. The
; Yugoslav set comes first, with a line under each letter to tell the two apart. Each set starts 256 bytes in, so that @ comes
; first and space after _.
        font 8, mirror, raised, ruled
        font 8, mirror, raised, ruled
        font 8, mirror, raised, ruled
        font 8, mirror, raised, ruled
        font 8, mirror, raised
        font 8, mirror, raised
        font 8, mirror, raised
        font 8, mirror, raised
        font 8, mirror, raised
