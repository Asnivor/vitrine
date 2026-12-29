; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own disk for the Exeldisk, as an ImageDisk file: its first three tracks, 16 sectors of 256 bytes numbered from 0. Every
; byte of a sector is its number, and 16 more on the second side and 32 more on the second cylinder.

        cpu tms7000
        org 0
        db "IMD 1.18: 01/01/2026 00:00:00",13,10,"Vitrine's own disk for the Exeldisk",$1A
        db 5,0,0,16,1         ; 250 kbit/s MFM, cylinder 0, side 0
        db 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        db 2,$00, 2,$01, 2,$02, 2,$03
        db 2,$04, 2,$05, 2,$06, 2,$07
        db 2,$08, 2,$09, 2,$0A, 2,$0B
        db 2,$0C, 2,$0D, 2,$0E, 2,$0F
        db 5,0,1,16,1         ; 250 kbit/s MFM, cylinder 0, side 1
        db 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        db 2,$10, 2,$11, 2,$12, 2,$13
        db 2,$14, 2,$15, 2,$16, 2,$17
        db 2,$18, 2,$19, 2,$1A, 2,$1B
        db 2,$1C, 2,$1D, 2,$1E, 2,$1F
        db 5,1,0,16,1         ; 250 kbit/s MFM, cylinder 1, side 0
        db 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
        db 2,$20, 2,$21, 2,$22, 2,$23
        db 2,$24, 2,$25, 2,$26, 2,$27
        db 2,$28, 2,$29, 2,$2A, 2,$2B
        db 2,$2C, 2,$2D, 2,$2E, 2,$2F
