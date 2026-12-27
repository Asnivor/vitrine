; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the VIC-20: 8K for the KERNAL, whose first half is the character ROM as well. The same 8K
; stand in for BASIC and the Super Expander's chip. The rows of the screen:
;   0      the title, and whether the VIC is a PAL or an NTSC one, by its lines
;   1-7    the RAM: the first 1K, the 4K at $1000 and each part that an expansion may have
;   8      the ROMs at $C000 and $A000
;   9-10   the two 6522s: a latch read back, and the loops until a timer interrupts, 20000 cycles later: the first
;          one's by NMI, the second's by IRQ
;   11     the loops in a frame
;   12     that the three voices and the noise have sounded
;   13     what a 1541 with our test ROM says
;   14-17  every character
;   19-20  the keyboard's eight columns, the joystick and the light pen, the paddles, and how often RESTORE was pressed
; Before the text come the VIC's other modes: high characters, reversed, in several colours, and from the RAM.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
NMIS    equ $F2
IRQS    equ $F3
RESTORES equ $F4
PAL     equ $F5
SHIFT   equ $F6
TRIES   equ $F7
SPOT    equ $F9
KEEP    equ $FB
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0200
SCREEN  equ $1E00
COLOURS equ $9600
VIC     equ $9000
VIA1    equ $9110
VIA2    equ $9120
RAM_SKIP equ 0
WIDTH   equ 22
LINES   equ 12
PER_ROW equ 7
KEYROW  equ 19

        org $E000
characters:                     ; 32 small blocks and stripes, our letters, 32 more; and all of them reversed
        db 0,0,0,0,0,0,0,0, $F0,$F0,$F0,$F0,0,0,0,0, $0F,$0F,$0F,$0F,0,0,0,0, $FF,$FF,$FF,$FF,0,0,0,0
        db 0,0,0,0,$F0,$F0,$F0,$F0, $F0,$F0,$F0,$F0,$F0,$F0,$F0,$F0, $0F,$0F,$0F,$0F,$F0,$F0,$F0,$F0
        db $FF,$FF,$FF,$FF,$F0,$F0,$F0,$F0, $55,$AA,$55,$AA,$55,$AA,$55,$AA, $1B,$1B,$1B,$1B,$1B,$1B,$1B,$1B
        db $80,$80,$80,$80,$80,$80,$80,$80, $FF,0,0,0,0,0,0,0, $FF,0,$FF,0,$FF,0,$FF,0, $CC,$CC,$33,$33,$CC,$CC,$33,$33
        ds 18*8,$18
        font 8
        ds 32*8,$E4
        ds 32*8,$55
        font 8,inverse
        ds 32*8,$1B
        ds $800,$3C

        org $F000
start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        lda #2
        ldx #4
        jsr region
        sta KEEP
        pla
        ora KEEP
        pha
        lda #$10
        ldx #$20
        jsr region
        pha
        ldx #15
.chip:  lda vic_table,x
        sta VIC,x
        dex
        bpl .chip
        ldy #0                  ; a PAL picture has more than 280 lines
        sty PAL
        ldx #40
.lines: lda VIC+4
        cmp #140
        bcc .few
        inc PAL
        bne .known
.few:   iny
        bne .lines
        dex
        bne .lines
.known: lda PAL
        bne .pal
        lda #$05
        sta VIC
        lda #$19
        sta VIC+1
.pal:   jsr modes
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO
        lda #$7F                ; no interrupts yet, and the serial bus let go
        sta VIA1+14
        sta VIA2+14
        lda #$80
        sta VIA1+3
        lda #0
        sta VIA1+15
        sta VIA2+3
        lda #$FF
        sta VIA2+2
        lda #$CC
        sta VIA2+12
        sta VIA1+12
        ldx #0
        stx RESTORES

        jsr say
        db 0,0,"VITRINE VIC-20 ",0
        ldx #lo(t_pal)
        ldy #hi(t_pal)
        lda PAL
        bne .named
        ldx #lo(t_ntsc)
        ldy #hi(t_ntsc)
.named: jsr print
        jsr say
        db 0,2,"1000 TO 20 ",0
        pla
        jsr verdict
        jsr say
        db 0,1,"0000 TO 04 ",0
        pla
        jsr verdict
        ldx #0
.block: stx KEEP
        lda blocks,x
        beq .rom
        lda #0
        sta COLUMN
        txa
        lsr a
        clc
        adc #3
        sta ROW
        lda blocks,x
        jsr hex
        jsr then
        db "00 ",0
        ldx KEEP
        lda blocks+1,x
        tay
        lda blocks,x
        pha
        tya
        tax
        pla
        jsr memory
        ldx KEEP
        inx
        inx
        bne .block

.rom:   jsr say
        db 0,8,"C000 ",0
        lda #$C1
        jsr mark
        jsr say
        db 11,8,"A000 ",0
        lda #$A1
        jsr mark

        jsr say
        db 0,9,"VIA1 ",0
        lda #$5A
        sta VIA1+6
        lda VIA1+6
        eor #$5A
        jsr verdict
        jsr then
        db " NMI ",0
        lda #$C0
        sta VIA1+14
        lda #lo(20000-2)
        sta VIA1+4
        lda #hi(20000-2)
        sta VIA1+5
        lda #0
        sta COUNT
        sta COUNT+1
        sta NMIS
.nmi:   inc COUNT
        bne .nmi_low
        inc COUNT+1
        beq .nmi_over
.nmi_low: lda NMIS
        beq .nmi
