; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROMs for the Telmac TMC-600: BASIC's 16K at 0 and the extension's 4K at $4000, of which the program looks at
; one byte. The shapes of the characters are in a third, characters.asm.

        cpu cdp1802
BASE    equ $60
LIMIT   equ $F4
SELECT  equ $67                 ; out 7
VIS3    equ $65                 ; each is out 5, for the register that has been selected
VIS4    equ $65
VIS5    equ $65
VIS7    equ $65

        org 0
        dis
        db 0
        ldw r3,start
        sep r3
start:
        include "../common/ram1802.asm"
        lbr words

        align 256
        include "../common/vis1802.asm"
        align 256
words:  ldw r1,counted
        ldi BASE
        phi r2
        ldi $FF
        plo r2
        ldw r4,say
        ldw r8,PAGES
        ldw ra,0
        sex r3
        db SELECT,$20,VIS3,7    ; the colour that goes with what is written: white
        db SELECT,$30,VIS3,$82  ; forty characters on blue
        db SELECT,$70
        sex ra
        db VIS7
        sex r3
        db SELECT,$50
        ldw rc,$0080            ; every line once, nine to a character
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
        sep r4
        db "VITRINE TESTS THE TMC-600",10,10,0
        lbr checks
        align 256
checks:
        include "../common/vis1802_checks.asm"
        lbr more

        align 256
more:   sep r4                  ; the sixteen colours of the latch, the last eight of them blinking
        db 10,"LATCH ",0
        ldi 0
        plo ra
.colour: sex r3
        db SELECT,$20
        glo ra
        str r2
        sex r2
        db VIS3
        dec r2
        sep r4
        db 96,0
        inc ra
        glo ra
        xri 16
        bnz .colour
        sex r3
        db SELECT,$20,VIS3,7

        ldw rc,$4000            ; the extension
        ldn rc
        plo rd
        sep r4
        db 10,"ROM AT 4000 ",2,1,0

        ldi 0                   ; the clock: one interrupt in sixteen pictures
        plo rf
        sex r3
        out 7
        db $80
        sex r2
        inp 5
        sex r3
        ret
        db $23
        sep r4
        db 10,"CLOCK IN 64 PICTURES ",3,3,3,3,3,3,3,3,0
        sex r3
        dis
        db $23
        glo rf
        plo rd
        sep r4
        db 2,1,10,0
        sex r3
        out 4                   ; a letter for the printer
        db 'V'
        out 4
        db 10
        sep r4
        db "DONE",10,10,0

keys:   ghi r8                  ; the 64 keys one after another
        phi r7
        glo r8
        plo r7
        sep r4
        db "KEY ",0
        ldi 0
        plo rd
.key:   glo rd
        str r2
        sex r2
        out 3
        dec r2
        nop
        bn3 .next
        sep r4
        db 2,1," ",0
.next:  inc rd
        glo rd
        xri 64
        bnz .key
        sep r4
        db "    ",0
        br keys
