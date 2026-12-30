; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A uPD7759's ROM with two messages of ours: a warble of 32 nibbles again and again, at two speeds, and a lower one.
        cpu 8086
        org 0
        db 1, $5A,$A5,$69,$55, 0,first/2, 0,second/2
        align 32
first:  db 0
        db $C7,$9F,31, $22,$22,$22,$22,$AA,$AA,$AA,$AA,$33,$33,$33,$33,$BB,$BB,$BB,$BB
        db $C7,$8F,31, $22,$22,$22,$22,$AA,$AA,$AA,$AA,$33,$33,$33,$33,$BB,$BB,$BB,$BB
        db $C7,$9F,31, $22,$22,$22,$22,$AA,$AA,$AA,$AA,$33,$33,$33,$33,$BB,$BB,$BB,$BB
        db $3F,0
        align 32
second: db 0
        db $C7,$BF,31, $22,$22,$22,$22,$AA,$AA,$AA,$AA,$33,$33,$33,$33,$BB,$BB,$BB,$BB
        db $3F,0
