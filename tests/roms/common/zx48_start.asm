; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What this file's ROMs begin with: the RAM test, a clear screen, the title and the log.
; Falls into what follows it, with interrupt mode 1 and interrupts off.
begin:  ld a,7
        out ($FE),a
; ---- memory, before there is a stack ----
        ld hl,$4000
        ld de,$C000
        exx
        ld hl,$4000
        ld de,$C000
        exx
        ld ix,.tested
        jp ramtest
.tested:
        ld sp,STACK
        push af
        ld hl,$4000
        ld de,$4001
        ld bc,$17FF
        ld (hl),0
        ldir
        inc hl
        inc de
        ld (hl),$38             ; black on white
        ld bc,$02FF
        ldir
        ld hl,LOG
        ld de,LOG+1
        ld bc,$063F             ; and the variables
        ld (hl),0
        ldir
        ld hl,LOG
        ld (LOGP),hl
        im 1
        ld hl,t_title
        call print
        ld hl,t_ram
        call print
        pop af
        call verdict
