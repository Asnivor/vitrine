; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Neo6502: the program in BASIC's place, at 0800. The board has no parts but the 65C02
; and the RP2040, so it tries the RP2040's calls. The screen says:
;   the RAM from the program's end to FBFF
;   how many loops the 65C02 does in a tenth of a second
;   what the maths calls make of some numbers, as text
;   what the files' calls say without a stick, the I2C bus without a device, and a sprite that isn't there
;   the colours, then a picture of shapes, letters and pictures, one of tiles, sprites and the turtle
;   each key's code and character until Escape is let go; the gamepad and the mouse on the way; then DONE
; Between them come notes, slides, noise and each sound effect. The text is in the RAM too, from 7000.
        cpu 65c02
PTR     equ $02                 ; an inline list
AT      equ $04                 ; the text's next place in the RAM
COUNT   equ $06
MARK    equ $08
FAULT   equ $09
LAST    equ $0A
BEFORE  equ $0B
WALK    equ $0D
LEFT    equ $0E
TEXT    equ $7000
MAP     equ $7800
ART     equ $7900               ; the pictures' memory, made here and copied
GROUP   equ $FF00
CALL    equ $FF01
ERROR   equ $FF02
PARAM   equ $FF04

        org $0800
start:  sei
        cld
        ldx #$FF
        txs
        lda #lo(TEXT)
        sta AT
        lda #hi(TEXT)
        sta AT+1
        stz FAULT

; ---- RAM ----
        lda #hi(done+$FF)
        ldy #$FC
        jsr ram
        ldy #0                  ; the text's place clear again
        lda #0
.wipe:  sta TEXT,y
        sta TEXT+$100,y
        sta TEXT+$200,y
        sta TEXT+$300,y
        iny
        bne .wipe
        jsr api
        db 2,12,0               ; clear the screen
        jsr say
        db "VITRINE NEO6502 TEST ROM",13,13,"RAM ",0
        lda FAULT
        beq .good
        jsr say
        db "BAD",0
        bra .ram1
.good:  jsr say
        db "GOOD",0
.ram1:  jsr say
        db 13,"FIRMWARE ",0
        ldx #0
.vers:  jsr api
        db 1,11,0               ; the firmware's version
        lda PARAM,x
        ora #'0'
        phx
        jsr put
        plx
        inx
        cpx #3
        bne .vers

; ---- speed ----
        jsr edge
        stz COUNT
        stz COUNT+1
        ldy #10
.loop:  inc COUNT
        bne .low
        inc COUNT+1
.low:   lda #1
        sta CALL
        sta GROUP               ; the clock
        lda PARAM
        cmp LAST
        beq .loop
        sta LAST
        dey
        bne .loop
        jsr say
        db " LOOPS ",0
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex

; ---- numbers ----
        jsr say
        db 13,"MATHS",0
        ldx #0
.sums:  phx                     ; two numbers, a call, and the answer as text
        ldy #0
.copy:  lda sums,x
        inx
        sta NUMS,y
        iny
        cpy #10
        bne .copy
        lda sums,x
        beq .unary
        dec a
.unary: sta CALL
        lda #lo(NUMS)
        sta PARAM
        lda #hi(NUMS)
        sta PARAM+1
        lda #2                  ; the two numbers' bytes take turns
        sta PARAM+2
        lda #lo(ANSWER)
        sta PARAM+4
        lda #hi(ANSWER)
        sta PARAM+5
        lda #4
        sta GROUP
        lda ERROR
        beq .shown
        jsr say
        db " E",0
        bra .next
.shown: lda #34
        sta CALL
        lda #4
        sta GROUP
        lda #' '
        jsr put
        ldy #0
.text:  lda ANSWER+1,y
        phy
        jsr put
        ply
        iny
        cpy ANSWER
        bne .text
.next:  pla
        clc
        adc #11
        tax
        cpx #SUMS*11
        bne .sums

; ---- what isn't there ----
        jsr say
        db 13,"ERRORS",0
        jsr api
        db 3,2,4
        dw name,$6000
        jsr error
        jsr api
        db 10,6,2,$50,0
        jsr error
        jsr api
        db 6,2,8,200,1,0,1,0,0,0,0
        jsr error
        jsr api
        db 12,2,8,0,0,0,$70,0,0,1,0
        jsr error
        jsr api
        db 9,99,0               ; no such call: nothing happens
        jsr error

