; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the C128: the upper 8K of the KERNAL's chip. Below it in the chip are the characters, which
; stand for the BASIC too, and the Z80's part (z80.asm). The text is on both screens. Its rows:
;   0      the title
;   1      both banks of RAM from 0002 to FEFF, and that the MMU puts the page 0 elsewhere
;   2      the Z80: the 8K it has tried, and its loops in a frame
;   3      the ROMs: BASIC's two halves and the characters; the two banks of the colours
;   4      the VIC's lines, the loops in a frame, and those at 2 MHz
;   5      the 6526s: the loops until a timer interrupts, 20000 cycles later: the first one's by IRQ, the second's by NMI
;   6      the loops between two interrupts by the VIC, 100 lines apart
;   7      the SID
;   8      the 8563 or 8568: its version, its RAM, the good of its first 16K, and that it copies by itself
;   9      what the disk drive with our test ROM says
;   10     that two sprites that touch each other and the letters say so
;   11-16  every character in every colour
;   17-20  the eight sprites
;   23-24  the keyboard's eleven columns, the sticks 2 and 1, CAPS LOCK (40) with the 40/80 key (80), and how often
;          RESTORE was pressed
; Before the text come both chips' other modes.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
SHIFT   equ $F3
TRIES   equ $F4
SPOT    equ $F6
KEEP    equ $F8
RESTORES equ $F9
CHIP    equ $FA
LETTER  equ $FC
BANK0   equ $10
BANK1   equ $11
FROM_Z80 equ $12
VDC_RAM equ $13
VDC_BAD equ $14
STEP    equ $15
HELD    equ $16
IDLE    equ $C0
SEEN    equ $D0
SCREEN  equ $0400
COPY    equ $0800
MOVED   equ $0C00
SPRITES equ $0E00
PICTURE equ $2000
Z80     equ $1FF0
CHARACTERS equ $C000
VIC     equ $D000
SID     equ $D400
MMU     equ $D500
VDC     equ $D600
COLOURS equ $D800
CIA1    equ $DC00
CIA2    equ $DD00
CONFIG  equ $FF00
RAM_SKIP equ 2
WIDTH   equ 40
LINES   equ 15
PER_ROW equ 13
KEYROW  equ 23

        org $E000
start:  sei
        cld
        lda #0                  ; all the ROMs, and the chips
        sta CONFIG
        lda #$70                ; the port: both colour banks 0, and the VIC sees the characters
        sta $01
        lda #$2F
        sta $00
        include "../common/ram6502.asm"
        pha
        lda Z80
        sta FROM_Z80
        lda #0
        sta COPYTO+1
        sta VIC+17
        lda #1
        sta VIC+$30             ; 2 MHz
        lda #2
        ldx #$10
        jsr region
        sta KEEP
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
        lda #$7F                ; no interrupts yet, and the serial bus let go
        sta CIA1+13
        sta CIA2+13
        lda CIA1+13
        lda CIA2+13
        lda #0
        sta VIC+26
        sta CIA1+3
        sta RESTORES
        lda #$FF
        sta CIA1+2
        sta VIC+$2F
        lda #3
        sta CIA2
        lda #$3F
        sta CIA2+2
        ldy #$3F
        jsr MOVED
        ora KEEP
        sta BANK0
        pla
        ora BANK0
        sta BANK0
        lda #$05                ; the lowest 4K the same in both banks
        sta MMU+6
        ldy #$7F
        jsr MOVED
        sta BANK1

        jsr vdc_start
        ldx #$2E
