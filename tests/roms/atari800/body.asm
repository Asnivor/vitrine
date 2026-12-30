; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The program of the Ataris' test ROMs, from $F000 on, with our letters at $E000. XL is 1 for the machines with their
; memory switched at port B. All the picture is one display list: eleven rows of text, then a line or two of each other mode
; of the ANTIC, and at the end the GTIA's three modes. The rows of the text:
;   0      the title; the four players are at its right
;   1      the RAM, and on an XL that behind the ROMs
;   2      the XL's switched memory: how many banks of 16K
;   3      an XL's ROMs at 5000 and A000: S the self-test's, B the BASIC's, G the game's; the same for a cartridge
;   4      the GTIA's kind (01 PAL, 0F NTSC), the ANTIC's last line over 2, and the loops between two frames
;   5      the loops until one of the POKEY's timers has ended, and that its random numbers are ones
;   6      the collisions: player 0 with the text and the other players, missile 0 with the players
;   7      what the first disk drive answers when asked for its state: nothing, as an empty one counts as switched off
;   8      the sounds, and where the tests end
;   9-10   the sticks (two ports of the PIA), the four triggers, the console's keys, the last key, the POKEY's state and
;          whether BREAK has been pressed; then the eight paddles
VARS    equ $E0
COUNT   equ $F0
FRAMES  equ $F2
SPLIT   equ $F3
KEEP    equ $F4
SPOT    equ $F6
IDLE    equ $90
SEEN    equ $B0
RAM_SKIP equ 0
LINES   equ 18
PER_ROW equ 13
KEYROW  equ 9
MOVED   equ $0600
LIST    equ $0A00
COPY    equ $0B00
SCREEN  equ $1000
PLAYERS equ $1800
HPOSP0  equ $D000
SIZEP0  equ $D008
GRAFP0  equ $D00D
PAL     equ $D014
COLPM0  equ $D012
PRIOR   equ $D01B
GRACTL  equ $D01D
HITCLR  equ $D01E
CONSOL  equ $D01F
AUDF1   equ $D200
AUDCTL  equ $D208
STIMER  equ $D209
KBCODE  equ $D209
RANDOM  equ $D20A
POTGO   equ $D20B
SERIAL  equ $D20D
IRQEN   equ $D20E
SKCTL   equ $D20F
PORTA   equ $D300
PORTB   equ $D301
PACTL   equ $D302
PBCTL   equ $D303
DMACTL  equ $D400
CHACTL  equ $D401
DLISTL  equ $D402
PMBASE  equ $D407
CHBASE  equ $D409
WSYNC   equ $D40A
VCOUNT  equ $D40B
NMIEN   equ $D40E
NMIRES  equ $D40F

        org $E000
        font 8
        ds 64*8,$36

        org $F000
start:  sei
        cld
        lda #0                  ; no picture and no interrupts
        sta DMACTL
        sta NMIEN
        sta IRQEN
        sta GRACTL
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        tax
.quiet: sta $D000,x
        sta $D200,x
        inx
        cpx #15
        bne .quiet
        lda #$38
        sta PACTL
        lda #0
        sta PORTA
        lda #$3C
        sta PACTL
        lda #XL
        beq .inputs             ; the 400's and 800's port B is two more sticks
        lda #$3C                ; the levels first, or the ROM would go with the direction
        sta PBCTL
        lda #$FF
        sta PORTB
        ldx #$38
        stx PBCTL
        sta PORTB
.inputs: lda #$3C
        sta PBCTL
        lda #$FF
        sta PORTB
        lda #3
        sta SKCTL
        lda #2
        ldx #$D0-XL*16
        jsr extent
        pha
        tax
        lda #2
        jsr region
        sta KEEP
        jsr picture

        jsr say
        db 0,0,"VITRINE TEST ROM - ATARI",0
        jsr say
        db 0,1,"RAM 0000 TO ",0
        pla
        jsr hex
        jsr then
        db " ",0
        pla
        ora KEEP
        jsr verdict
        lda #XL
        beq .cartridge
        jsr behind
        jsr switched
        jmp .roms_done
.cartridge: jsr say
        db 0,3,"ROMS ",0
        lda $A000
        jsr letter_of
.roms_done:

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
        lda $D004
        jsr hex
        lda $D00C
        jsr hex
        lda $D008
        jsr hex

        jsr say
        db 0,7,"DRIVE ",0
        jsr drive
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
        ldx #0
.click: txa
        lsr a
        lsr a
        lsr a
        sta CONSOL
        jsr wait
        inx
        bne .click
        lda #8
        sta CONSOL
        lda #$80
        sta IRQEN
        jsr then
        db "DONE",0
        jmp keys

counted: lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

wait:   ldy #20
.wait:  dey
        bne .wait
        rts

frame:  lda FRAMES
.wait:  cmp FRAMES
        beq .wait
        rts

; the letter of one of our ROMs, or a dot
letter_of: cmp #'B'
        bcc .none
        cmp #'S'+1
        bcc .ours
.none:  lda #'.'
.ours:  jmp putc

