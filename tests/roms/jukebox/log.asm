; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A VGM log of our own for the Jukebox's test: an SN76489's tones and noise, a YM2149's tones and envelope, and an
; SAA 1099's six voices, one after another and then all at once, and from there over and over.
        cpu z80
        org 0
        db "Vgm "
        dw end-4,0, $0171,0
        dw $9E99,$0036          ; the SN76489 at 3579545 Hz
        dw 0,0, 0,0
        dw 220*256,0            ; samples
        dw again-$1C,0, 110*256,0
        dw 0,0
        dw $0009
        db 16,0
        dw 0,0, 0,0
        dw $100-$34,0
        ds $74-$,0
        dw $0F58,$001B          ; the YM2149 at 1773400 Hz
        db $10,0,0,0
        ds $C8-$,0
        dw $1200,$007A          ; the SAA 1099 at 8 MHz
        ds $100-$,0
        db $50,$8E,$50,$0F,$50,$92, $61,0,20
        db $50,$AA,$50,$0D,$50,$B4, $61,0,20
        db $50,$E5,$50,$F2, $61,0,20
        db $50,$9F,$50,$BF,$50,$FF
        db $A0,7,$38, $A0,0,$FC, $A0,1,0, $A0,2,$7E, $A0,3,0, $A0,8,13, $A0,9,9, $61,0,25
        db $A0,10,16, $A0,4,$80, $A0,5,1, $A0,11,$40, $A0,12,2, $A0,13,14, $61,0,25
again:  db $A0,8,0, $A0,9,0, $A0,10,0
        db $BD,$1C,1, $BD,$00,$88, $BD,$01,$0C, $BD,$02,$C0, $BD,$08,33, $BD,$09,80, $BD,$0A,140
        db $BD,$10,$43, $BD,$11,$04, $BD,$14,$07, $61,0,40
        db $BD,$03,$99, $BD,$04,$77, $BD,$05,$A5, $BD,$0B,33, $BD,$0C,99, $BD,$0D,200
        db $BD,$11,$25, $BD,$12,$36, $BD,$14,$3F, $BD,$15,$09, $BD,$16,$12, $BD,$18,$8A, $61,0,40
        db $50,$90,$50,$B2, $A0,8,12, $A0,9,14, $A0,10,16, $61,0,30
        db $50,$9F,$50,$BF, $BD,$14,0, $BD,$15,0, $66
end:
