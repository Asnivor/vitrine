; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the C16, the C116, the Plus/4 and the C232: 12K from $D000 for the KERNAL, the characters
; first. test.json puts its pieces in the places of BASIC and the 3-plus-1 too, and gives the NTSC machines the page
; at the end of the file instead of the one at $FB00. The rows of the screen:
;   0      the title, and PAL or NTSC, which only the ROM knows
;   1-3    the RAM: to $2000, to $8000 and under the ROMs; a C16 has the same 16K over and over
;   4      the ROMs at $8000: BASIC, and the 3-plus-1 with its other half at $C000
;   5      the TED's three timers: the loops until each interrupts, 20000 single cycles later
;   6      the loops in a frame, and those with the processor slowed down all the time
;   7      that the two voices and the noise have sounded
;   8      what the disk drive says, by the serial bus or by a 1551's cable
;   9      the Plus/4's 6551
;   10-13  the hundred and twenty-eight colours
;   15-18  every character
;   20     the keyboard's eight lines and the two joysticks
; Before the text come the TED's other modes.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
SHIFT   equ $F3
TRIES   equ $F4
SPOT    equ $F6
KEEP    equ $F8
CABLE   equ $F9
TIMER   equ $FA
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0400
MOVED   equ $0700               ; what must run in the RAM
COLOURS equ $0800
SCREEN  equ $0C00
TED     equ $FF00
TPI     equ $FEF0
RAM_SKIP equ 2
WIDTH   equ 40
LINES   equ 10
PER_ROW equ 13
KEYROW  equ 20

        org $D000
characters:                     ; the TED makes the reversed ones itself
        ds 32*8,$F0
        font 8
        ds 32*8,$55

        org $E000
start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        lda #2
        ldx #$20
        jsr region
        sta KEEP
        pla
        ora KEEP
        pha
        ldx #0
.move:  lda moved,x
        sta MOVED,x
        inx
        cpx #moved_end-moved
        bne .move
        ldx #0
.region: lda region,x
        sta MOVED+moved_end-moved,x
        inx
        cpx #extent-region
        bne .region

        ldx #$19
.chip:  lda ted_table,x
        sta TED,x
        dex
        bpl .chip
        lda ntsc
        sta TED+7
        jsr modes
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO
        lda #$0F                ; the processor's port: the serial bus let go, the motor off
        sta $00
        lda #$08
        sta $01

        jsr say
        db 0,0,"VITRINE TEST ROM - TED MACHINES, ",0
        ldx #lo(t_pal)
        ldy #hi(t_pal)
        lda ntsc
        and #$40
        beq .named
        ldx #lo(t_ntsc)
        ldy #hi(t_ntsc)
.named: jsr print
        jsr say
        db 0,1,"RAM 0000 TO 20 ",0
        pla
        jsr verdict

        lda #1                  ; how much is there: a write goes to all the places that are the same
        sta $3F00
        lda #2
        sta $7F00
        lda #3
        sta $BF00
        jsr say
        db 0,2,"RAM 2000 ",0
        lda $7F00
        cmp #2
        beq .more
        lda #$20
        ldx #$40
        jsr memory
        jsr say
        db 0,3,"RAM 8000 THE SAME 16K",0
        jmp .roms
.more:  lda $3F00
        pha
        lda #$20
        ldx #$80
        jsr memory
        jsr say
        db 0,3,"RAM 8000 ",0
        pla
        cmp #1
        beq .most
        jsr then
        db "THE SAME 32K",0
        jmp .roms
.most:  jsr then
        db "TO FD ",0
        lda #$80
        ldx #$FD
        jsr MOVED
        jsr verdict

.roms:  jsr say
        db 0,4,"BASIC ",0
        lda #hi(characters)
        jsr mark
        jsr verdict
        jsr then
        db "  3-PLUS-1 ",0
        jsr FUNCTION
        lda #hi(start)
        jsr mark
        pha
        sta $FDD0
        pla
        beq .plus
        jsr then
        db "NONE",0
        jmp .timers
.plus:  jsr then
        db "GOOD C000 ",0
        jsr upper
        jsr verdict

.timers: jsr say
        db 0,5,"TIMERS: LOOPS",0
        lda #0
        sta TIMER
.timer: jsr then
        db " ",0
        ldx TIMER
        ldy timers,x
        lda #0
        sta IRQS
        sta COUNT
        sta COUNT+1
        lda masks,x
        sta TED+10
        lda #$FF
        sta TED+9
        lda #lo(20000)
        sta TED,y
        lda #hi(20000)
        sta TED+1,y
        lda #$FF
        sta TED+9
        cli
.loop:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda IRQS
        beq .loop
.over:  sei
        jsr count
        inc TIMER
        ldx TIMER
        cpx #3
        bne .timer
        lda #0
        sta TED+10

        jsr say
        db 0,6,"FRAME: LOOPS ",0
        jsr frame_loops
        jsr then
        db ", SLOW ",0
        lda TED+19
        ora #2
        sta TED+19
        jsr frame_loops
        lda TED+19
        and #$FD
        sta TED+19

        jsr say
        db 0,7,"SOUND: TWO VOICES AND THE NOISE",0
        lda #lo(1024-254)
        sta TED+14
        lda #lo(1024-127)
        sta TED+15
        lda #3
        sta TED+16
        lda TED+18
        ora #3
        sta TED+18
        ldx #0
.voice: lda voices,x
        beq .silent
        sta TED+17
        ldy #8
        jsr frames
        inx
        bne .voice