between: jsr frame
        sta POTGO
        jsr frame
        jmp frame
scan:   cpx #10
        bcs .paddles
        lda controls,x
        tay
        lda $D000,y             ; the GTIA's
        cpx #5
        bcc .out
        ldy #0
        cpx #5
        beq .port
        cpx #6
        bne .pokey
        iny
.port:  lda PORTA,y
.out:   rts
.pokey: lda KBCODE
        cpx #7
        beq .out
        lda SKCTL
        and #$0C
        cpx #8
        beq .out
        lda IRQEN
        and #$80
        rts
.paddles: lda $D200-10,x
        rts
controls: db $10,$11,$12,$13,$1F,0,0,0,0,0

; what the drive 1 says to the command for its state: 41 (it has understood), 43 (done), four bytes and their sum
drive:  lda #$28                ; 19200 bits a second by the third and fourth timers
        sta AUDCTL
        sta AUDF1+4
        lda #0
        sta AUDF1+6
        lda #$23
        sta SKCTL
        lda #$34                ; the command's line
        sta PBCTL
        jsr frame
        ldx #0
.send:  lda question,x
        sta SERIAL
        lda #0
        sta IRQEN
        lda #$10
        jsr until
        inx
        cpx #5
        bne .send
        lda #$08
        jsr until
        lda #$3C
        sta PBCTL
        lda #$13
        sta SKCTL
        ldx #0
.receive: lda #0
        sta IRQEN
        lda #$20
        jsr until
        bne .none
        lda SERIAL
        jsr hex
        inx
        cpx #7
        bne .receive
        beq .end
.none:  txa
        bne .end
        jsr then
        db "NONE",0
.end:   lda #0
        sta IRQEN
        sta AUDCTL
        lda #3
        sta SKCTL
        rts
; until the interrupt A comes; A is not 0 if it doesn't
until:  sta IRQEN
        sta KEEP
        ldy #0
        sty COUNT
.wait:  lda IRQEN
        and KEEP
        beq .end
        dey
        bne .wait
        dec COUNT
        bne .wait
        lda KEEP
.end:   rts
question: db $31,$53,0,0,$84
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
        lda #$E0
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
region_end equ extent

; ---- an XL's memory ----
; that behind the ROMs, tried from the RAM
behind: jsr then
        db " C000 ",0
        ldx #0
.move:  lda region,x
        sta MOVED,x
        inx
        cpx #region_end-region
        bne .move
        ldx #0
.move2: lda hidden,x
        sta MOVED+$80,x
        inx
        cpx #hidden_end-hidden
        bne .move2
        lda #0
        sta NMIEN
        jsr MOVED+$80
        ldx #$C0
        stx NMIEN
        cmp #$FF
        bne .fitted
        jsr then
        db "NONE",0
        rts
.fitted: jmp verdict
hidden: lda #$FE                ; the OS away
        sta PORTB
        lda #$C0
        ldx #$D0
        jsr MOVED
        sta KEEP
        lda #$D8
        ldx #0
        jsr MOVED
        ora KEEP
        ldx #$55
        stx $C000
        ldx #$AA
        stx $C001               ; so that a bus with nothing on it doesn't keep the first
        ldx $C000
        cpx #$55
        beq .there
        lda #$FF
.there: ldx #$FF
        stx PORTB
        rts
hidden_end:

; the 64 ways to choose a bank at 4000: each gets its number, the lowest last, and those are counted that kept it
switched: jsr say
        db 0,2,"BANKS OF 16K ",0
        lda #0
        sta NMIEN
        sta KEEP
        lda #$FF
        sta $4000
        ldx #63
.write: jsr bank
        stx $4000
        dex
        bpl .write
        ldy #0
        ldx #0
.read:  jsr bank
        cpx $4000
        bne .other
        iny
        lda #$40
        sty COUNT
        stx COUNT+1
        ldx #$44
        jsr region
        ldy COUNT
        ldx COUNT+1
        ora KEEP
        sta KEEP
.other: inx
        cpx #64
        bne .read
        lda #$FF
        sta PORTB
        ldx $4000
        cpx #$FF
        beq .counted
        ldy #0                  ; the ordinary memory was among them
.counted: tya
        jsr hex
        jsr then
        db " ",0
        lda KEEP
        jsr verdict

        jsr say
        db 0,3,"ROMS ",0
        ldx #2
.rom:   lda ways,x
        sta PORTB
        lda $A000
        cpx #0
        bne .shown
        lda $5000
.shown: ldy #$FF
        sty PORTB
        jsr letter_of
        dex
        bpl .rom
        lda #$C0
        sta NMIEN
        rts
ways:   db $7F,$BF,$FD
; bank X: its bits go to 2, 3, 5, 6, 7 and 1 of the port
bank:   txa
        and #3
        asl a
        asl a
        sta SPOT
        txa
        and #$1C
        asl a
        asl a
        asl a
        ora SPOT
        sta SPOT
        txa
        and #$20
        beq .low
        lda #2
.low:   ora SPOT
        ora #1
        sta PORTB
        rts

        org $FFFA
        dw nmi
        dw start
        dw irq
