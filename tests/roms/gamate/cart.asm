; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The card for Vitrine's Gamate test ROM: a 64K banked board. Its lower 16K stays on bank 0; its upper 16K
; shows the bank written to C000h. The markers are read by gamate.asm after the protection handshake.
        cpu 6502

        org $0000
        db $00, $00, $01, $00, $00, "COPYRIGHT BIT CORPORATION", $00

        org $0100
        db $33                   ; the fixed lower window, at 6100h
        org $0200
        db $11                   ; upper window, bank 0, at A200h
        org $4200
        db $22                   ; bank 1
        org $8200
        db $44                   ; bank 2
        org $C200
        db $88                   ; bank 3
