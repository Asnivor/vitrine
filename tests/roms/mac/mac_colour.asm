; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the Macintoshes from the II on share beside mac_parts.asm: the sound chip, a mathematics chip, colours, and letters of
; a bit to a dot. ROW is a line's bytes and SCREEN the picture's start; SOUND is the chip's address.

; The sound chip: a voice from its waves, where it has them, and then its queue
sounds: lea t_sound,a0
        bsr row
        move.b #0,SOUND+$801
        move.w #$800,d1
        lea SOUND,a0
.silence: move.b #$80,(a0)+
        subq.w #1,d1
        bne .silence
        lea SOUND,a0
        move.w #255,d1
.high:  move.b #$C0,(a0)+       ; the first voice's 512 steps
        dbra d1,.high
        move.w #255,d1
.low:   move.b #$40,(a0)+
        dbra d1,.low
        move.b #$A0,SOUND+$806
        move.b #2,SOUND+$801
        move.l #$00050000,SOUND+$814
        moveq #12,d0
        bsr wait
        move.l #$000A0000,SOUND+$814
        moveq #12,d0
        bsr wait
        move.l #0,SOUND+$814
        move.b #0,SOUND+$801
        move.b #$80,SOUND+$803
        move.b #0,SOUND+$803
        move.b #1,SOUND+$801
        move.w #1023,d1
.queue: moveq #$60,d0
        btst #4,d1
        beq .first
        move.b #$A0,d0
.first: move.b d0,SOUND
        dbra d1,.queue
        moveq #6,d0
        bsr wait
        move.b #0,SOUND+$801
        lea t_done,a0
        bra print

; For ever: the keys and the mouse, from two rows on
rest:   addq.w #1,d6
        lea t_ready,a0
        bsr row
        addq.w #1,d6

keys:   move.w d6,d0
        bsr codes
again:  lea t_mouse,a0
        move.w d6,d0
        addq.w #1,d0
        bsr line
        move.w MOUSEX,d0
        bsr hex4
        bsr space
        move.w MOUSEY,d0
        bsr hex4
        bsr bus
        bmi again
        bra keys

mathematics:
        lea t_fpu,a0            ; a number's square divided by it is the number
        bsr row
        move.l #1234567,d0
        dwbe $F200,$4000        ; fmove.l d0,fp0
        dwbe $F200,$0023        ; fmul.x fp0,fp0
        dwbe $F200,$4020        ; fdiv.l d0,fp0
        dwbe $F201,$6000        ; fmove.l fp0,d1
        cmp.l d0,d1
        beq .root
        addq.w #1,d7
.root:  bra verdict

; a colour's green, red and so on for the number D0, as red, green and blue in D1
colour: moveq #0,d1
        btst #0,d0
        beq .green
        or.l #$FF0000,d1
.green: btst #1,d0
        beq .blue
        or.l #$00FF00,d1
.blue:  btst #2,d0
        beq .dark
        or.l #$0000FF,d1
.dark:  btst #3,d0
        beq .shade
        eor.l #$808080,d1
.shade: move.w d0,d2
        and.w #$F0,d2
        eor.b d2,d1
        rts
; D6 lines of D0 bytes at A0: each byte the last one and one more, a new start every 16 lines
bars:   subq.w #1,d6
        move.w d6,d2
.line:  move.w d2,d1
        lsr.w #4,d1
        move.w d0,d3
        subq.w #1,d3
.byte:  move.b d1,(a0)+
        btst #0,d3
        beq .same
        addq.b #1,d1
.same:  dbra d3,.byte
        dbra d2,.line
        addq.w #1,d6
        rts
pause:  mulu #20000,d0          ; D0 sixtieths, about, while there is no tick yet
.wait:  subq.l #1,d0
        bne .wait
        rts
count:  moveq #1,d0
        bsr wait
        move.w FIELDS,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FIELDS,d1
        beq .count
        bra hex4
tick:   move.b #$02,VIA+$1A00
        addq.w #1,FIELDS
        rte

; the letter D0 at column D1 of row D2
show:   sub.w #' ',d0
        lsl.w #3,d0
        lea font,a0
        adda.w d0,a0
        movea.l SCREEN,a1
        move.w ROW,d0
        lsl.w #3,d0
        mulu d0,d2
        adda.l d2,a1
        adda.w d1,a1
        moveq #7,d3
.row:   move.b (a0)+,(a1)
        adda.w ROW,a1
        dbra d3,.row
        rts

t_fpu:  db "MATHEMATICS ",0
t_sound: db "SOUND ",0
        align 2
