; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; For test ROMs on an 8080, or on a Z80 as an 8080: text whose place and letters follow the call.
;       call say
;       db column, line, "TEXT", 0
; It goes on after the 0, and keeps every register but the flags. CURSOR is the word that putc writes at.
say:    ex (sp),hl
        push de
        ld e,(hl)
        inc hl
        ld d,(hl)
        inc hl
        ex de,hl
        ld (CURSOR),hl
        ex de,hl
        call print
        pop de
        ex (sp),hl
        ret
