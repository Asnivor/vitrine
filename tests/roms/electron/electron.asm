; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Acorn Electron: 4K, which are there four times in the OS's 16K, and in the place of
; every other ROM too. The ports hide $FC00 to $FEFF. The rows of the screen:
;   0      the title
;   2      the 32K of RAM; with the Master RAM Board, which only programs outside $C000-$DFFF see, that one's
;   3      the RAM from $3000 on as the OS's drawing code sees it, which runs at $C000
;   4      the sixteen places for ROMs: R is this one, W is RAM, K is the keyboard and a stop is nothing
;   5      the loops between two interrupts by the clock, in the modes 0 and 6: the ULA holds the processor in the first
;   6      the loops from the clock's interrupt to the end of the display
;   7      three tones by the ULA, and three more by a Sound Expansion's SN76489
;   8      the disk controllers of a Plus 3 and of a Cumana interface: a register written and read
;   10-13  our letters, one row of them reversed
;   29-30  the keyboard's fourteen columns, the First Byte's stick, the Plus 1's port, and its four analogue inputs
; Before the text come all the modes, and then every colour.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
KEEP    equ $F3
SPOT    equ $F4
MASK    equ $F6
DISKS   equ $F7
IDLE    equ $A0
SEEN    equ $C0
COPY    equ $0200
SCREEN  equ $5800
ULA     equ $FE00
KEYS    equ $8000
DRAWING equ $3000               ; so much lower is the copy of a routine that may draw
RAM_SKIP equ 0
LINES   equ 20
PER_ROW equ 13
KEYROW  equ 29

        org $F000
start:  sei
        cld
        lda #0
        sta ULA                 ; no interrupts
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        lda #2
        ldx #$80
        jsr region
        sta KEEP
        pla
        ora KEEP
        pha
        lda #$30
        ldx #$80
        jsr region-DRAWING
        pha
        jsr modes-DRAWING
        jsr clear-DRAWING
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO

        jsr say
        db 0,0,"VITRINE TEST ROM - ELECTRON",0
        jsr say
        db 0,3,"DRAWN RAM 3000 TO 80 ",0
        pla
        jsr verdict
        jsr say
        db 0,2,"RAM 0000 TO 80 ",0
        pla
        jsr verdict

        jsr say
        db 0,4,"ROMS ",0
        ldx #0
.rom:   jsr select
        cpx #8
        beq .keyboard
        cpx #9
        beq .keyboard
        ldy #63
.same:  lda $8000,y
        cmp start,y
        bne .other
        dey
        bpl .same
        lda #'R'
        bne .put
.other: lda #$5A
        sta $8000
        sta $8001
        eor #$FF
        sta $8001
        lda $8000
        cmp #$5A
        bne .nothing
        lda #'W'
        bne .put
.nothing: lda #'.'
        bne .put
.keyboard: lda #'K'
.put:   jsr putc
        inx
        cpx #16
        bne .rom

        jsr say
        db 0,5,"CLOCK: MODE 0 ",0
        lda #$02
        jsr clock
        jsr then
        db " MODE 6 ",0
        lda #$32
        jsr clock
        lda #$22
        sta ULA+7

        jsr say
        db 0,6,"DISPLAY END ",0
        ldx #$04
        jsr between_irqs
        jsr count

        jsr say
        db 0,7,"SOUND: THREE TONES",0
        ldx #140
        jsr tone
        ldx #70
        jsr tone
        ldx #35
        jsr tone
        lda #$20                ; the cassette's receiver: no sound
        sta ULA+7
        ldx #0
.music: lda sn_table,x
        beq .noise
        jsr sn
        inx
        bne .music
.noise: ldy #20
        jsr frames
        ldx #3
.quiet: lda sn_quiet,x
        jsr sn
        dex
        bpl .quiet
        lda #$22
        sta ULA+7

        jsr say
        db 0,8,"DISKS: 1770 ",0
        ldx #$C5
        jsr controller
        jsr then
        db ", 1793 ",0
        ldx #$91
        jsr controller
        jsr say
        db 0,28,"DONE",0
        jsr letters-DRAWING
        jmp keys

between: rts
scan:   cpx #14
        bcs .ports
        lda #8                  ; the keyboard instead of a ROM
        sta ULA+5
        lda column_low,x
        sta PTR
        lda column_high,x
        sta PTR+1
        ldy #0
        lda (PTR),y
        and #$0F
        rts
.ports: bne .fire
        lda $FCC0
        rts
.fire:  cpx #15
        bne .analogue
        lda $FC72
        and #$BF                ; but for the converter's own bit
        rts
.analogue: txa
        sec
        sbc #12                 ; the inputs one by one
        sta $FC70
        ldy #40
.wait:  dey
        bne .wait
        lda $FC70
        rts

; ROM X at $8000: the ULA lets go of its own four only for one of the last eight
select: lda #12
        sta ULA+5
        stx ULA+5
        rts

