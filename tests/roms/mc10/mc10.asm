; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the TRS-80 MC-10 and its French twin, the Alice: 8K at $E000. The words are at $4000 in the 6847's codes and
; at $4200 in ASCII.

        cpu 6801
RAMSTART equ $4000
SCREEN  equ $4000
COLUMNS equ 32
        include "shared.asm"

picture: ldx #SCREEN
.clear: ldaa #$60
        staa 0,x
        inx
        cpx #SCREEN+512
        bne .clear
        rts

put:    pshb
        pshx
        ldx CURSOR
        psha
        cmpa #$40
        bcc .store
        adda #$40
.store: staa 0,x
        pula
        inx
        stx CURSOR
        ldab #$FF               ; the copy, 512 bytes on
        abx
        abx
        staa 1,x
        pulx
        pulb
        rts

; every mode of the 6847, on the memory from $4000 with a pattern below the words
modes:  ldx #$4400
.dots:  stx THIS
        ldaa THIS
        ldab THIS+1
        mul
        eorb #$5A
        stab 0,x
        inx
        cpx #$4C00
        bne .dots
        ldx #.list
.mode:  ldaa 0,x
        inx
        staa LATCH
        beq .end
        ldaa #6
        jsr hold
        bra .mode
.end:   rts
.list:  db $04,$14,$1C,$20,$30,$28,$78,$24,$74,$2C,$3C,$7C,$40,0

t_title: db "VITRINE TESTS THE MC-10",0

        org $FFF0
        dwbe none,none,irq,none,none,none,none,start
