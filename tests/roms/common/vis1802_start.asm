; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the machines with a CDP1802 and a CDP1869 have to do before the first word, behind ram1802.asm: the registers of
; vis1802.asm, the video system's, the shapes of the letters and of eight blocks of colour (codes 96 to 103, and with bit 7
; for the other four), and an empty page. It is put into the program where it runs, at the start of a page.
; A video register is written by OUT 3 to 7, or on the TMC-600 by OUT 5 once OUT 7 has chosen it: SELECT is OUT 7 there, and
; elsewhere an instruction that does nothing with the byte behind it; VIS3 to VIS7 are the instructions that write.

        ldw r1,counted
        ldi BASE
        phi r2
        ldi $FF
        plo r2
        ldw r4,say
        ldw r7,PAGES
        ldw r8,PAGES
        ldw ra,0
        sex r3
        db SELECT,$30,VIS3,$82  ; forty characters, on blue
        db SELECT,$70
        sex ra
        db VIS7
        sex r3
        db SELECT,$50
        ldw rc,$0081            ; every line once, nine to a character, and one character's shape for the processor
        sex rc
        db VIS5

        ldw r5,letters
        ldi 32
        plo ra
.shape: ldw rc,PAGES            ; whose code is in the page memory's first place
.on:    bn1 .on
.off:   b1 .off
        glo ra
        str rc
        ldi hi(PAGES-$0400)
        phi rc
        ldi 8
        plo rd
.line:  lda r5
        ori $C0
        str rc
        inc rc
        dec rd
        glo rd
        bnz .line
        ldi $C0
        str rc
        inc ra
        glo ra
        xri 96
        bnz .shape
.block: ldw rc,PAGES
.on2:   bn1 .on2
.off2:  b1 .off2
        glo ra
        str rc
        ldi hi(PAGES-$0400)
        phi rc
.dots:  glo ra                  ; its two bits of colour, and six dots
        shr
        shrc
        shrc
        ani $C0
        ori $3F
        str rc
        inc rc
        glo rc
        xri 9
        bnz .dots
        inc ra
        glo ra
        xri 104
        bnz .block

        lbr vis_page
        align 256
vis_page:
        ldw rc,$0080
        sex r3
        db SELECT,$50
        sex rc
        db VIS5
        ldw r7,PAGES
.space: b1 .space
        ldi ' '
        str r7
        inc r7
        ghi r7
        xri hi(PAGES+$0400)
        bnz .space
        ldw r7,PAGES
