; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; An SN76489's three tones and its noise, one after the other, at SOUND.
tones:  mov r11,r9
        li r4,.notes
.tone:  movb *r4+,r0
        jeq .end
        movb r0,@SOUND
        movb *r4+,r0
        movb r0,@SOUND
        movb *r4+,r0
        movb r0,@SOUND
        movb *r4+,r5
        li r3,10
        bl @wait
        movb r5,@SOUND
        jmp .tone
.end:   b *r9
.notes: db $8E,$0F,$90,$9F, $A0,$14,$B2,$BF, $C0,$0A,$D4,$DF, $E5,$E5,$F0,$FF, 0
        align 2