; ---- colours ----
        lda #13
        jsr put
        ldx #0
.ink:   txa
        ora #$90
        jsr raw
        lda #' '
        jsr raw
        jsr raw
        inx
        cpx #16
        bne .ink
        lda #$90
        jsr raw
        lda #$82
        jsr raw
        lda #13
        jsr put
        ldx #60
        jsr wait

        jsr sound
        jsr art
        jsr shapes
        jsr tiles
        jsr sprite

; ---- the keyboard, the gamepad and the mouse ----
        jsr api
        db 2,12,0
        jsr say
        db "KEYS",13,0
        jsr api
        db 11,2,1,1             ; the pointer
        jsr api
        db 11,5,1,3
        ldx #$65
        lda #0
.none:  sta OLD-1,x
        dex
        bne .none
        stz LAST
.keys:  ldx #0
.key:   stx PARAM
        lda #2
        sta CALL
        lda #1
        sta GROUP
        lda PARAM
        cmp OLD,x
        beq .same
        sta OLD,x
        cmp #0
        beq .up
        phx
        txa
        jsr hex
        lda PARAM+1             ; the modifiers
        jsr hex
        lda #1
        sta CALL
        inc a
        sta GROUP               ; the character
        lda PARAM
        jsr hex
        lda #' '
        jsr put
        plx
        bra .same
.up:    cpx #$29
        beq .done
.same:  inx
        cpx #$65
        bne .key
        lda #1                  ; the gamepad and the keys that do the same
        sta CALL
        lda #7
        sta GROUP
        lda PARAM
        cmp LAST
        beq .pad
        sta LAST
        pha
        lda #'P'
        jsr put
        pla
        jsr hex
        lda #' '
        jsr put
.pad:   jsr api
        db 11,3,0               ; the mouse's place and buttons
        lda PARAM+4
        cmp LEFT
        bne .moved
        jmp .keys
.moved:
        sta LEFT
        ldy #4
.keep:  lda PARAM,y
        sta NUMS,y
        dey
        bpl .keep
        lda #'M'
        jsr put
        ldy #0
.mouse: lda NUMS,y
        phy
        jsr hex
        ply
        iny
        cpy #5
        bne .mouse
        lda #' '
        jsr put
        jmp .keys
.done:  jsr say
        db 13,"DONE",0
.stop:  bra .stop

; ---- sound: a chord, slides, noises, then all the effects on three channels ----
sound:  jsr api
        db 8,4,8,0,6,1,30,0,0,0,0
        jsr api
        db 8,4,8,1,74,1,30,0,0,0,0
        jsr api
        db 8,4,8,2,136,1,30,0,0,0,0
        jsr api
        db 8,4,8,3,200,0,40,0,20,0,0
        jsr api
        db 8,7,9,0,$D0,7,20,0,0,0,1,60 ; noise
        jsr api
        db 8,7,9,1,$E8,3,40,0,$F0,$FF,0,40
        jsr api
        db 8,6,1,0              ; two on the first channel
        lda PARAM
        jsr hex
        ldx #40
        jsr wait
        jsr api
        db 8,1,0
        ldx #0
.play:  txa
.mod:   cmp #3
        bcc .chan
        sbc #3
        bra .mod
.chan:  sta PARAM
        stx PARAM+1
        lda #5
        sta CALL
        lda #8
        sta GROUP
        phx
        ldx #5
        jsr wait
        plx
        inx
        cpx #24
        bne .play
        ldx #30
        jsr wait
        jsr api
        db 8,1,0
        rts

; ---- pictures: four tiles, two small sprites and a large one ----
art:    lda #lo(ART)
        sta PTR
        lda #hi(ART)
        sta PTR+1
        ldy #0
        lda #0
.head:  sta (PTR),y
        iny
        bne .head
        lda #1
        sta ART
        lda #4
        sta ART+1
        lda #2
        sta ART+2
        lda #1
        sta ART+3
        inc PTR+1
        ldx #5                  ; pages: 6 pictures of 128 bytes and one of 512
