; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the C64: 8K for the KERNAL, whose first half is the character ROM too. The same 8K stand in
; for BASIC. The rows of the screen:
;   0      the title
;   1      the 64K of RAM, with that under the ROMs and the chips, which is tested by a program in the RAM
;   2      the ROMs: BASIC and the characters
;   3      the VIC: how many lines it has, the loops in a frame, and those with the screen off
;   4      the 6526s: the loops until a timer interrupts, 20000 cycles later: the first one's by IRQ, the second's by NMI
;   5      the loops between two interrupts by the VIC, 100 lines apart
;   6      the SIDs at $D400 and $D420
;   7      the RAM expansion: how many of its 64K are good, or of a GeoRAM's 16K
;   8      what the disk drive with our test ROM says
;   9      that two sprites that touch each other and the letters say so
;   11-16  every character in every colour
;   17-20  the eight sprites
;   23-24  the keyboard's eight columns, the sticks 2 and 1, the paddles of port 1 and those of port 2, and how often
;          RESTORE was pressed
; Before the text come the VIC's other modes.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
SHIFT   equ $F3
TRIES   equ $F4
SPOT    equ $F6
KEEP    equ $F8
RESTORES equ $F9
CHIP    equ $FA                 ; a SID's address
IDLE    equ $C0
SEEN    equ $D0
SCREEN  equ $0400
COPY    equ $0800
MOVED   equ $0C00               ; what must run in the RAM
SPRITES equ $0E00
PICTURE equ $2000
VIC     equ $D000
SID     equ $D400
COLOURS equ $D800
CIA1    equ $DC00
CIA2    equ $DD00
RAM_SKIP equ 2
WIDTH   equ 40
LINES   equ 15
PER_ROW equ 13
KEYROW  equ 23

        org $E000
        include "../common/cbm_characters.asm"

        org $F000
start:  sei
        cld
        lda #$37                ; the processor's port: the ROMs and the chips
        sta $01
        lda #$2F
        sta $00
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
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
        lda #3
        sta CIA2
        lda #$3F
        sta CIA2+2
        lda #$10
        ldx #0
        jsr MOVED
        ora KEEP
        sta KEEP
        pla
        ora KEEP
        pha

        ldx #$2E
.chip:  lda vic_table,x
        sta VIC,x
        dex
        bpl .chip
        jsr modes
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO

        jsr say
        db 0,0,"VITRINE TEST ROM - C64",0
        jsr say
        db 0,1,"RAM 0002 TO FFFF ",0
        pla
        jsr verdict

        jsr say
        db 0,2,"BASIC ",0
        lda #$A1
        jsr mark
        jsr verdict
        jsr then
        db "  CHARACTERS ",0
        lda #$33
        sta $01
        lda #$D1
        jsr mark
        ldx #$37
        stx $01
        jsr verdict

        jsr say
        db 0,3,"VIC: LINES ",0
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
        db " DARK ",0
        lda #$0B
        sta VIC+17
        ldy #2
        jsr frames
        jsr frame_loops
        lda #$1B
        sta VIC+17

        jsr say
        db 0,4,"CIA1 IRQ ",0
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
        db 0,5,"RASTER IRQ ",0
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
        db 0,6,"SID D400 ",0
        lda #0
        sta CHIP
        lda #hi(SID)
        sta CHIP+1
        jsr sid_there
        jsr verdict
        jsr sid_tones
        jsr then
        db "  D500 ",0
        lda #0
        sta CHIP
        lda #hi(SID)+1
        sta CHIP+1
        lda #$20                ; the first chip is seen at $D500 as well: is it another one?
        sta SID+18
        lda #0
        sta SID+14
        sta SID+15
        jsr sid_there
        tax
        bne .one
        lda #$20
        sta SID+18
        lda SID+27              ; its oscillator has been set going only if it is the same
        ldx #0
.same:  cmp SID+27
        bne .one
        dex
        bne .same
        jsr sid_tones
        jsr then
        db "GOOD",0
        jmp .expansion
.one:   jsr then
        db "NONE",0

.expansion:
        jsr say
        db 0,7,"EXPANSION: ",0
        jsr expansion

        jsr say
        db 0,8,"DRIVE: ",0
        jsr drive

        ldx #0
.bytes: txa
        sta SCREEN+11*WIDTH,x
        sta COLOURS+11*WIDTH,x
        inx
        bne .bytes
        jsr sprites
        jsr say
        db 0,9,"SPRITES: ",0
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
scan:   cpx #10
        bcs .paddles
        cpx #8
        beq .second
        lda key_masks,x         ; the last of them is all ones: port 1's stick
        sta CIA1
        lda CIA1+1
        rts
.second: lda #0                 ; port 2's stick, with the lines let go
        sta CIA1+2
        lda CIA1
        dec CIA1+2
        rts
.paddles: cpx #14
        beq .restore
        lda pot_masks-10,x
        sta CIA1
        txa
        pha
        ldy #5
.wait:  dex
        bne .wait
        dey
        bne .wait
        and #1
        tay
        lda SID+25,y
        sta KEEP
        pla
        tax
        lda #$FF
        sta CIA1
        lda KEEP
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