.chip:  lda vic_table,x
        sta VIC,x
        dex
        bpl .chip
        lda #0
        sta VIC+$30
        jsr modes
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO

        jsr say
        db 0,0,"VITRINE TEST ROM - C128",0
        jsr say
        db 0,1,"RAM 0 ",0
        lda BANK0
        jsr verdict
        jsr then
        db "  RAM 1 ",0
        lda #$7E                ; are they two?
        ldx #$3E
        ldy #1
        sty $3000
        jsr MOVED+other-moved
        lda $3000
        eor #1
        ora BANK1
        jsr verdict
        jsr then
        db "  MMU ",0
        lda #0
        sta $30F0
        sta MMU+8
        lda #$30
        sta MMU+7
        lda #$5A
        sta $F0
        lda #0
        sta MMU+7
        lda $30F0
        eor #$5A
        jsr verdict

        jsr say
        db 0,2,"Z80: RAM ",0
        lda FROM_Z80
        jsr verdict
        jsr then
        db " LOOPS ",0
        lda #0
        sta MMU+5
        nop
        lda Z80+2
        jsr hex
        lda Z80+1
        jsr hex

        jsr say
        db 0,3,"ROMS ",0
        lda #$41
        jsr mark
        jsr verdict
        jsr then
        db " ",0
        lda #$81
        jsr mark
        jsr verdict
        jsr then
        db " ",0
        ldx #1
        stx CONFIG
        lda #$D1
        jsr mark
        dex
        stx CONFIG
        jsr verdict
        jsr then
        db "  COLOURS ",0
        lda #6
        sta COLOURS
        inc $01
        lda #9
        sta COLOURS
        dec $01
        lda COLOURS
        and #15
        eor #6
        jsr verdict
        lda #14
        sta COLOURS

        jsr say
        db 0,4,"VIC: LINES ",0
        lda #0
        sta COUNT+1
        jsr frame
.line:  bit VIC+17              ; the highest line's low byte while the ninth bit is set
        bpl .line
.first_line: lda VIC+18
        beq .first_line
.last:  sta COUNT
.more:  lda VIC+18
        beq .top
        cmp COUNT
        bne .last
        beq .more
.top:   lda #1
        jsr hex
        lda COUNT
        jsr hex
        jsr then
        db " LOOPS ",0
        jsr frame_loops
        jsr then
        db " FAST ",0
        inc VIC+$30
        jsr frame_loops
        lda #0
        sta VIC+$30

        jsr say
        db 0,5,"CIA1 IRQ ",0
        lda #lo(20000)
        sta CIA1+4
        lda #hi(20000)
        sta CIA1+5
        lda #$81
        sta CIA1+13
        jsr zero
        lda #$19
        sta CIA1+14
        cli
        jsr until
        sei
        jsr count
        lda #$7F
        sta CIA1+13
        jsr then
        db "  CIA2 NMI ",0
        lda #lo(20000)
        sta CIA2+4
        lda #hi(20000)
        sta CIA2+5
        lda #$81
        sta CIA2+13
        jsr zero
        lda #$19
        sta CIA2+14
        jsr until
        jsr count

        jsr say
        db 0,6,"RASTER IRQ ",0
        lda #60
        sta VIC+18
        lda #1
        sta VIC+26
        lda #$FF
        sta VIC+25
        jsr zero
        cli
.first: lda IRQS
        beq .first
        lda #160
        sta VIC+18
        jsr zero
        jsr until
        sei
        jsr count
        lda #0
        sta VIC+26

        jsr say
        db 0,7,"SID ",0
        lda #0
        sta CHIP
        lda #hi(SID)
        sta CHIP+1
        jsr sid_there
        jsr verdict
        jsr sid_tones

        jsr say
        db 0,8,"VDC ",0
        lda VDC
        and #7
        jsr digit
        jsr then
        db " RAM ",0
        lda VDC_RAM
        jsr hex
        jsr then
        db "K ",0
        lda VDC_BAD
        jsr verdict
        jsr then
        db " COPY ",0
        jsr vdc_copy
        jsr verdict

        jsr say
        db 0,9,"DRIVE: ",0
        jsr drive

        ldx #0
.bytes: txa
        sta SCREEN+11*WIDTH,x
        sta COLOURS+11*WIDTH,x
        inx
        bne .bytes
        jsr vdc_bytes
        jsr sprites
        jsr say
        db 0,10,"SPRITES: ",0
        lda VIC+30
        lda VIC+31
        ldy #2
        jsr frames
        lda VIC+30
        jsr hex
        jsr then
        db " ",0
        lda VIC+31
        jsr hex

        jsr say
        db 30,22,"DONE",0
        lda #$7F
        sta CIA2+13
        lda CIA2+13
        jmp keys

