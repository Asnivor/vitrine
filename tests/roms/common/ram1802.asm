; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The memory from the page BASE up to the page LIMIT at most, tested by a CDP1802 with its registers alone. It is put into
; the program where it runs, and goes on behind it. First every page has its number written, from the top down, so that the
; first that doesn't hold its own is where the memory ends or repeats itself. Then every byte holds both halves of its
; address, then the opposite, and is left at nought.
; Gives RB: the page after the last in its high half, and the bits that were wrong in its low one. Changes RA, RC and RD.

        ldi LIMIT-1
        phi ra
        ldi 0
        plo ra
        plo rb
ram_mark: ghi ra
        str ra
        smi 1
        phi ra
        xri lo(BASE-1)
        bnz ram_mark
        ldi BASE
        phi ra
        phi rc
        sex ra
ram_find: ghi ra
        xor
        bnz ram_found
        ghi ra
        adi 1
        phi ra
        xri LIMIT
        bnz ram_find
ram_found: ghi ra
        phi rb
        smi BASE
        plo rd                  ; how many pages
        phi rd
        sex rc
        ldi 0
        plo rc
ram_fill: glo rc
        str rc
        ghi rc
        xor
        str rc
        inc rc
        glo rc
        bnz ram_fill
        dec rd
        glo rd
        bnz ram_fill

        ldi BASE
        phi rc
        ghi rd                  ; (DEC may have borrowed from it, but not with less than a page to go)
        plo rd
ram_check: ghi rc
        xor
        str rc
        glo rc
        xor                     ; nought, if it was right
        plo ra
        xri $FF
        str rc
        ldx
        xri $FF
        str rc
        glo ra
        or
        str rc
        glo rb
        or
        plo rb
        ldi 0
        str rc
        inc rc
        glo rc
        bnz ram_check
        dec rd
        glo rd
        bnz ram_check
