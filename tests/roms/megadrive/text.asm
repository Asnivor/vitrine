; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Text on the video chip's first plane, for the test cartridge and the Mega-CD's test ROM. The place is in PLACE.
registers:
        move.w (a0)+,d0
        beq .done
        move.w d0,CTRL
        bra registers
.done:  rts

clear_vram:
        move.l #$40000000,CTRL
        move.w #$3FFF,d0
.clear: move.l #0,DATA
        dbra d0,.clear
        rts

; every dot of a letter in colour 1
load_font:
        lea font,a0
        move.l #$44000000,CTRL
        move.w #95*8+7,d1
.row:   move.b (a0)+,d2
        moveq #0,d3
        moveq #7,d0
.dot:   lsl.l #4,d3
        lsl.b #1,d2
        bcc .off
        addq.l #1,d3
.off:   dbra d0,.dot
        move.l d3,DATA
        dbra d1,.row
        rts

; the letter in d0, at PLACE
letter: movem.l d0-d1,-(sp)
        and.l #$7F,d0
        moveq #0,d1
        move.w PLACE,d1
        add.w #PLANE,d1
        and.w #$3FFF,d1
        swap d1
        or.l #$40000003,d1
        move.l d1,CTRL
        move.w d0,DATA
        addq.w #2,PLACE
        movem.l (sp)+,d0-d1
        rts

; a text: 10 goes to the next line, nought ends it
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        move.w PLACE,d0
        and.w #$FF80,d0
        add.w #$84,d0
        move.w d0,PLACE
        bra print
.letter: bsr letter
        bra print
.done:  rts
verdict:
        bsr print
        lea t_good,a0
        tst.w d7
        beq print
        lea t_bad,a0
        bra print

hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr hex2
        move.w (sp)+,d0
hex2:   move.w d0,-(sp)
        lsr.b #4,d0
        bsr digit
        move.w (sp)+,d0
digit:  and.w #15,d0
        cmp.w #10,d0
        blt .low
        addq.w #7,d0
.low:   add.w #48,d0
        bra letter