.silent: sta TED+17

        jsr say
        db 0,8,"DRIVE: ",0
        lda #0
        sta CABLE
        lda #$5A                ; a 1551's cable has a register to write and read
        sta TPI+3
        lda TPI+3
        eor #$5A
        bne .serial
        sta TPI+3
        inc CABLE
        jsr then
        db "1551 ",0
.serial: jsr drive

        jsr say
        db 0,9,"6551: ",0
        lda #$0B
        sta $FD02
        lda #$1E
        sta $FD03
        lda $FD03
        eor #$1E
        bne .none
        lda $FD02
        eor #$0B
        jsr verdict
        jmp .show
.none:  jsr then
        db "NONE",0

.show:  ldx #0
.colour: txa
        and #$7F
        sta COLOURS+10*WIDTH,x
        lda #$A0
        sta SCREEN+10*WIDTH,x
        inx
        cpx #4*WIDTH
        bne .colour
        ldx #0
.character: txa
        sta SCREEN+15*WIDTH,x
        inx
        cpx #4*WIDTH
        bne .character
        lda #$C1                ; a flashing letter
        sta COLOURS+18*WIDTH+39
        jsr say
        db 0,19,"DONE",0
        jmp keys

between: rts
scan:   lda key_masks,x
        sta $FD30
        lda stick_masks,x
        sta TED+8
        lda TED+8
        rts

lines:  lda CABLE
        bne .cable
        lda $01                 ; bit 6 is CLK and bit 7 DATA
        and #$C0
        eor #$C0
        asl a
        rol a
        bcc .clock
        ora #2
.clock: rts
.cable: lda TPI+1
        and #3
        eor #3
        rts

count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  lda TED+29              ; the line's low byte, and bit 0 of the register before it
        cmp #8
        bne frame
        lda TED+28
        and #1
        bne frame
.not:   lda TED+29
        cmp #8
        beq .not
        rts
frames: jsr frame
        dey
        bne frames
        rts
frame_loops:
        lda #0
        sta COUNT
        sta COUNT+1
        jsr frame
.loop:  inc COUNT
        bne .low
        inc COUNT+1
.low:   lda TED+29
        cmp #8
        bne .loop
        lda TED+28
        and #1
        bne .loop
        jmp count

clear:  ldx #0
.next:  lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        lda #0
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .next
        rts

; every character and colour, and a picture at $2000, for four frames in each mode
modes:  ldx #0
.fill:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        eor #$5A
        sta COLOURS,x
        sta COLOURS+$100,x
        sta COLOURS+$200,x
        sta COLOURS+$300,x
        inx
        bne .fill
        lda #0
        sta PTR
        lda #$20
        sta PTR+1
        ldy #0
.dots:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .dots
        inc PTR+1
        lda PTR+1
        cmp #$40
        bne .dots
        ldx #0
.mode:  lda mode_table,x
        beq .end
        sta TED+6
        lda ntsc
        ora mode_table+1,x
        sta TED+7
        lda mode_table+2,x
        sta TED+18
        ldy #4
        jsr frames
        inx
        inx
        inx
        bne .mode
.end:   lda #$1B
        sta TED+6
        lda ntsc
        sta TED+7
        lda #$C4
        sta TED+18
        rts
; the registers 6, 7 (without NTSC) and $12: letters, 24 rows of 38, two hundred and fifty-six characters, four papers,
; several colours; dots, and those in several colours
mode_table: db $1B,$08,$C4, $13,$03,$C4, $1B,$88,$C4, $5B,$08,$C4, $1B,$18,$C4, $3B,$08,$C8, $3B,$18,$C8, 0

; The page at A against the ROM's at $8000: A is 0 if they are the same
mark:   sta PTR+1
        lda #0
        sta PTR
        tay
.look:  lda (PTR),y
        cmp $8000,y
        bne .out
        iny
        bne .look
        tya
.out:   rts

glyph:  pha
        lda ROW
        sta SPOT
        lda #0
        sta SPOT+1
        lda SPOT                ; the row x 40
        asl a
        asl a
        adc ROW
        asl a
        asl a
        rol SPOT+1
        asl a
        rol SPOT+1
        sta SPOT
        lda SPOT+1
        adc #hi(SCREEN)
        sta SPOT+1
        ldy COLUMN
        pla
        sta (SPOT),y
        rts

irq:    pha
        lda TED+9
        sta TED+9
        inc IRQS
        pla
nothing: rti

; `region`, whose copy comes after this, with the RAM instead of the ROM
moved:  sta $FF3F
        jsr MOVED+moved_end-moved
        sta $FF3E
        rts
moved_end:

ted_table: db 0,0,0,0,0,0,$1B,$08,0,$FF,0,0,0,0,0,0,0,0,$C4,hi(characters),hi(COLOURS),$71,$5B,$65,$77,$6E
timers: db 0,2,4
masks:  db $08,$10,$40
voices: db $18,$28,$48,$34,0
key_masks: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F,$FF,$FF
stick_masks: db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FA,$FD
t_pal:  db "PAL",0
t_ntsc: db "NTSC",0

        include "../common/say6502.asm"
        include "../common/drive6502.asm"
        include "../common/keys6502.asm"

        org $FB00               ; bit 6 for the TED's register 7
ntsc:   db $08
        ds $FF,0

        org $FC00               ; this page is there whichever ROM is at $C000
FUNCTION: sta $FDD1
        rts
upper:  sta $FDD5
        ldy #0
.look:  lda $C000,y
        cmp $8000,y
        bne .out
        iny
        bne .look
        tya
.out:   sta $FDD0
        cmp #0
        rts

        org $FFFA
        dw nothing
        dw start
        dw irq
        db $48                  ; and that page for an NTSC machine
        ds $FF,0