between: rts
scan:   cpx #14
        beq .restore
        cpx #13
        beq .locks
        cpx #11
        beq .second
        cpx #8
        bcs .more
.stick: lda key_masks,x         ; the last of them is all ones: port 1's stick
        sta CIA1
        lda CIA1+1
        rts
.more:  cpx #12
        beq .stick
        lda key_masks,x         ; the lines K0 to K2
        sta VIC+$2F
        lda #$FF
        sta CIA1
        lda CIA1+1
        pha
        lda #$FF
        sta VIC+$2F
        pla
        rts
.second: lda #0                 ; port 2's stick, with the lines let go
        sta CIA1+2
        lda CIA1
        dec CIA1+2
        rts
.locks: lda $01
        and #$40
        sta KEEP
        lda MMU+5
        and #$80
        ora KEEP
        rts
.restore: lda RESTORES
        rts

lines:  lda CIA2                ; bit 6 is CLK and bit 7 DATA
        and #$C0
        eor #$C0
        asl a
        rol a
        bcc .clock
        ora #2
.clock: rts

        include "../common/vic6569.asm"

; The page at A against the characters in the KERNAL's chip: A is 0 if they are the same
mark:   sta PTR+1
        lda #0
        sta PTR
        tay
.look:  lda (PTR),y
        cmp CHARACTERS+$100,y
        bne .out
        iny
        bne .look
        tya
        rts
.out:   lda #1
        rts

; A at ROW and COLUMN on both screens
glyph:  sta LETTER
        lda #0
        sta SPOT+1
        lda ROW                 ; the row x 40
        asl a
        asl a
        adc ROW
        asl a
        asl a
        rol SPOT+1
        asl a
        rol SPOT+1
        sta SPOT
        pha
        lda SPOT+1
        pha
        adc #hi(SCREEN)
        sta SPOT+1
        ldy COLUMN
        lda LETTER
        sta (SPOT),y
        pla                     ; x 80 for the other
        sta SPOT+1
        pla
        asl a
        rol SPOT+1
        clc
        adc COLUMN
        tay
        lda SPOT+1
        adc #0
        jsr vdc_at
        lda LETTER
        jmp vdc_put

; ---- the 80 columns' chip ----
; its register X becomes A; X and Y are kept
vdc_put: ldx #31
vdc_set: stx VDC
.wait:  bit VDC
        bpl .wait
        sta VDC+1
        rts
vdc_get: ldx #31
        stx VDC
.wait:  bit VDC
        bpl .wait
        lda VDC+1
        rts
; its memory's address: A is the high byte and Y the low one
vdc_at: ldx #18
        jsr vdc_set
        tya
        inx
        jmp vdc_set

; the registers, how much RAM it has (in K) to VDC_RAM, whether the first 16K are good to VDC_BAD, and a clear screen
vdc_start:
        ldx #36
.set:   lda vdc_table,x
        cmp #$EE                ; one that is left alone
        beq .left
        jsr vdc_set
.left:  dex
        bpl .set
        lda #0
        tay
        sty STEP
        jsr vdc_at
        ldy #64
.fill:  tya
        eor STEP
        jsr vdc_put
        inc STEP
        bne .fill
        dey
        bne .fill
        lda #0
        sta VDC_BAD
        jsr vdc_at
        ldy #64
.check: jsr vdc_get
        sta HELD
        tya
        eor STEP
        cmp HELD
        beq .right
        inc VDC_BAD
.right: inc STEP
        bne .check
        dey
        bne .check
        lda #$87                ; its picture in dots
        ldx #25
        jsr vdc_set
        ldx #0
        ldy #0
.wait:  dex
        bne .wait
        dey
        bne .wait
        lda #$47
        ldx #25
        jsr vdc_set

        lda #$30                ; is there anything at 8000 of its own?
        ldx #28
        jsr vdc_set
        lda #0
        tay
        jsr vdc_at
        lda #$5A
        jsr vdc_put
        lda #$80
        jsr vdc_at
        lda #$A5
        jsr vdc_put
        lda #0
        jsr vdc_at
        jsr vdc_get
        ldy #$64
        cmp #$5A
        beq .large
        lda #$20
        ldx #28
        jsr vdc_set
        ldy #$16
