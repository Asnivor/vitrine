; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; The program of the CreatiVision's and the Laser 2001's test ROMs, which fits the console's 2K. LINES is the number of
; the 6821's lines to show: the four halves of the pads, and on the Laser the keyboard's eight rows after them.
; The rows of the screen:
;   0      the title
;   2-3    the RAM, and the Laser's expansion or the cartridge's place
;   4      the 9918's 16K
;   5      the loops between two of its interrupts
;   6      its status after a frame with five sprites on a line, of which two touch
;   7      the loops until the sound chip has taken a byte; three tones and the noise
;   9-10   our letters, in the colours of their groups of eight
;   14     the sprites
;   18     the lines
; Before the text the video memory's test pattern is shown in the other three modes.
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
KEEP    equ $F3
STATUS  equ $F4
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0200
PORTA   equ $1000
CONTROLA equ $1001
PORTB   equ $1002
CONTROLB equ $1003
VREAD   equ $2000
VSTATUS equ $2001
VDATA   equ $3000
VCTRL   equ $3001
CELLS   equ $1800
RAM_SKIP equ 0
PER_ROW equ 8
KEYROW  equ 18

start:  sei
        cld
        include "../common/ram6502.asm"
        sta KEEP
        ldx #r_blank            ; dark, so that the memory can be filled at any speed
        jsr mode
        lda #2
        ldx #4
        jsr region
        ora KEEP
        pha
        lda #lo(COPY)
        sta COPYTO
        lda #hi(COPY)
        sta COPYTO+1

video:  lda #$40                ; the 16K: each byte of a page is its number plus five times the page's
        jsr place
        ldy #64
        lda #0
        tax
.fill:  sta VDATA
        clc
        adc #1
        dex
        bne .fill
        adc #5
        dey
        bne .fill
        lda #0
        jsr place
        ldy #64
        lda #0
        sta KEEP
.check: cmp VREAD
        beq .right
        inc KEEP
.right: clc
        adc #1
        dex
        bne .check
        adc #5
        dey
        bne .check
        lda KEEP
        pha

        ldx #r_text
        jsr show
        ldx #r_multi
        jsr show
        ldx #r_bitmap
        jsr show
        ldx #r_blank
        jsr mode

        lda #$40                ; the names, the patterns and the rest cleared
        jsr place
        ldy #64
        lda #0
.clear: sta VDATA
        dex
        bne .clear
        dey
        bne .clear
        lda #$41
        jsr place
.font:  lda letters,x
        sta VDATA
        inx
        bne .font
.font2: lda letters+256,x
        sta VDATA
        inx
        bne .font2
        lda #$58
        jsr place
        ldy #3
        lda #' '
.space: sta VDATA
        dex
        bne .space
        dey
        bne .space
        lda #$5B                ; the sprites
        jsr place
.sprite: lda sprites,x
        sta VDATA
        inx
        cpx #21
        bne .sprite
        lda #$78
        jsr place
        ldx #8
        lda #$FF
.shape: sta VDATA
        dex
        bne .shape
        lda #$60
        jsr place
.colour: lda #$F4
        cpx #8
        bcc .white
        txa
        asl a
        asl a
        asl a
        asl a
        ora #1
        cpx #12
        bne .white
        lda #$1E
.white: sta VDATA
        inx
        cpx #32
        bne .colour
        ldx #r_graphics
        jsr mode

        jsr say
        db 0,0,"VITRINE TEST ROM - 6502 AND 9918",0
        jsr say
        db 0,4,"VIDEO 16K ",0
        pla
        jsr verdict
        jsr say
        db 0,2,"RAM 0000 TO 04 ",0
        pla
        jsr verdict
        jsr say
        db 0,3,"RAM 4000 ",0
        lda #$40
        ldx #$C0
        jsr memory

        jsr say
        db 0,5,"LOOPS A FRAME ",0
        jsr frame
        ldx #0
        stx COUNT+1
        ldy IRQS
.loop:  inx
        bne .low
        inc COUNT+1
