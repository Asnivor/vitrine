; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Famicom and the NES: Nintendo's MMC3 with 16K for the program, 8K for the picture
; and 8K of RAM. An NMI comes with each picture. The text's rows:
;   1  the title
;   3  the RAM, pages 2 to 5
;   4  the cartridge's RAM
;   6  the loops between two NMIs
;   7  the loops from the blank's end to the first sprite's hit
;   8  the MMC3's interrupts in sixteen pictures: one each, after 160 lines, which gives the lines below more red
;   9  the loops until the sound part's own interrupt, and until a sample of 17 bytes has ended
;  11  the voices, one after the other
;  13  the buttons of the two controllers that have been held since the start
; Below are the colours 1 to 3 of the background's four palettes, and of the sprites' as well as sprites turned about.
        cpu 6502
VARS    equ $10
FRAMES  equ $20
IRQS    equ $21
COUNT   equ $22
KEEP    equ $24
SEEN    equ $26
SHOWN   equ $28
SPRITES equ $0200
COPY    equ $0600

PPUCTRL equ $2000
PPUMASK equ $2001
PPUSTAT equ $2002
SCROLL  equ $2005
PPUADDR equ $2006
PPUDATA equ $2007
SPRDMA  equ $4014
APUSTAT equ $4015
JOY1    equ $4016
JOY2    equ $4017

        org $BFF0
        db "NES",$1A,1,1,$42,$08
        db 0,0,$70,0,2,0,0,1    ; NES 2.0, 8K of RAM on a battery's place

        org $C000
start:  sei
        cld
        ldx #$40
        stx JOY2                ; no interrupts from the sound part
        ldx #$FF
        txs
        inx
        stx PPUCTRL
        stx PPUMASK
        stx $4010
        stx $E000
        bit PPUSTAT
.first: bit PPUSTAT
        bpl .first
        txa
.clear: sta $00,x
        sta COPY,x
        inx
        bne .clear
.second: bit PPUSTAT
        bpl .second
        lda #hi(COPY)
        sta COPYTO+1
        ldx #5                  ; the MMC3's banks in their order
.bank:  stx $8000
        lda banks,x
        sta $8001
        dex
        bpl .bank
        lda #$80
        sta $A001
        lda #0
        sta $A000               ; pages of names side by side
        jsr screen

        jsr say
        db 2,1,"VITRINE TEST ROM - FAMICOM",0
        jsr say
        db 2,3,"RAM ",0
        lda #2
        ldx #6
        jsr region
        jsr verdict
        jsr say
        db 2,4,"CARTRIDGE RAM ",0
        lda #$60
        ldx #$80
        jsr region
        jsr verdict
        jsr sprites
        jsr on

        jsr frame
        jsr loops
        jsr off
        jsr say
        db 2,6,"LOOPS ",0
        jsr counted

        jsr on
        jsr frame
        lda #0
        sta COUNT
        sta COUNT+1
.old:   bit PPUSTAT
        bvs .old
.hit:   inc COUNT
        bne .low
        inc COUNT+1
.low:   bit PPUSTAT
        bvc .hit
        jsr off
        jsr say
        db 2,7,"SPRITE ",0
        jsr counted

        jsr on
        jsr frame
        lda #0
        sta IRQS
        cli
        ldx #16
.wait:  jsr frame
        dex
        bne .wait
        sei
        jsr off
        jsr say
        db 2,8,"INTERRUPTS ",0
        lda IRQS
        jsr hex

        jsr on
        jsr frame
        lda #0
        sta JOY2                ; the interrupt on
        jsr until
        lda #$40
        sta JOY2
        jsr off
        jsr say
        db 2,9,"SOUND ",0
        jsr counted
        jsr on
        jsr frame
        lda #$8F
        sta $4010
        lda #lo(sample/64)
        sta $4012
        lda #1
        sta $4013
        lda #$10
        sta APUSTAT
        jsr until
        lda #0
        sta $4010
        sta APUSTAT
        jsr off
        jsr then
        db " SAMPLE ",0
        jsr counted
        jsr on

        lda #$0F
        sta APUSTAT
        ldx #0
.voice: jsr frame
        jsr frame
        lda notes,x
        cmp #$FF
        beq .quiet
        tay
        inx
        lda notes,x
        inx
        sta $4000,y
        jmp .voice
.quiet: lda #0
        sta APUSTAT
        jsr off
        jsr say
        db 2,11,"VOICES DONE",0
        lda COPYTO
        sta KEEP
        jsr on
        lda #$FF
        sta SHOWN
        cli

keys:   jsr frame
        ldx #1
        stx JOY1
        dex
        stx JOY1
        ldy #8
.bits:  lda JOY1
        lsr a
        rol COUNT
        lda JOY2
        lsr a
        rol COUNT+1
        dey
        bne .bits
        lda COUNT
        ora SEEN
        sta SEEN
        lda COUNT+1
        ora SEEN+1
        sta SEEN+1
        eor SEEN
        eor SHOWN
        beq keys
        jsr off
        lda KEEP
        sta COPYTO
        jsr say
        db 2,13,"KEYS ",0
        lda SEEN
        jsr hex
        jsr then
        db " ",0
        lda SEEN+1
        jsr hex
        lda SEEN
        eor SEEN+1
        sta SHOWN
        lda SEEN+1
        ora #$30                ; a Famicom's second one has no Select and Start
        and SEEN
        cmp #$FF
        bne .more
        jsr say
        db 2,14,"ALL KEYS SEEN",0