; the loops between two interrupts by the clock, with the ULA's register 7 at A
clock:  sta ULA+7
        ldx #$08
        jsr between_irqs
        jmp count
; the loops from the clock to the interrupt X
between_irqs:
        lda #$08
        sta ULA
        jsr .next
        stx ULA
        jsr .next
        sei
        lda #0
        sta ULA
        rts
.next:  lda #0
        sta COUNT
        sta COUNT+1
        lda #$30                ; both interrupts away
        sta ULA+5
        lda #0
        sta IRQS
        cli
.loop:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda IRQS
        beq .loop
.over:  rts
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  lda #$20
        sta ULA+5
.wait:  lda ULA
        and #$08
        beq .wait
        rts
frames: jsr frame
        dey
        bne frames
        rts

tone:   stx ULA+6
        lda #$22
        sta ULA+7
        ldy #6
        jmp frames
; A to the Sound Expansion of either kind
sn:     sta $FC84
        sta $FC98
        lda #1
        sta $FC85
        sta $FC99
        lsr a
        sta $FC85
        sta $FC99
        rts

; the track register at $FC00+X
controller:
        lda #$5A
        sta $FC00,x
        ldy #20
.wait:  dey
        bne .wait
        eor $FC00,x
        beq .good
        jsr then
        db "NONE",0
        rts
.good:  jsr then
        db "GOOD",0
        rts

glyph:  jmp drawn-DRAWING
; the character A at ROW and COLUMN, 320 bytes a row
drawn:  sec
        sbc #32
        ldy #0
        sty PTR+1
        asl a
        asl a
        rol PTR+1
        asl a
        rol PTR+1
        clc
        adc #lo(font)
        sta PTR
        lda PTR+1
        adc #hi(font)
        sta PTR+1
        lda ROW                 ; the row's place is it x $140
        lsr a
        sta SPOT+1
        lda #0
        ror a
        lsr SPOT+1
        ror a
        sta SPOT
        lda ROW
        adc SPOT+1
        adc #hi(SCREEN)
        sta SPOT+1
        lda COLUMN
        asl a
        asl a
        asl a
        bcc .low
        inc SPOT+1
        clc
.low:   adc SPOT
        sta SPOT
        bcc .same
        inc SPOT+1
.same:  ldy #7
.line:  lda (PTR),y
        sta (SPOT),y
        dey
        bpl .line
        rts

clear:  lda #0
        sta PTR
        tay
        lda #hi(SCREEN)
        sta PTR+1
.next:  lda #0
        sta (PTR),y
        iny
        bne .next
        inc PTR+1
        bpl .next
        lda #$AB                ; blue paper and white ink
        sta ULA+8
        lda #$FB
        sta ULA+9
        lda #lo(SCREEN>>1)&$E0
        sta ULA+2
        lda #SCREEN>>9
        sta ULA+3
        lda #$22
        sta ULA+7
        rts

; the RAM from $3000 full of its own address, in each mode for four frames, and then each colour for the paper
modes:  lda #0
        sta PTR
        tay
        lda #$30
        sta PTR+1
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        bpl .fill
        sty ULA+2
        ldx #7
.palette: lda palette,x
        sta ULA+8,x
        dex
        bpl .palette
        ldx #0
.mode:  lda starts,x
        sta ULA+3
        txa
        asl a
        asl a
        asl a
        ora #2
        sta ULA+7
        ldy #4
        jsr frames
        inx
        cpx #8
        bne .mode
        ldx #7
.colour: txa
        lsr a
        ror a                   ; bit 0: the register's bits 7 to 4
        sta MASK
        txa
        asl a
        asl a
        asl a
        ora MASK
        eor #$FF
        sta ULA+8
        sta ULA+9
        sta ULA+10
        ldy #2
        jsr frames
        dex
        bpl .colour
        rts

; four rows of letters, the second one reversed
letters:
        ldx #0
.next:  lda font,x
        sta SCREEN+10*320+32,x
        sta SCREEN+12*320+32,x
        eor #$FF
        sta SCREEN+11*320+32,x
        lda font+$100,x
        sta SCREEN+13*320+32,x
        inx
        bne .next
        rts

irq:    pha
        lda #$30
        sta ULA+5
        inc IRQS
        pla
nothing: rti

palette: db $B8,$0F,$65,$C3,$5A,$99,$3C,$E1
starts: db $18,$18,$18,$20,$2C,$2C,$30,$2C
column_low: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F,$FF,$FF,$FF,$FF,$FF,$FF
column_high: db $BF,$BF,$BF,$BF,$BF,$BF,$BF,$BF,$BE,$BD,$BB,$B7,$AF,$9F
; a chord by the SN76489, with the noise, and the four levels of silence
sn_table: db $8E,$0F,$90,$AF,$0B,$B2,$CD,$09,$D4,$E5,$F6,0
sn_quiet: db $9F,$BF,$DF,$FF

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
        include "../common/font.asm"

        org $FFFA
        dw nothing
        dw start
        dw irq
