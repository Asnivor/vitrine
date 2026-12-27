; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The mailbox of the FM-7's two processors, which the main one can reach while the other is held:
;   FC80 / D380  not 0: a text is waiting; cleared when it has been shown
;   FC81 / D381  the text, up to a 0: 10 is a new line, 13 the last row's start, and 7 asks for the attention interrupt
; text6809.asm's variables are at 80 to 85.
        cpu 6809
        include "../common/names6809.asm"