.page:  tya
        lsr a
        lsr a
        lsr a
        sta MARK                ; the row
        tya
        and #7
        eor MARK
        and #7
        sta MARK
        txa
        asl a
        asl a
        asl a
        asl a
        ora MARK
        sta (PTR),y
        iny
        bne .page
        inc PTR+1
        dex
        bne .page
        jsr api
        db 12,2,8,0
        dw ART
        db $90,0,0
        dw 256+6*128+512
        rts

shapes: jsr api
        db 2,12,0
        ldx #40
.lines: stz PARAM+1
        stz PARAM+3
        stz PARAM+5
        stz PARAM+7
        stx PARAM+4
        lda #64
        phx
        jsr ink
        plx
        txa
        asl a
        asl a
        sta PARAM
        stz PARAM+2
        lda #160
        sta PARAM+4
        lda #200
        sta PARAM+6
        lda #2
        jsr draw
        dex
        bne .lines
        jsr api
        db 5,1,5,0,3,0,1,0
        jsr api
        db 5,3,8,200,0,10,0,50,1,60,0
        jsr api
        db 5,1,5,$FF,5,$FF,1,0  ; over what is there, solid
        jsr api
        db 5,4,8,180,0,40,0,45,1,100,0
        jsr api
        db 5,1,5,0,6,0,1,0
        jsr api
        db 5,4,8,$F0,$FF,120,0,60,0,250,0 ; off the picture
        jsr api
        db 5,1,5,0,2,0,3,0
        jsr api
        db 5,6,6,60,0,205,0
        dw words
        jsr api
        db 5,1,5,0,4,1,1,1      ; turned over
        jsr api
        db 5,7,5,180,0,120,0,2
        jsr api
        db 5,1,5,0,4,0,2,2
        jsr api
        db 5,7,5,210,0,120,0,$C0
        ldx #60
        jsr wait
        jsr api
        db 5,32,4,2,255,128,0   ; another green
        ldx #20
        jsr wait
        jsr api
        db 5,34,0
        rts

; A map of 16 by 8 tiles, moved along under a window, then large.
tiles:  jsr api
        db 2,12,0
        lda #1
        sta MAP
        lda #16
        sta MAP+1
        lsr a
        sta MAP+2
        ldx #0
.map:   txa
        and #7
        cmp #4
        bcc .tile
        ora #$F0
.tile:  sta MAP+3,x
        inx
        bpl .map
        stz WALK
.move:  jsr api
        db 5,1,5,0,1,0,1,0
        lda #lo(MAP)
        sta PARAM
        lda #hi(MAP)
        sta PARAM+1
        lda WALK
        sta PARAM+2
        stz PARAM+3
        lsr a
        sta PARAM+4
        stz PARAM+5
        lda #35
        jsr draw
        jsr api
        db 5,8,8,20,0,20,0,149,0,120,0
        jsr api
        db 5,1,5,0,1,0,2,0
        jsr api
        db 5,8,8,160,0,30,0,47,1,199,0
        ldx #1
        jsr wait
        lda WALK
        clc
        adc #3
        sta WALK
        cmp #90
        bcc .move
        rts

; Sprites that cross, the turtle and what touches what.
sprite: jsr api
        db 9,1,1,127
        jsr api
        db 9,2,2,30,0
        jsr api
        db 9,3,4,60,0,5,1
        jsr api
        db 9,2,2,100,0
        jsr api
        db 9,3,4,80,0,6,1
        stz WALK
.step:  lda WALK
        sta PARAM+1
        stz PARAM+2
        lda #90
        sta PARAM+3
        stz PARAM+4
        stz PARAM
        stz PARAM+5
        stz PARAM+6
        stz PARAM+7
        jsr .set
        lda #1
        sta PARAM
        sta PARAM+5
        lda #200
        sec
        sbc WALK
        sta PARAM+1
        jsr .set
        lda #2
        sta PARAM
        lda #$40
        sta PARAM+5
        lda WALK
        sta PARAM+3
        and #3
        sta PARAM+6
        jsr .set
        ldx #1
        jsr wait
        lda WALK
        clc
        adc #2
        sta WALK
        cmp #160
        bne .step
        jsr api
        db 6,4,3,0,1,200        ; near enough
        lda PARAM
        jsr hex
        jsr api
        db 6,3,1,2
        jsr api
        db 6,1,0
        jsr api
        db 9,4,0
        ldx #10
        jmp wait