.nmi_over: lda #$7F
        sta VIA1+14
        jsr count
        jsr say
        db 0,10,"VIA2 ",0
        lda #$5A
        sta VIA2+6
        lda VIA2+6
        eor #$5A
        jsr verdict
        jsr then
        db " IRQ ",0
        lda #$C0
        sta VIA2+14
        lda #lo(20000-2)
        sta VIA2+4
        lda #hi(20000-2)
        sta VIA2+5
        lda #0
        sta COUNT
        sta COUNT+1
        sta IRQS
        cli
.irq:   inc COUNT
        bne .irq_low
        inc COUNT+1
        beq .irq_over
.irq_low: lda IRQS
        beq .irq
.irq_over: sei
        lda #$7F
        sta VIA2+14
        jsr count

        jsr say
        db 0,11,"FRAME ",0
        lda #0
        sta COUNT
        sta COUNT+1
        jsr frame
.bottom: inc COUNT
        bne .bottom_low
        inc COUNT+1
.bottom_low: lda VIC+4
        beq .bottom
.top:   inc COUNT
        bne .top_low
        inc COUNT+1
.top_low: lda VIC+4
        bne .top
        jsr count
        jsr then
        db " LOOPS",0

        jsr say
        db 0,12,"SOUND: FOUR VOICES",0
        ldx #3
.voice: lda voices,x
        sta VIC+10,x
        ldy #6
        jsr frames
        lda #0
        sta VIC+10,x
        dex
        bpl .voice
        lda #$1F                ; quieter, with all of them
        sta VIC+14
        ldx #3
.all:   lda voices,x
        sta VIC+10,x
        dex
        bpl .all
        ldy #6
        jsr frames
        lda #$14
        sta VIC+14
        ldy #6
        jsr frames
        ldx #3
        lda #0
.quiet: sta VIC+10,x
        dex
        bpl .quiet

        jsr say
        db 0,13,"1541 ",0
        jsr drive

        ldx #0                  ; every character, but for the last 80
.show:  txa
        sta SCREEN+14*WIDTH,x
        and #7
        sta COLOURS+14*WIDTH,x
        inx
        cpx #4*WIDTH
        bne .show
        jsr say
        db 14,18,"DONE",0
        lda #$7F
        sta VIA1+13
        lda #$82                ; RESTORE's NMI
        sta VIA1+14
        jmp keys

between: rts
; the keyboard's lines come first
scan:   cpx #8
        bcs .others
        lda masks,x
        sta VIA2
        lda VIA2+1
        rts
.others: bne .paddles
        lda #$7F                ; the stick's right is the keyboard's last column
        sta VIA2+2
        lda VIA2
        and #$80
        sta KEEP
        lda #$FF
        sta VIA2+2
        lda VIA1+15
        lsr a
        lsr a
        and #$1F
        ora KEEP
        rts
.paddles: cpx #11
        beq .restore
        lda VIC+8-9,x
        rts
.restore: lda RESTORES
        rts

lines:  lda VIA1+15             ; CLK is bit 0 and DATA bit 1
        eor #3
        and #3
        stx KEEP
        tax
        lda swapped,x
        ldx KEEP
        rts
swapped: db 0,2,1,3

; the ROM at page A, if it is this one
mark:   sta PTR+1
        ldy #0
        sty PTR
.look:  lda (PTR),y
        cmp characters+$100,y
        bne .none
        iny
        bne .look
        jsr then
        db "ROM",0
        rts
.none:  jsr then
        db "NONE",0
        rts

count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  lda VIC+4
        beq frame
.not:   lda VIC+4
        bne .not
        rts
frames: jsr frame
        dey
        bne frames
        rts

clear:  ldx #0
.next:  lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        lda #6
        sta COLOURS,x
        sta COLOURS+$100,x
        inx
        bne .next
        rts

; every character in every colour, for four frames in each mode
modes:  ldx #0
.fill:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        lsr a
        lsr a
        sta COLOURS,x
        sta COLOURS+$100,x
        lda characters+$100,x   ; characters in the RAM too, at $1400
        eor #$81
        sta $1400,x
        sta $1500,x
        sta $1600,x
        sta $1700,x
        inx
        bne .fill
.mode:  ldy mode_table,x
        beq .end
        lda mode_table+1,x
        sta VIC,y
        ldy #4
        jsr frames
        inx
        inx
        bne .mode
.end:   rts
; pairs of a register and its value
mode_table: db 14,$7F,15,$13,15,$F6,3,$AF,5,$FD,3,$AE,2,$94,5,$F0,2,$96,14,$0F,15,$1B,0

glyph:  ldx ROW
        ldy row_low,x
        sty SPOT
        ldy row_high,x
        sty SPOT+1
        ldy COLUMN
        sta (SPOT),y
        rts

row_low: db 0,22,44,66,88,110,132,154,176,198,220,242,lo(264),lo(286),lo(308),lo(330),lo(352),lo(374),lo(396),lo(418),lo(440),lo(462),lo(484)
row_high: ds 12,hi(SCREEN)
        ds 11,hi(SCREEN)+1

nmi:    pha
        lda VIA1+13
        and #$40
        beq .key
        inc NMIS
        lda VIA1+4
.key:   lda VIA1+13
        and #2
        beq .out
        sta VIA1+13
        inc RESTORES
.out:   pla
        rti
irq:    pha
        lda VIA2+4
        inc IRQS
        pla
        rti

vic_table: db $0C,$26,$80+WIDTH,23*2,0,$F0,0,0,0,0,0,0,0,0,$0F,$1B
blocks: db $04,$10,$20,$40,$40,$60,$60,$80,$A0,$C0,0
voices: db $C8,$D2,$DC,$F0
masks:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F
t_pal:  db "PAL",0
t_ntsc: db "NTSC",0

        include "../common/say6502.asm"
        include "../common/drive6502.asm"
        include "../common/keys6502.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
