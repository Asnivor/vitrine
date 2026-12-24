; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the Nimbus's 8031 runs in the place of its ROM: every byte that the 80186 sends comes back with its bits turned round.
; The instructions are written as bytes, for there are only these.
        org $0000
        db $90,$00,$01          ; mov dptr,#1: the mailbox's flags
        db $E0                  ; movx a,@dptr
        db $30,$E1,$FC          ; jnb acc.1,3: no byte yet
        db $90,$00,$00          ; mov dptr,#0: the byte
        db $E0                  ; movx a,@dptr
        db $F4                  ; cpl a
        db $F0                  ; movx @dptr,a
        db $80,$F1              ; sjmp 0
