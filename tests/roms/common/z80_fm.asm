; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Two notes of an OPN's or OPNA's third FM channel, for z80_ay.asm's ay_play: one operator changing the next, and four of them
; side by side. The clock's divider is as it is after a reset.
fm_song:
        db $32,1, $36,2, $3A,1, $3E,1, $42,$20, $46,$28, $4A,$28, $4E,$08
        db $52,$1F, $56,$1F, $5A,$1F, $5E,$1F, $62,8, $66,8, $6A,8, $6E,4, $72,2, $76,2, $7A,2, $7E,2
        db $82,$27, $86,$27, $8A,$27, $8E,$27, $B2,$20, $B6,$C0, $A6,$22, $A2,$69, $28,$F2, $FE,20*FIELD, $28,$02, $FE,4*FIELD
        db $B2,$07, $42,$10, $46,$10, $4A,$10, $A6,$2A, $A2,$69, $28,$F2, $FE,12*FIELD, $28,$02, $FE,4*FIELD, $FF