zero:   lda #0
        sta COUNT
        sta COUNT+1
        sta IRQS
        rts
; loops counted until an interrupt
until:  inc COUNT
        bne .low
        inc COUNT+1
        beq .over
.low:   lda IRQS
        beq until
.over:  rts
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frame:  bit VIC+17
        bpl frame
.top:   bit VIC+17
        bmi .top
        rts
frames: jsr frame
        dey
        bne frames
        rts
frame_loops:
        jsr zero
        jsr frame
.high:  inc COUNT
        bne .high_low
        inc COUNT+1
.high_low: bit VIC+17
        bpl .high
.rest:  inc COUNT
        bne .rest_low
        inc COUNT+1
.rest_low: bit VIC+17
        bmi .rest
        jmp count

clear:  ldx #0
.next:  lda #' '
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        lda #14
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
        lda #hi(PICTURE)
        sta PTR+1
        ldy #0
.dots:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .dots
        inc PTR+1
        lda PTR+1
        cmp #hi(PICTURE)+$20
        bne .dots
        ldx #0
.mode:  lda mode_table,x
        beq .end
        sta VIC+17
        lda mode_table+1,x
        sta VIC+22
        lda mode_table+2,x
        sta VIC+24
        ldy #4
        jsr frames
        inx
        inx
        inx
        bne .mode
.end:   lda #$1B
        sta VIC+17
        lda #$C8
        sta VIC+22
        lda #$14
        sta VIC+24
        rts
; the registers $11, $16 and $18: letters, 24 rows of 38, four papers, several colours; dots, and those in several colours
mode_table: db $1B,$C8,$14, $13,$C3,$14, $5B,$C8,$14, $1B,$D8,$14, $3B,$C8,$18, $3B,$D8,$18, 0

; Eight of them, all with the same dots. The first two overlap, behind the letters; each has its colour, and some are
; wide, high, behind the letters or in more colours.
sprites: ldx #62
.stripe: txa
        eor #$A5
        sta SPRITES,x
        dex
        bpl .stripe
        ldx #7
.each:  lda #SPRITES/64
        sta SCREEN+$3F8,x
        lda sprite_x,x
        pha
        txa
        asl a
        tay
        pla
        sta VIC,y
        lda #186
        cpx #2
        bcs .low
        lda #162                ; the fourteenth row
.low:   sta VIC+1,y
        dex
        bpl .each
        lda #$C0
        sta VIC+16
        lda #$18
        sta VIC+23
        lda #$30
        sta VIC+29
        lda #$48
        sta VIC+28
        lda #$A3
        sta VIC+27
        lda #$FF
        sta VIC+21
        rts
sprite_x: db 200,210,30,70,110,170,0,40

; an REU keeps a number in each 64K, a GeoRAM in each 16K; then how many of them come back
expansion:
        lda #$5A
        sta $DF02
        eor $DF02
        bne .georam
        jsr then
        db "REU ",0
        ldx #7
.store: lda #$B0                ; to the REU, at once
        jsr transfer
        dex
        bpl .store
        ldx #0
.fetch: lda #$B1
        jsr transfer
        cpx KEEP
        bne .counted
        inx
        cpx #8
        bne .fetch
.counted: txa
        jsr hex
        jsr then
        db "0000 STATUS ",0
        lda $DF00
        and #$1F
        jmp hex
.georam: lda #0
        sta $DFFE
        ldx #$1F
.each:  stx $DFFF
        stx $DE00
        dex
        bpl .each
        ldx #0
.look:  stx $DFFF
        cpx $DE00
        bne .there
        inx
        cpx #$20
        bne .look
.there: cpx #2
        bcc .none
        jsr then
        db "GEORAM ",0
        txa
        jsr hex
        jsr then
        db " X 16K",0
        rts
.none:  jsr then
        db "NONE",0
        rts
; one byte, KEEP, to or from bank X; KEEP is X first
transfer: pha
        and #1
        bne .from
        stx KEEP
.from:  lda #KEEP
        sta $DF02
        lda #0
        sta $DF03
        sta $DF04
        sta $DF05
        sta $DF08
        sta $DF0A
        stx $DF06
        lda #1
        sta $DF07
        pla
        sta $DF01
        rts

; The page at A against the ROM's letters: A is 0 if they are the same
mark:   sta PTR+1
        lda #0
        sta PTR
        tay
.look:  lda (PTR),y
        cmp characters+$100,y
        bne .out
        iny
        bne .look
        tya
        rts
.out:   lda #1
        rts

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

; `region`, whose copy comes after this, with nothing but RAM
moved:  ldy #$34
        sty $01
        jsr MOVED+moved_end-moved
        ldy #$37
        sty $01
        rts
moved_end:

vic_table: db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,$1B,0,0,0,0,$C8,0,$14,$FF,0,0,0,0,0,0
        db 14,6,2,8,5,7,3,1,10,4,13,12,15,9,11
key_masks: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F,$FF,$FF
pot_masks: db $40,$40,$80,$80

        include "../common/say6502.asm"
        include "../common/drive6502.asm"
        include "../common/keys6502.asm"
        include "../common/sid6502.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