.low:   cpy IRQS
        beq .loop
        stx COUNT
        sei
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex
        jsr say
        db 0,6,"SPRITES' STATUS ",0
        jsr frame
        jsr frame
        sei
        lda STATUS
        jsr hex

        jsr say
        db 0,7,"SOUND TAKES ",0
        lda #$22
        sta CONTROLB
        lda #$FF
        sta PORTB
        lda #$26                ; CB2 falls with each byte, until CB1 says that it is taken
        sta CONTROLB
        lda #$9F
        jsr sound
        tya
        jsr hex
        ldx #0
.note:  lda tones,x
        beq .quiet
        jsr sound
        inx
        txa
        and #3
        bne .note
        jsr frame
        jsr frame
        jsr frame
        jsr frame
        jmp .note
.quiet: sei
        ldx #64                 ; the characters 32 to 95, on two rows
        ldy #9
        sty ROW
        ldy #0
        sty COLUMN
        sty COPYTO+1
.letters: txa
        clc
        adc #31
        jsr putc
        lda COLUMN
        and #31
        sta COLUMN
        bne .same
        inc ROW
.same:  dex
        bne .letters
        lda #hi(COPY)+1
        sta COPYTO+1
        jsr say
        db 0,16,"DONE",0
        jmp keys

; a byte to the sound chip; Y loops until it is taken
sound:  sta PORTB
        ldy #0
.wait:  iny
        beq .never
        bit CONTROLB
        bpl .wait
.never: bit PORTB
        rts

; until the next interrupt but one
frame:  cli
        ldy IRQS
        iny
        iny
.wait:  cpy IRQS
        bne .wait
        rts

; line X: with A driven low and B read, or the other way round
scan:   lda #$22
        sta CONTROLA
        sta CONTROLB
        ldy #0
        cpx #4
        bcs .rows
        sty PORTB
        dey
        sty PORTA
        jsr .data
        lda masks,x
        sta PORTA
        lda PORTB
        rts
.rows:  sty PORTA
        dey
        sty PORTB
        jsr .data
        lda masks-4,x
        sta PORTB
        lda PORTA
        rts
.data:  lda #$26
        sta CONTROLA
        sta CONTROLB
between: rts

; the mode whose registers are at X in the table; and the same shown for eight frames
mode:   ldy #0
.next:  lda registers,x
        sta VCTRL
        tya
        ora #$80
        sta VCTRL
        inx
        iny
        cpy #8
        bne .next
        rts
show:   jsr mode
        ldy #0
        ldx #160
        lda VSTATUS
.wait:  dey
        bne .wait
        dex
        bne .wait
        rts

; the video memory's page A, + $40 to write; X is 0 after it
place:  ldx #0
        stx VCTRL
        sta VCTRL
        rts

glyph:  tay
        lda ROW
        asl a
        asl a
        asl a
        asl a
        asl a
        ora COLUMN
        sta VCTRL
        lda ROW
        lsr a
        lsr a
        lsr a
        ora #hi(CELLS)+$40
        sta VCTRL
        nop
        nop
        sty VDATA
        rts

irq:    pha
        lda VSTATUS
        sta STATUS
        inc IRQS
        pla
nmi:    rti

registers:
r_blank equ $-registers
        db $00,$80,$06,$80,$00,$36,$07,$F4
r_graphics equ $-registers
        db $00,$E0,$06,$80,$00,$36,$07,$F4
r_text equ $-registers
        db $00,$D0,$06,$80,$00,$36,$07,$6E
r_multi equ $-registers
        db $00,$C8,$06,$80,$00,$36,$07,$F1
r_bitmap equ $-registers
        db $02,$C0,$06,$FF,$03,$36,$07,$F1
sprites: db 112,8,0,9, 112,14,0,3, 112,40,0,7, 112,60,0,11, 112,80,0,13, 208
masks:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F
tones:  db $80,$10,$92,$9F, $AA,$0B,$B2,$BF, $C5,$08,$D2,$DF, $E4,$F2,$E7,$FF, 0
letters: font 8

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