.more:  jsr on
        jmp keys

; the loops until an interrupt of the 2A03's is wanted
until:  lda #0
        sta COUNT
        sta COUNT+1
.loop:  inc COUNT
        bne .low
        inc COUNT+1
        beq .end
.low:   lda APUSTAT
        and #$C0
        beq .loop
.end:   rts
loops:  ldx #0
        stx COUNT+1
        lda FRAMES
.loop:  inx
        bne .low
        inc COUNT+1
.low:   cmp FRAMES
        beq .loop
        stx COUNT
        rts
counted: lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex
frame:  lda FRAMES
.same:  cmp FRAMES
        beq .same
        rts

; the picture on with the next blank, or off
on:     lda PPUSTAT
.blank: lda PPUSTAT
        bpl .blank
        lda #$80
        sta PPUCTRL
        jmp show
off:    lda #0
        sta PPUCTRL
        sta PPUMASK
        rts
show:   lda #0
        sta $2003
        lda #hi(SPRITES)
        sta SPRDMA
        lda #0
        sta PPUADDR
        sta PPUADDR
        sta SCROLL
        sta SCROLL
        lda #160
        sta $C000
        sta $C001
        sta $E000
        sta $E001
        lda #$88                ; the sprites from the upper half
        sta PPUCTRL
        lda #$1E
        sta PPUMASK
        rts
nmi:    pha
        jsr show
        inc FRAMES
        pla
        rti
irq:    pha
        sta $E000
        inc IRQS
        lda #$3E
        sta PPUMASK
        pla
        rti

; the character A at ROW and COLUMN, with the picture off
glyph:  pha
        lda ROW
        lsr a
        lsr a
        lsr a
        ora #$20
        sta PPUADDR
        lda ROW
        asl a
        asl a
        asl a
        asl a
        asl a
        ora COLUMN
        sta PPUADDR
        pla
        sta PPUDATA
        rts

screen: lda #$3F
        sta PPUADDR
        lda #0
        sta PPUADDR
        tax
.colour: lda colours,x
        sta PPUDATA
        inx
        cpx #32
        bne .colour
        lda #$20
        sta PPUADDR
        lda #0
        sta PPUADDR
        ldy #8                  ; both pages, colours and all
        tax
.clear: sta PPUDATA
        inx
        bne .clear
        dey
        bne .clear
        ldx #0                  ; rows 20 to 23: twelve colours of the background
.row:   txa
        lsr a
        lsr a
        ora #$22
        sta PPUADDR
        txa
        and #3
        asl a
        asl a
        asl a
        asl a
        asl a
        ora #$80
        sta PPUADDR
        ldy #0
.tile:  lda strip,y
        sta PPUDATA
        iny
        cpy #32
        bne .tile
        inx
        cpx #4
        bne .row
        lda #$23
        sta PPUADDR
        lda #$E8
        sta PPUADDR
        ldy #0
.parts: tya
        lsr a
        tax
        lda parts,x
        sta PPUDATA
        iny
        cpy #8
        bne .parts
        rts
sprites: ldx #0
.copy:  lda list,x
        sta SPRITES,x
        inx
        cpx #list_end-list
        bne .copy
        lda #$FF
.rest:  sta SPRITES,x
        inx
        bne .rest
        rts

banks:  db 0,2,4,5,6,7
colours: db $0F,$30,$16,$2A, $0F,$12,$22,$32, $0F,$17,$27,$37, $0F,$1A,$2A,$3A
        db $0F,$11,$21,$31, $0F,$14,$24,$34, $0F,$18,$28,$38, $0F,$1C,$2C,$3C
parts:  db $00,$55,$AA,$FF
strip:  db 1,1,1,2,2,3,3,0, 1,1,1,2,2,3,3,0, 1,1,1,2,2,3,3,0, 1,1,1,2,2,3,3,0
; the first lies on the title
list:   db 8,'V',$00,16
        db 200,1,$00,16, 200,2,$00,26, 200,3,$00,36, 200,'R',$00,46
        db 200,1,$01,66, 200,2,$01,76, 200,3,$01,86, 200,'R',$41,96
        db 210,1,$02,16, 210,2,$02,26, 210,3,$02,36, 210,'R',$82,46
        db 210,1,$03,66, 210,2,$03,76, 210,3,$03,86, 210,'R',$C3,96
        db 176,'B',$20,60
list_end:
notes:  db $00,$9F, $01,$00, $02,$FD, $03,$08, $00,$90
        db $04,$5F, $05,$8A, $06,$FD, $07,$09, $04,$90
        db $08,$FF, $0A,$7E, $0B,$08, $08,$80
        db $0C,$1F, $0E,$04, $0F,$08, $0E,$87, $0C,$10, $FF

        include "../common/say6502.asm"
        align 64
sample: ds 17,$0F

        org $FFFA
        dw nmi,start,irq

; the tiles: colours 1 to 3, and from 20h on the letters in colour 1; the sprites have them in the other half
        org $10000
        ds 16,0
        ds 8,$FF
        ds 16,0
        ds 8,$FF
        ds 16,$FF
        org $10200
        font 16
        org $11000
        ds 16,0
        ds 8,$FF
        ds 16,0
        ds 8,$FF
        ds 16,$FF
        org $11200
        font 16
        org $11FFF
        db 0
