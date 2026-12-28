; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own module for the Lexicon LK-3000. words.bin is this and 8K of data, each byte the two halves of its
; address and A5h, exclusively: it reads all of them and shows ROM GOOD. notebook.bin is this alone, which takes itself
; for a module with memory, writes 1K and reads it back: RAM GOOD. Both can end in FAIL. The same words stand from
; register 24 on. To the right it shows the last key's line and its bits, and the timer's upper half.
        cpu f8
TEXT    equ 24
; Registers: 0 what is shown or compared, 1 and 2 the address, 4 the place, 5 to 7 scratch, 8 the key's bits, J its line

        org $0000
        di
        li 200                  ; the timer goes round by itself
        outs 7
        li $E8
        outs 6
        lis 0
        outs 1
        outs 4
        lr 8,a
        lr j,a
        lr 1,a
        lr 2,a
        pi romget               ; is there a ROM?
        pi pattern
        lr a,0
        xs 7
        bz isrom
        jmp isram

isrom:  pi romget
        pi pattern
        lr a,0
        xs 7
        bnz .bad
        pi next
        lr a,2
        ci $20
        bnz isrom
        dci ROMGOOD
        jmp shown
.bad:   dci ROMFAIL
        jmp shown

isram:  pi pattern              ; written: the lines, the data, then the write line up and down
        lr a,1
        outs 0
        lr a,2
        outs 5
        lr a,7
        outs 1
        li $40
        outs 4
        lis 0
        outs 4
        pi next
        lr a,2
        ci 4
        bnz isram
        lis 0
        lr 1,a
        lr 2,a
.read:  lr a,1
        outs 0
        lr a,2
        outs 5
        lis 0
        outs 1
        li $80
        outs 4
        ins 1
        lr 0,a
        lis 0
        outs 4
        pi pattern
        lr a,0
        xs 7
        bnz .bad
        pi next
        lr a,2
        ci 4
        bnz .read
        dci RAMGOOD
        jmp shown
.bad:   dci RAMFAIL

shown:  lis 0
        outs 0
        outs 5
        li TEXT
        lr is,a
        li 15
        lr 4,a
.word:  lm
        ci 0
        bz scan
        lr 0,a
        lr i,a
        pi putc
        dec 4
        br .word

scan:   lis 7
        lr 6,a
.line:  lis 0
        outs 1
        lr a,6                  ; the line's number the other way round, and the decoder's own line
        com
        ni 7
        oi $10
        outs 4
        ins 1
        ni 15
        bz .none
        lr 8,a
        lr a,6
        lr j,a
.none:  lis 0
        outs 4
        dec 6
        lr a,6
        ci $FF
        bnz .line
        lis 5
        lr 4,a
        lr a,j
        lr 7,a                  ; a call loses A
        pi puthex
        lis 4
        lr 4,a
        lr a,8
        lr 7,a
        pi puthex
        lis 0
        lr 4,a
        ins 7
        sr 4
        lr 7,a
        pi puthex
        jmp scan

; The next address.
next:   lr a,1
        inc
        lr 1,a
        bnz .same
        lr a,2
        inc
        lr 2,a
.same:  pop

; What stands at the address, in 7.
pattern:
        lr a,1
        xs 2
        xi $A5
        lr 7,a
        pop

; The ROM's byte at the address, in 0. Everything goes over the wires the other way round.
romget: lis 0
        outs 1
        lr a,1
        com
        oi $80
        outs 0
        lr a,2                  ; the address's bits from 7 on
        sl 1
        lr 5,a
        lr a,1
        ni $80
        bz .even
        lr a,5
        inc
        lr 5,a
.even:  lr a,5
        com
        ni $3F
        outs 5
        ins 1
        com
        lr 0,a
        lis 0
        outs 0
        pop

; Shows a figure at the place, of the lower half of 7.
puthex:
        lr a,7
        ni 15
        ci 9
        bc .figure
        ai 7
.figure:
        ai $30
        lr 0,a
; Shows the letter in 0.
putc:   lr a,0
        com
        ni $3F
        outs 1
        lr a,4
        com
        ni $0F
        lr 5,a
        outs 4
        oi $20
        outs 4                  ; the display takes it
        lr a,5
        outs 4
        lis 0
        outs 4
        pop

ROMGOOD:
        db "ROM GOOD",0
ROMFAIL:
        db "ROM FAIL",0
RAMGOOD:
        db "RAM GOOD",0
RAMFAIL:
        db "RAM FAIL",0