.large: sty VDC_RAM

        lda #0                  ; spaces, white, and the letters at 2000, sixteen bytes each
        tay
        jsr vdc_at
        lda #' '
        jsr .pages
        lda #$0F
        jsr .pages
        lda #$20
        ldy #0
        jsr vdc_at
        lda #0
        sta PTR
        lda #hi(CHARACTERS)
        sta PTR+1
.letter: lda (PTR),y
        jsr vdc_put
        iny
        tya
        and #7
        bne .letter
        ldx #31
        stx VDC
        ldx #8
.blank: bit VDC
        bpl .blank
        sta VDC+1
        dex
        bne .blank
        tya
        bne .letter
        inc PTR+1
        lda PTR+1
        cmp #hi(CHARACTERS)+8
        bne .letter
        rts
.pages: ldy #0
        ldx #8
        stx HELD
.page:  jsr vdc_put
        iny
        bne .page
        dec HELD
        bne .page
        rts

; 200 bytes filled with a letter at 3C00 and copied from there to 3E00: A is 0 if they have come
vdc_copy: lda #$3C
        ldy #0
        jsr vdc_at
        lda #$20
        ldx #24
        jsr vdc_set
        lda #$C3
        jsr vdc_put
        lda #199
        ldx #30
        jsr vdc_set
        lda #$3E
        ldy #0
        jsr vdc_at
        lda #$A0
        ldx #24
        jsr vdc_set
        lda #$3C
        ldx #32
        jsr vdc_set
        lda #0
        inx
        jsr vdc_set
        lda #200
        ldx #30
        jsr vdc_set
        lda #$20
        ldx #24
        jsr vdc_set
        lda #$3E
        ldy #0
        sty KEEP
        jsr vdc_at
        ldy #200
.look:  jsr vdc_get
        cmp #$C3
        beq .right
        inc KEEP
.right: dey
        bne .look
        lda KEEP
        rts

; every character from its row 11 on, with every colour, line and blink
vdc_bytes: lda #hi(11*80)
        ldy #lo(11*80)
        jsr vdc_at
        ldy #0
.next:  tya
        jsr vdc_put
        iny
        bne .next
        lda #hi($800+11*80)
        ldy #lo($800+11*80)
        jsr vdc_at
        ldy #0
.colour: tya
        jsr vdc_put
        iny
        bne .colour
        rts

nmi:    pha
        lda CIA2+13
        and #1
        bne .timer
        inc RESTORES
        dec IRQS
.timer: inc IRQS
        pla
        rti
irq:    pha
        lda CIA1+13
        lda VIC+25
        sta VIC+25
        inc IRQS
        pla
        rti

; these run in the RAM: `region`, whose copy comes after them, from 1000 to FEFF with the memory that Y chooses, and
; 2 to 3000 in the bank that A chooses, back with X
moved:  sty CONFIG
        lda #$10
        ldx #$FF
        jsr MOVED+moved_end-moved
        ldy #0
        sty CONFIG
        rts
other:  sta CONFIG
        ldy #2
        sty $3000
        stx CONFIG
        ldy #0
        sty CONFIG
        rts
moved_end:

vic_table: db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,$1B,0,0,0,0,$C8,0,$14,$FF,0,0,0,0,0,0
        db 14,6,2,8,5,7,3,1,10,4,13,12,15,9,11
key_masks: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F,$FE,$FD,$FB,$FF,$FF
; 80 columns and 25 rows of 8 lines, about 50 frames a second or 60: the 38 or 32 rows are the only difference
vdc_table: db 126,80,102,$49,38,0,25,32,0,7,$20,7,0,0,0,0,$EE,$EE,$EE,$EE
        db 8,0,$78,8,$20,$47,$F0,0,$20,7,$EE,$EE,$EE,$EE,125,100,5

        include "../common/say6502.asm"
        include "../common/drive6502.asm"
        include "../common/keys6502.asm"
        include "../common/sid6502.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
