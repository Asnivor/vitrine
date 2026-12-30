; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Alice 32 and the Alice 90, whose picture is an EF9345's: the upper 8K of its 16K. The words are in the
; chip's own memory, and in ASCII at $3400.

        cpu 6801
RAMSTART equ $3000
SCREEN  equ $3400
COLUMNS equ 40
FAULTS  equ $94
CHIP    equ $BF20               ; its registers 0 to 7; eight further on a write starts the command too
        include "shared.asm"

ready:  tst CHIP
        bmi ready
        rts
; the chip's inner register B gets A
inner:  bsr ready
        staa CHIP+1
        orab #$80
        stab CHIP+8
        rts

picture: ldaa #$10              ; 24 rows of 40 long codes, all shown, on a red margin
        ldab #1
        bsr inner
        ldaa #$04
        ldab #2
        bsr inner
        ldaa #$37
        ldab #3
        bsr inner
        ldaa #$08
        ldab #7
        bsr inner
        ldaa #$47               ; what a sixteen-bit cell or an 80th of a row is drawn with
        ldab #4
        bsr inner

        ldx #0                  ; its memory: three bytes to a character
        bsr pointer
.fill:  bsr ready
        stx THIS
        ldaa THIS
        ldab THIS+1
        staa CHIP+1
        stab CHIP+2
        aba
        staa CHIP+3
        ldaa #$01
        bsr next
        bne .fill
        bsr pointer
        clr FAULTS
.check: bsr ready
        ldaa #$08
        staa CHIP+8
        bsr ready
        stx THIS
        ldd CHIP+1
        subd THIS
        beq .third
        inc FAULTS
.third: ldaa THIS
        adda THIS+1
        suba CHIP+3
        beq .good
        inc FAULTS
.good:  ldaa #' '               ; and a space, white on red
        staa CHIP+1
        clr CHIP+2
        ldaa #$74
        staa CHIP+3
        ldaa #$01
        bsr next
        bne .check
        rts
; the command A, which goes on by a column; X counts 24 rows
next:   staa CHIP+8
        inx
        ldaa CHIP+7
.busy:  tst CHIP
        bmi .busy
        ldaa CHIP+7
        bne .same
        inc CHIP+6
.same:  cpx #960
        bne .end
        ldx #0
.end:   rts
pointer: jsr ready
        ldaa #8
        staa CHIP+6
        clr CHIP+7
        rts

put:    pshb
        pshx
        ldx CURSOR
        staa 0,x
        inx
        stx CURSOR
        jsr ready
        staa CHIP+1
        clr CHIP+2
        ldab #$74
        stab CHIP+3
        psha
        ldd CURSOR
        subd #SCREEN+1
        ldx #8
.row:   subd #40
        bcs .column
        inx
        bra .row
.column: addb #40
        stab CHIP+7
        stx THIS
        ldab THIS+1
        stab CHIP+6
        clr CHIP+8
        pula
        pulx
        pulb
        rts

; every colour, blocks and stretched letters; then short codes, and 80 columns
modes:  ldaa #7
        ldx #t_video
        jsr line
        ldab FAULTS
        jsr verdict
        ldaa #20
        staa CHIP+6
        clr CHIP+7
        clrb
.code:  jsr ready
        stab CHIP+1
        tba
        anda #$2A               ; the sets of letters and blocks, and the sizes
        staa CHIP+2
        stab CHIP+3
        ldaa #$01
        staa CHIP+8
        incb
        jsr ready
        ldaa CHIP+7
        bne .code
        inc CHIP+6
        cmpb #240
        bne .code
        ldx #.list
.mode:  ldaa 0,x
        beq .end
        ldab #1
        jsr inner
        ldaa 1,x
        ldab #3
        jsr inner
        ldaa #16
        jsr hold
        inx
        inx
        bra .mode
.end:   rts
.list:  db $10,$B7, $D0,$37, $10,$77, $10,$37, 0

t_title: db "VITRINE TESTS THE ALICE 32",0
t_video: db "VIDEO ",0

        org $FFF0
        dwbe none,none,irq,none,none,none,none,start
