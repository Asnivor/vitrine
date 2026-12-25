; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Vitrine's own test ROM for the Organiser II with four lines, the LZ and LZ64: 64K, whose third and fourth quarter are
; the second and third bank of the first. What it does is in body.asm; here are the banks too.
        cpu 6800
        include "second.asm"
HALF    equ 20
BANKS0  equ $0360
NEXTRAM equ $03A0
NEXTROM equ $03E0

        org $8000
        db 0
        org $C000
        include "body.asm"

ranges: dwbe $2000,$4000,$0400,$2000,$4000,$8000,0

; The banks of the RAM from &4000: a number in each, and the last keeps the last. Those of the ROM say theirs.
banks:  ldx #t_banks
        jsr print
        staa BANKS0
        clra
.write: staa $4000
        staa NEXTRAM
        inca
        cmpa #4
        bne .write
        staa BANKS0
        clrb
.read:  incb
        ldaa $4000
        cmpa #3
        beq .last
        staa NEXTRAM
        cmpb #4
        bne .read
.last:  tba
        jsr hex
        ldx #t_rom
        jsr print
        staa BANKS0
        ldaa $8000
        bne .bad
        staa NEXTROM
        ldaa $8000
        cmpa #1
        bne .bad
        staa NEXTROM
        ldaa $8000
        cmpa #2
        bne .bad
        clrb
.bad:   staa BANKS0
        jsr verdict
        jmp page

; Where character B is on the chip, whose two lines of forty make the four of twenty in pieces
place:  stx KEEPX
        ldx #glass
.next:  tstb
        beq .there
        inx
        decb
        bra .next
.there: ldaa 0,x
        ldx KEEPX
        rts
glass:  db $00,$01,$02,$03,$08,$09,$0A,$0B,$0C,$0D,$0E,$0F,$18,$19,$1A,$1B,$1C,$1D,$1E,$1F
        db $40,$41,$42,$43,$48,$49,$4A,$4B,$4C,$4D,$4E,$4F,$58,$59,$5A,$5B,$5C,$5D,$5E,$5F
        db $04,$05,$06,$07,$10,$11,$12,$13,$14,$15,$16,$17,$20,$21,$22,$23,$24,$25,$26,$27
        db $44,$45,$46,$47,$50,$51,$52,$53,$54,$55,$56,$57,$60,$61,$62,$63,$64,$65,$66,$67

t_banks: db "RAM BANKS ",0
t_rom:  db 13,"ROM BANKS ",0

        org $FFFC
        dwbe nmi,start
        org $10000
        db 1
        org $14000
        db 2
