; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our HuCard. A cyan diamond grid, an amber beacon, and a split at line 112.
; RUN changes the background. Timer and video handlers leave their marks at $2010.
        cpu huc6280
        org $e000
start:
        sei
        csh
        cld
        lda #$f8
        tam #2
        lda #$ff
        tam #1
        ldx #255
        txs
        tii message,$2020,8
        stz $10
        stz $11
        stz $0400
        stz $0402
        stz $0403
        tia colours,$0404,8
        lda #1
        sta $0402
        sta $0403
        tia amber,$0404,2
        stz $0403

; Screen geometry, 32 by 28 characters.
        st0 #10
        st1 #2
        st2 #2
        st0 #11
        st1 #31
        st2 #4
        st0 #12
        st1 #2
        st2 #18
        st0 #13
        st1 #223
        st2 #0
        st0 #14
        st1 #14
        st2 #0
        st0 #6
        st1 #176
        st2 #0
; Tile map points at pattern $80.
        st0 #0
        st1 #0
        st2 #0
        st0 #2
        ldy #4
        clx
fill:
        st1 #$80
        st2 #0
        dex
        bne fill
        dey
        bne fill
        st0 #0
        st1 #0
        st2 #8
        st0 #2
        tia diamond,2,32
        st0 #0
        st1 #0
        st2 #9
        st0 #2
        tia beacon,2,128
        st0 #0
        st1 #0
        st2 #10
        st0 #2
        tia sprite,2,8
        st0 #19
        st1 #0
        st2 #10
        st0 #5
        st1 #204
        st2 #0

; Six separate oscillator periods, alternating pan.
        lda #$ff
        sta $0801
        clx
voice:
        stx $0800
        lda #$40
        sta $0804
        stz $0804
        cly
wave:
        tya
        sta $0806
        iny
        cpy #32
        bne wave
        lda periods,x
        sta $0802
        lda #1
        sta $0803
        lda pan,x
        sta $0805
        lda #$96
        sta $0804
        inx
        cpx #6
        bne voice

        lda #32
        sta $0c00
        lda #1
        sta $0c01
        sta $1402
        cli
loop:
        bra loop

timer:
        pha
        lda #$54
        sta $10
        stz $1403
        pla
        rti

video:
        pha
        lda abs:$0000
        and #4
        beq blank
        lda #$52
        sta $11
        lda #2
        sta $0402
        tia violet,$0404,2
        bra done
blank:
        lda #2
        sta $0402
        tia cyan,$0404,2
        lda #3
        sta $1000
        dec a
        dec a
        sta $1000
        lda $1000
        sta $12
        stz $1000
        lda $1000
        sta $13
        and #8
        beq pressed
        stz $0402
        tia navy,$0404,2
        bra done
pressed:
        stz $0402
        tia bright,$0404,2
done:
        pla
        rti

message:
        db "BLOCK OK"
periods:
        db 252,212,171,125,84,40
pan:
        db $fd,$df,$fd,$df,$fd,$df
colours:
navy:
        dw $043,$085
cyan:
        dw $1cf,$1ff
amber:
        dw $179
violet:
        dw $0af
bright:
        dw $119
diamond:
        dw $1800,$2400,$4200,$8100,$8100,$4200,$2400,$1800
        ds 16,0
beacon:
        dw $0180,$03c0,$07e0,$0ff0,$1ff8,$3ffc,$7ffe,$ffff
        dw $ffff,$7ffe,$3ffc,$1ff8,$0ff0,$07e0,$03c0,$0180
        ds 96,0
sprite:
        dw 168,152,72,$80
        org $fff6
        dw start,video,timer,start,start
