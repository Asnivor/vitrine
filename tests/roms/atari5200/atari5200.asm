; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Atari 5200, 8K of it. The picture is the Atari computers' (tests/roms/atari800):
; eleven rows of text, then a line or two of each other mode of the ANTIC, and at the end the GTIA's three modes.
; The rows of the text:
;   0      the title; the four players are at its right
;   1      the RAM
;   2      the ROM at F000 and F800, and the cartridge at 8000 and A000, which are the same twice
;   4      the GTIA's kind (0F NTSC), the ANTIC's last line over 2, and the loops between two frames
;   5      the loops until one of the POKEY's timers has ended, and that its random numbers are ones
;   6      the collisions: player 0 with the text and the other players, missile 0 with the players
;   7      a stick with no current in it, which POKEY counts to its end: E4
;   8      the sounds, and where the tests end
;   9-10   the four lower buttons; for each of the four controllers its key (the scan's code with bit 0 set, or 0) and its
;          upper button (Break's interrupt, a key's, and Shift); then the eight sticks' ways
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
FRAMES  equ $F2
SPLIT   equ $F3
KEEP    equ $F4
SPOT    equ $F6
IDLE    equ $90
SEEN    equ $B0
CODES   equ $80
RAM_SKIP equ 0
LINES   equ 20
PER_ROW equ 13
KEYROW  equ 9
LIST    equ $0A00
COPY    equ $0B00
SCREEN  equ $1000
PLAYERS equ $1800
HPOSP0  equ $C000
SIZEP0  equ $C008
GRAFP0  equ $C00D
PAL     equ $C014
COLPM0  equ $C012
PRIOR   equ $C01B
GRACTL  equ $C01D
HITCLR  equ $C01E
CONSOL  equ $C01F
AUDF1   equ $E800
AUDCTL  equ $E808
STIMER  equ $E809
KBCODE  equ $E809
RANDOM  equ $E80A
POTGO   equ $E80B
IRQEN   equ $E80E
SKCTL   equ $E80F
DMACTL  equ $D400
CHACTL  equ $D401
DLISTL  equ $D402
PMBASE  equ $D407
CHBASE  equ $D409
WSYNC   equ $D40A
VCOUNT  equ $D40B
NMIEN   equ $D40E
NMIRES  equ $D40F

        org $A000
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        sta GRACTL
        tax
.quiet: sta $C000,x
        sta $E800,x
        inx
        cpx #15
        bne .quiet
        lda #3
        sta SKCTL
        lda #2
        ldx #$40
        jsr extent
        pha
        tax
        lda #2
        jsr region
        sta KEEP
        lda #lo(nmi)
        sta $0200
        lda #hi(nmi)
        sta $0201
        lda #lo(irq)
        sta $0202
        lda #hi(irq)
        sta $0203
        jsr picture

        jsr say
        db 0,0,"VITRINE TEST ROM - 5200",0
        jsr say
        db 0,1,"RAM 0000 TO ",0
        pla
        jsr hex
        jsr then
        db " ",0
        pla
        ora KEEP
        jsr verdict

        jsr say
        db 0,2,"ROM ",0
        ldx #0
        ldy #0
.rom:   lda $F000,x
        cmp $F800,x
        bne .differ
        lda $F700,x
        cmp $FF00,x
        bne .differ
        inx
        bne .rom
        jmp .rom_done
.differ: iny
.rom_done: tya
        jsr verdict
        jsr then
        db " CARTRIDGE ",0
        ldx #0
        ldy #0
.cart:  lda $8000,x
        cmp $A000,x
        bne .differ2
        lda $9F00,x
        cmp $BF00,x
        bne .differ2
        inx
        bne .cart
        jmp .cart_done
.differ2: iny
.cart_done: tya
        jsr verdict

        jsr say
        db 0,4,"GTIA ",0
        lda PAL
        jsr hex
        lda #0
        sta COUNT
        jsr frame
        ldx FRAMES
.lines: lda VCOUNT
        cmp COUNT
        bcc .less
        sta COUNT
.less:  cpx FRAMES
        beq .lines
        jsr then
        db " LINES ",0
        lda COUNT
        jsr hex
        jsr then
        db " LOOPS ",0
        jsr frame
        ldx #0
        stx COUNT+1
        lda FRAMES
.loop:  inx
        bne .low
        inc COUNT+1
.low:   cmp FRAMES
        beq .loop
        stx COUNT
        jsr counted

        jsr say
        db 0,5,"TIMER ",0
        lda #$FF
        sta AUDF1
        sta STIMER
        lda #1
        sta IRQEN
        ldx #0
        stx COUNT+1
.timer: inx
        bne .low2
        inc COUNT+1
        beq .over
.low2:  lda IRQEN
        and #1
        bne .timer
.over:  stx COUNT
        lda #0
        sta IRQEN
        jsr counted
        jsr then
        db " RANDOM ",0
        ldx #1
        ldy #0
.random: lda RANDOM
        cmp RANDOM
        beq .same
        iny
.same:  inx
        bne .random
        tya
        bmi .random_good        ; at least half of them differ
        lda #1
        db $2C                  ; skips the next instruction
.random_good: lda #0
        jsr verdict

        jsr say
        db 0,6,"COLLISIONS ",0
        jsr frame
        sta HITCLR
        jsr frame
        jsr frame
        lda $C004
        jsr hex
        lda $C00C
        jsr hex
        lda $C008
        jsr hex

        jsr say
        db 0,7,"STICK ",0
        lda #0
        sta CONSOL
        jsr frame
        sta POTGO
        jsr frame
        jsr frame
        lda $E800
        jsr hex
        jsr say
        db 0,8,"SOUND ",0
        ldx #6
.voice: lda pitches,x           ; a voice at a time, each with another noise
        sta AUDF1,x
        lda pitches+1,x
        sta AUDF1+1,x
        jsr frame
        jsr frame
        jsr frame
        lda #0
        sta AUDF1+1,x
        dex
        dex
        bpl .voice
        lda #2                  ; the keys come again and again, as the console's own ROM has it
        sta SKCTL
        jsr then
        db "DONE",0
        jsr between
        jmp keys

counted: lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  lda FRAMES
.wait:  cmp FRAMES
        beq .wait
        rts

; each controller in turn gets the POKEY for two frames, and then the sticks are measured
between: ldx #3
.player: txa
        ora #4
        sta CONSOL
        jsr frame
        lda #0
        sta IRQEN
        lda #$C0
        sta IRQEN
        jsr frame
        jsr frame
        ldy #0
        lda IRQEN
        eor #$C0
        and #$C0
        sta CODES+4,x
        and #$40
        beq .no_key
        lda KBCODE
        and #$1E
        ora #1
        tay
.no_key: sty CODES,x
        lda SKCTL
        and #8
        ora CODES+4,x
        sta CODES+4,x
        dex
        bpl .player
        lda #0
        sta IRQEN
        sta POTGO
        jsr frame
        jmp frame
scan:   cpx #12
        bcs .stick
        cpx #4
        bcs .code
        lda $C010,x             ; the GTIA's
        rts
.code:  lda CODES-4,x
        rts
.stick: lda $E800-12,x
        rts
pitches: db 121,$A4, 96,$84, 81,$C4, 60,$24

; the display list, a screen full of its own low addresses under the text, and the players
picture: ldx #lists_end-lists
.list:  lda lists-1,x
        sta LIST-1,x
        dex
        bne .list
.fill:  txa
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        lda #0
        sta SCREEN,x
        sta SCREEN+440-256,x
        sta PLAYERS+$300,x
        sta PLAYERS+$400,x
        sta PLAYERS+$500,x
        sta PLAYERS+$600,x
        sta PLAYERS+$700,x
        inx
        bne .fill
        ldx #16
        lda #$FF
.shape: sta PLAYERS+$300+31,x
        sta PLAYERS+$400+31,x
        sta PLAYERS+$500+39,x
        sta PLAYERS+$600+31,x
        sta PLAYERS+$700+43,x
        dex
        bne .shape
        ldx #7
.where: lda places,x
        sta HPOSP0,x
        dex
        bpl .where
        ldx #8
.colour: lda colours,x
        sta COLPM0,x
        dex
        bpl .colour
        lda #lo(LIST)
        sta DLISTL
        lda #hi(LIST)
        sta DLISTL+1
        lda #$F8
        sta CHBASE
        lda #2
        sta CHACTL
        lda #hi(PLAYERS)
        sta PMBASE
        lda #3
        sta GRACTL
        lda #0
        sta COPYTO
        lda #hi(COPY)
        sta COPYTO+1
        lda #$C0
        sta NMIEN
        lda #$3E
        sta DMACTL
        rts
places: db 176,180,192,200, 178,186,194,202
colours: db $36,$C6,$76,$1A, $28,$CA,$94,$46,$00
lists:  db $70,$70,$70
        db $42
        dw SCREEN
        ds 10,2
        db 3,4,5,6,7, 8,9,10,11,12,13,14, $8F
        ds 7,15
        db $8F
        ds 7,15
        db $8F
        ds 8,15
        db $41
        dw LIST
lists_end:

nmi:    pha
        bit NMIRES
        bmi .split
        sta NMIRES
        inc FRAMES
        lda #0
        sta SPLIT
        lda #1
        sta PRIOR
        pla
        rti
.split: lda SPLIT               ; each of the GTIA's modes in turn
        clc
        adc #$40
        sta SPLIT
        ora #1
        sta WSYNC
        sta PRIOR
        pla
irq:    rti

glyph:  pha
        lda ROW
        asl a
        asl a
        adc ROW                 ; x 5, and then x 8 in sixteen bits
        sta SPOT
        lda #0
        sta SPOT+1
        ldy #3
.twice: asl SPOT
        rol SPOT+1
        dey
        bne .twice
        lda SPOT+1
        ora #hi(SCREEN)
        sta SPOT+1
        ldy COLUMN
        pla
        sec
        sbc #' '
        sta (SPOT),y
        rts

        include "../common/say6502.asm"
        include "../common/keys6502.asm"

        org $BFE8
        db "VITRINE"
        org $BFFC
        dw $FFFF
        dw $A000