.set:   lda #2
        sta CALL
        lda #6
        sta GROUP
        rts

; ---- the calls ----
; What follows the JSR: the group, the call, how many bytes of parameters, and they.
api:    pla
        sta PTR
        pla
        sta PTR+1
        phx
        jsr byte
        pha
        jsr byte
        sta CALL
        jsr byte
        tay
        ldx #0
        cpy #0
        beq .go
.more:  jsr byte
        sta PARAM,x
        inx
        dey
        bne .more
.go:    pla
        sta GROUP
        plx
        lda PTR+1
        pha
        lda PTR
        pha
        rts
byte:   inc PTR
        bne .same
        inc PTR+1
.same:  lda (PTR)
        rts

draw:   sta CALL                ; a call of the graphics'
        lda #5
        sta GROUP
        rts
ink:    pha
        txa
        and #15
        sta PARAM
        pla
        bra draw

say:    pla
        sta PTR
        pla
        sta PTR+1
.next:  jsr byte
        beq .end
        jsr put
        bra .next
.end:   lda PTR+1
        pha
        lda PTR
        pha
        rts

; To the screen and the RAM.
put:    sta (AT)
        inc AT
        bne raw
        inc AT+1
raw:    pha
        sta PARAM
        lda #6
        sta CALL
        lda #2
        sta GROUP
        pla
        rts

error:  lda ERROR
        pha
        lda #' '
        jsr put
        pla
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
        bra put

; The clock's next step, and X pictures.
edge:   jsr .now
        sta LAST
.same:  jsr .now
        cmp LAST
        beq .same
        sta LAST
        rts
.now:   lda #1
        sta CALL
        sta GROUP
        lda PARAM
        rts
wait:   jsr .now
        sta BEFORE
.same:  jsr .now
        cmp BEFORE
        beq .same
        dex
        bne wait
        rts
.now:   lda #37
        jsr draw
        lda PARAM
        rts

; Pages A to Y-1: each byte its place's, then the opposite.
ram:    sta LAST
        sty COUNT
        ldx #0
.pass:  stx MARK
        lda LAST
        sta PTR+1
        stz PTR
        ldy #0
.fill:  tya
        eor PTR+1
        eor MARK
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        lda PTR+1
        cmp COUNT
        bne .fill
        lda LAST
        sta PTR+1
.check: tya
        eor PTR+1
        eor MARK
        cmp (PTR),y
        beq .good
        inc FAULT
.good:  iny
        bne .check
        inc PTR+1
        lda PTR+1
        cmp COUNT
        bne .check
        dex
        cpx #$FE                ; 0, then FF
        bne .pass
        rts

name:   db 6,"NO.BAS"
words:  db 9,"NEO*6502!"

; Two numbers with their bytes in turn (kind, then four of the value, low first), and the call and one.
sums:   db 0,0,30,0,0,0,0,0,0,0,20                                 ; sin 30
        db 0,0,2,10,0,0,0,0,0,0,8                                  ; 2^10
        db 0,0,1,3,0,0,0,0,0,0,4                                   ; 1/3
        db $40,0,$F9,6,$02,0,$15,0,$50,0,3                         ; 1E10*6
        db 0,0,100,0,0,0,0,0,0,0,25                                ; log 100
        db 0,0,2,0,0,0,0,0,0,0,24                                  ; exp 2
        db 0,0,2,0,0,0,0,0,0,0,19                                  ; the root of 2
        db 0,0,1,1,0,0,0,0,0,0,10                                  ; the angle of 1,1
        db 0,0,$39,7,$30,0,0,0,0,0,6                               ; 12345 mod 7
        db 0,0,7,0,0,0,0,0,0,0,5                                   ; 7 div 0
        db 0,0,1,0,0,0,0,0,0,0,28                                  ; a number by chance
        db $FF-$FF,0,$C7,3,$CF,0,$FF,0,$FF,0,3                     ; -12345*3
SUMS    equ 12
NUMS:   ds 16,0
ANSWER: ds 32,0
OLD:    ds $66,0
done:
