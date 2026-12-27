; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Macintosh II, IIx, IIcx, SE/30 and IIci: 8K, over and over. It finds out which picture there is (the
; first display card in slot 9, the SE/30's own, or the IIci's in its memory), tests the memory and the picture's, shows
; each depth of colour, counts loops between two ticks without and with the caches, tries the mathematics chip, the clock's
; memory, SCSI, the serial and disk controllers and the sound chip in both its ways, and shows what the keyboard and the
; mouse send on the Desktop Bus. The words are in ASCII from $81000 on, 64 to a row.
        cpu 68000
VIA     equ $50000000
VIA2    equ $50002000
SCCR    equ $50004000
SCCW    equ SCCR
SCSI    equ $50010000
SOUND   equ $50014000
IWM     equ $50016000
ARIEL   equ $50024000
RBV     equ $50026000
CARD    equ $F9000000
OWN     equ $FE000000
BASE    equ $80000              ; (the IIci's picture is below)
VARS    equ BASE+$400
CURSOR  equ VARS
FIELDS  equ VARS+4
SCREEN  equ VARS+8
MOUSEX  equ VARS+16
MOUSEY  equ VARS+18
LATEST  equ VARS+24
SAVED   equ VARS+40
RESUME  equ VARS+44
KIND    equ VARS+48             ; 0 for the card, 1 the SE/30, 2 the IIci
ROW     equ VARS+50             ; a line's bytes
FIRST   equ VARS+52
SECOND  equ VARS+56
WORDS   equ BASE+$1000
COLUMNS equ 64
STACK   equ BASE+$4000

        org $40000000
        dwbe BASE>>16,$4000,start>>16,start&$FFFF
start:  move.w #$2700,sr
        move.b #$EF,VIA+$1E00   ; the ROM leaves the address 0, and memory may be as large as it likes
        move.b #$30,VIA+$600
        move.b #$F7,VIA+$400
        move.b #$F7,VIA
        move.b #$7F,VIA+$1C00
        move.b #$C0,VIA2+$1E00
        move.b #$C0,VIA2+$600

; ---- the first bank ends where it begins again; the second one starts there, or 64 MB on in a IIci ----
        lea $100000,a1
.bank:  move.l #$5AA5C33C,$100
        clr.l $100(a1)
        tst.l $100
        beq .ends
        move.l a1,d0
        lsl.l #2,d0
        movea.l d0,a1
        cmpa.l #$4000000,a1
        bne .bank
.ends:  movea.l a1,a3
        moveq #0,d0             ; and VIA2 has to know where
        cmpa.l #$100000,a1
        beq .share
        move.b #$40,d0
        cmpa.l #$400000,a1
        beq .share
        move.b #$80,d0
        cmpa.l #$1000000,a1
        beq .share
        move.b #$C0,d0
.share: move.b d0,VIA2+$1E00
        lea 0,a0
        moveq #0,d7
        move.l #1028,d4
        lea .tested,a6
        bra ramtest
.tested: lea STACK,sp
        lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.space: move.l #$20202020,(a0)+
        cmpa.l #WORDS+42*COLUMNS,a0
        bne .space
        move.l a3,FIRST
        lea BASE,a0
.vector: move.l #trouble,(a0)+
        cmpa.l #BASE+$100,a0
        bne .vector
        move.l #tick,BASE+$64
        move.l #BASE,d0
        dwbe $4E7B,$0801        ; movec d0,vbr

        moveq #2,d1             ; only the IIci has nothing at VIA2's place
        move.b #$5A,VIA2+$C00
        cmp.b #$5A,VIA2+$C00
        bne .kind
        moveq #0,d1
        lea CARD,a0
        bsr probe
        beq .kind
        moveq #1,d1
.kind:  move.w d1,KIND
        movea.l FIRST,a2        ; the second bank
        cmp.w #2,d1
        bne .second
        lea $4000000,a2
.second: move.l #$12345678,d0
        move.l d0,(a2)
        cmp.l (a2),d0
        bne .one
        cmp.l 0,d0              ; (the first one again)
        beq .one
        move.l #$100000,d1      ; never larger than the first
.more:  movea.l a2,a1
        adda.l d1,a1
        cmp.l FIRST,d1
        beq .size
        clr.l (a1)
        cmp.l (a2),d0
        bne .size
        lsl.l #1,d1
        bra .more
.size:  move.l d1,SECOND
        movea.l a2,a0
        lea .one,a6
        bra ramtest
.one:   move.w d7,-(sp)

; ---- the picture's own memory, and each depth ----
        moveq #0,d7
        move.w KIND,d1
        cmp.w #1,d1
        beq .own
        cmp.w #2,d1
        beq .rbv
        lea CARD,a0
        lea CARD+$80000,a1
        lea .card,a6
        bra ramtest
.card:  move.b #0,CARD+$A0004
        move.w #480,d6
        moveq #0,d5
.depth: move.w d5,d0            ; the card's bits come upside down
        lsl.b #4,d0
        not.b d0
        move.b d0,CARD+$8003C
        moveq #0,d3
.colour: move.w d3,d0
        not.b d0
        move.b d0,CARD+$90004
        move.w d3,d0
        moveq #8,d1             ; a dot's bits are the highest of the number
        moveq #1,d2
        lsl.w d5,d2
        sub.w d2,d1
        lsr.w d1,d0
        bsr colour
        not.l d1
        moveq #2,d0
.part:  swap d1
        move.b d1,CARD+$90008
        swap d1
        lsl.l #8,d1
        dbra d0,.part
        addq.w #1,d3
        cmp.w #256,d3
        bne .colour
        lea CARD+$20,a0
        move.w #128,d0
        lsl.w d5,d0
        bsr bars
        moveq #20,d0
        bsr pause
        addq.w #1,d5
        cmp.w #4,d5
        bne .depth
        move.b #$FF,CARD+$8003C ; and one bit for the text
        move.b #$FF,CARD+$90004
        moveq #127,d3           ; (a set bit in its memory is a clear one for us)
.black: moveq #2,d0
.blacks: move.b #$FF,CARD+$90008
        dbra d0,.blacks
        dbra d3,.black
        moveq #127,d3
.white: moveq #2,d0
.whites: move.b #0,CARD+$90008
        dbra d0,.whites
        dbra d3,.white
        move.l #CARD+$20,SCREEN
        move.w #128,ROW
        move.w #480,d6
        bra .picture
.own:   lea OWN,a0
        lea OWN+$10000,a1
        lea .se30,a6
        bra ramtest
.se30:  move.w #342,d6
        lea OWN+$40,a0          ; greys in the other picture, for a moment
        move.w #5471,d0
.grey:  move.l #$AAAAAAAA,(a0)+
        dbra d0,.grey
        move.b #$70,VIA+$600
        move.b #$2F,VIA+$1E00
        moveq #20,d0
        bsr pause
        move.b #$6F,VIA+$1E00
        move.l #OWN+$8040,SCREEN
        move.w #64,ROW
        bra .picture
.rbv:   move.w #480,d6
        moveq #0,d5
.deep:  move.b d5,RBV+$10
        bsr palette
        lea 0,a0
        move.w #80,d0
        lsl.w d5,d0
        bsr bars
        moveq #20,d0
        bsr pause
        addq.w #1,d5
        cmp.w #4,d5
        bne .deep
        moveq #0,d5
        move.b d5,RBV+$10
        move.b #$FE,ARIEL
        moveq #2,d0
.paper: move.b #$FF,ARIEL+4
        dbra d0,.paper
        moveq #2,d0
.ink:   move.b #0,ARIEL+4
        dbra d0,.ink
        move.l #0,SCREEN
        move.w #80,ROW
.picture: movea.l SCREEN,a0
        move.w ROW,d0
        mulu d6,d0
        lsr.l #2,d0
        subq.w #1,d0
.wipe:  clr.l (a0)+
        dbra d0,.wipe
        move.w d7,-(sp)

; ---- a tick sixty times a second, from VIA2's first timer, or the IIci's board ----
        move.b #$C0,VIA2+$1600
        move.b #$80,VIA2+$400
        move.b #lo(6510),VIA2+$800
        move.b #hi(6510),VIA2+$A00
        move.b #0,VIA+$1800
        move.b #$82,VIA+$1C00
        move.w #$2000,sr

        lea t_title,a0
        moveq #1,d0
        bsr line
        lea t_ram,a0
        moveq #3,d0
        bsr line
        move.l FIRST,d0
        bsr hex8
        lea t_and,a0
        bsr print
        move.l SECOND,d0
        bsr hex8
        bsr space
        move.w (sp)+,d5
        move.w (sp)+,d7
        bsr verdict
        lea t_picture,a0
        moveq #4,d0
        bsr line
        move.w KIND,d0
        bsr hex1
        bsr space
        move.w d5,d7
        bsr verdict
        lea t_loops,a0
        moveq #5,d0
        bsr line
        bsr count
        lea t_caches,a0
        bsr print
        move.l #$0808,d0        ; both cleared, and on
        dwbe $4E7B,$0002        ; movec d0,cacr
        move.l #$0101,d0
        dwbe $4E7B,$0002
        bsr count
        moveq #0,d0
        dwbe $4E7B,$0002
        moveq #6,d6
        bsr mathematics
        bsr chips
        bsr sounds
        bra rest

; ---- parts ----
; the IIci's: a dot's number has ones above it
palette: move.w #255,d3
        moveq #1,d2
        lsl.w d5,d2
        lsl.w d2,d3
        move.b d3,ARIEL
        not.b d3
        and.w #255,d3
        moveq #0,d4
.next:  move.w d4,d0
        bsr colour
        moveq #2,d0
.part:  swap d1
        move.b d1,ARIEL+4
        swap d1
        lsl.l #8,d1
        dbra d0,.part
        addq.w #1,d4
        dbra d3,.next
        rts
; Is there something at A0? The zero flag says so.
probe:  move.l #.none,RESUME
        move.l sp,SAVED
        tst.b (a0)
        moveq #0,d0
        rts
.none:  moveq #1,d0
        rts
trouble: movea.l SAVED,sp
        move.l RESUME,-(sp)
        rts
        include "mac_colour.asm"
        include "mac_parts.asm"
        include "../common/ram68000.asm"
        include "../common/text68000.asm"
t_title: db "VITRINE TESTS THE COLOUR MACINTOSHES",0
t_ram:  db "RAM ",0
t_and:  db " AND ",0
t_picture: db "PICTURE ",0
t_loops: db "LOOPS A TICK ",0
t_caches: db "  WITH CACHES ",0
        align 2
font:   font 8
