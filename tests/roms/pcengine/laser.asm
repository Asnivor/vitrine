; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our boot ROM for a LaserActive with NEC's module, 8K, with the disc of tests/roms/megadrive/laserdisc.py. The player
; starts it, goes to picture 50, stops at 60, takes one step, and plays on until the disc itself says stop. That picture
; stays: three quarters over it lies the console's background, a quarter the backdrop, and all of the sprite. The answers are at $2020 as text.
        cpu huc6280
IN      equ $1920
OUT     equ $1940
TEXT    equ $2020
        org $e000
begin:
        sei
        csh
        cld
        lda #$f8
        tam #2
        lda #$ff
        tam #1
        ldx #255
        txs
        lda #2
        sta $0402               ; no interrupts of the timer or the picture
        lda #7
        sta $1402
        clx
        stx $10
        jsr screen

        lda #$80
        sta IN
; a LaserDisc is in, and it doesn't turn yet
        lda OUT+2
        ldy OUT+8
        jsr give
; it starts: its kind and its side
        lda #$05
        sta IN+2
spin:   lda OUT+6
        bmi spin
        lda OUT+2
        ldy OUT+3
        jsr give
; the console's picture before the disc's first field, both sounds, and the four faders
        lda #$c0
        sta IN+1
        lda #$02
        sta IN+12
        lda #$ff
        sta IN+15
        lda #$fc
        sta IN+26               ; sprites
        lda #$c0
        sta IN+27               ; background
        lda #$40
        sta IN+28               ; backdrop
        stz IN+29               ; round the picture
        lda #$02
        sta IN+30
        lda #$40
        sta IN+31
; to picture 50, to stand there
        lda #$06
        sta IN+6
        stz IN+8
        stz IN+9
        lda #$50
        sta IN+10
        lda #$35
        sta IN+2
seek:   lda OUT+6
        bmi seek
        ldy OUT+24
        jsr give
; on, up to picture 60
        lda #$07
        sta IN+6
        lda #$60
        sta IN+10
        lda #$05
        sta IN+2
play:   lda OUT+9
        beq play
        ldy OUT+24
        jsr give
; one more
        lda #$21
        sta IN+3
step:   lda OUT+7
        cmp #$20
        bne step
        ldy OUT+24
        jsr give
; and on, until the disc says to stop: its picture 101
        stz IN+3
code:   lda OUT+9
        beq code
        ldy OUT+7
        jsr give
        lda OUT+23
        ldy OUT+24
        jsr give
        tii ended,TEXT+35,8
stop:   bra stop

; A and Y as four digits and a space
give:   phy
        jsr byte
        pla
        jsr byte
        lda #$20
        bra put
byte:   pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
        and #15
digit:  tay
        lda digits,y
put:    ldx $10
        sta TEXT,x
        inc $10
        rts

; 32 by 28 characters: diamonds, and nothing in every other row; a beacon in the middle
screen: stz $0400
        stz $0402
        stz $0403
        tia colours,$0404,8
        lda #1
        sta $0402
        sta $0403
        tia amber,$0404,2
        stz $0403
        clx
regs:   lda setting,x
        sta abs:$0000
        lda setting+1,x
        sta abs:$0002
        lda setting+2,x
        sta abs:$0003
        inx
        inx
        inx
        cpx #21
        bne regs
        st0 #0
        st1 #0
        st2 #0
        st0 #2
        ldy #16
rows:   ldx #32
full:   st1 #$80
        st2 #0
        dex
        bne full
        ldx #32
empty:  st1 #$90
        st2 #0
        dex
        bne empty
        dey
        bne rows
        st0 #0
        st1 #0
        st2 #8
        st0 #2
        tia diamond,2,32
        st0 #0
        st1 #0
        st2 #9
        st0 #2
        tia nothing,2,32
        st0 #0
        st1 #0
        st2 #10
        st0 #2
        tia beacon,2,128
        st0 #0
        st1 #0
        st2 #11
        st0 #2
        tia sprite,2,8
        st0 #19
        st1 #0
        st2 #11
        st0 #5
        st1 #$c0
        st2 #0
        rts

setting:
        db 10,2,2,11,31,4,12,2,18,13,223,0,14,14,0,9,0,0,6,0,0
digits: db "0123456789ABCDEF"
ended:  db "ALL SEEN"
colours:
        dw $043,$1cf,$1ff,$1ff
amber:  dw $179
diamond:
        dw $1800,$2400,$4200,$8100,$8100,$4200,$2400,$1800
        ds 16,0
nothing:
        ds 32,0
beacon:
        dw $0180,$03c0,$07e0,$0ff0,$1ff8,$3ffc,$7ffe,$ffff
        dw $ffff,$7ffe,$3ffc,$1ff8,$0ff0,$07e0,$03c0,$0180
        ds 96,0
sprite:
        dw 168,152,80,$80
        org $fff6
        dw begin,begin,begin,begin,begin
