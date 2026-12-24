; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the disk controller's 2K ROM has in it in our tests: words at its start and one letter at its end, for the
; monitor's program to look for.
words:  db "VITRINE: IN THE H-17'S PLACE",0
wordsend:
        ds $7FF-(wordsend-words),$FF
        db "H"
