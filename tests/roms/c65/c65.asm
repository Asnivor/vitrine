; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Commodore 65: 128K in the place of its system ROM, $20000 to $3FFFF. An address here is
; one in the ROM's first 64K, so the program stands at $E000, where the C64's KERNAL is after a reset. It tests, shows
; and plays, in this order:
;   - the memory: pages 0 and 1, then all 128K through MAP, then the RAM expansion's size
;   - the 65CE02's own instructions, MAP, what $D030 puts in the map, the DMA controller
;   - the VIC-III in the C64's mode at 1 MHz, with two sprites, then at 3.5 MHz with characters in RAM and the C65's set,
;     and with its video memory in the expansion if there is one
;   - a multicolour bitmap, a bitmap in 640 dots, eight bitplanes with the palette, four in 640 dots, and all of 1280 dots,
;     400 lines and interlace
;   - a tone on the right SID, then the left, then both
; and writes what it found in 80 columns, each result GOOD or FAULT:
;   lines 16-18 the keyboard's nine columns, row 0 to 7, 1 = pressed, each key kept once it has been seen; CAPS LOCK as
;               it is now, and RESTORE once it has been seen
; The screens hold ASCII, and our letters stand at their ASCII places in the C64's character set.
        cpu 65ce02

; ---- variables ----
PTR     equ $02
CUR     equ $04                 ; where print writes
TMP     equ $06
WORD    equ $08
SEED    equ $0A
BLOCK   equ $0B
FRAMES  equ $0C                 ; raster interrupts so far
TIMERS  equ $0D                 ; CIA 1's timer interrupts
NMIS    equ $0E                 ; CIA 2's
RESTORE equ $0F
EXPAND  equ $10                 ; the expansion's 64K blocks
REVISION equ $11                ; of the DMA controller: 0 the F018, 1 the F018B
LAST    equ $12                 ; the last raster line's low byte
COUNT   equ $14
LOOPS1  equ $16
LOOPS3  equ $18
LOOPS80 equ $1A
CYCLES  equ $1C
RUN     equ $1E
PLANE   equ $20
PAGE    equ $21
CAPS    equ $22
COLUMN  equ $23
FAULTS  equ $30                 ; a byte for each result, by these numbers
F_LOW   equ 0
F_BANK0 equ 1
F_BANK1 equ 2
F_CPU   equ 3
F_MAP   equ 4
F_ROMS  equ 5
F_DMA   equ 6
F_IRQ   equ 7
F_NMI   equ 8
F_RIGHT equ 9
F_LEFT  equ 10
F_SPRITE equ 11
F_PLANE equ 12
SEEN    equ $40                 ; nine bytes: keys seen, a column each

LOOK    equ $0300               ; a routine in RAM
LIST    equ $0340               ; a DMA list, good for both revisions
MATRIX40 equ $0400
SPRITE  equ $0E00
SCREEN  equ $0800
SCRATCH equ $1800
CHARS   equ $2000
WINDOW  equ $4000               ; MAP's block 2, through which the rest is seen

; ---- marks that show which part of the ROM is seen ----
        org $0000
        db $20
        org $9000               ; the C65's character set: stripes and chequers
        ds 256,$F0
        ds 256,$CC
        ds 256,$AA
        ds 256,$81
        ds 256,$0F
        ds 256,$33
        ds 256,$55
        ds 256,$18
        org $C000
        db $2C
        org $18000
        db $38
        org $1A000
        db $3A
        org $1E000
        db $3E

        org $D000               ; the C64's character set
        ds 256,$00
        include "../common/font.asm"
        ds 256,$3C
        ds 256,$66
        ds 256,$99
        ds 256,$C3

        org $E000
start:  sei
        cld
        ldx #$FF
        txs
        lda #$A5                ; the VIC-III's own mode, then 3.5 MHz
        sta $D02F
        lda #$96
        sta $D02F
        lda #$40
        sta $D031

; ---- pages 0 and 1, before anything is kept in them: Y counts the faults ----
        ldy #0
        ldx #2
.fill:  txa
        eor #$55
        sta abs:$0000,x
        inx
        bne .fill
.fill1: txa
        eor #$AA
        sta $0100,x
        inx
        bne .fill1
        ldx #2
.check: txa
        eor #$55
        cmp abs:$0000,x
        beq .same
        iny
.same:  eor #$FF                ; then every bit the other way
        sta abs:$0000,x
        cmp abs:$0000,x
        beq .same2
        iny
.same2: inx
        bne .check
.check1: txa
        eor #$AA
        cmp $0100,x
        beq .same3
        iny
.same3: eor #$FF
        sta $0100,x
        cmp $0100,x
        beq .same4
        iny
.same4: inx
        bne .check1
        lda #0
        ldx #2
.zero:  sta abs:$0000,x
        inx
        bne .zero
        sty FAULTS+F_LOW
        lda #$36                ; the C64's map without BASIC; the lines before their direction, or this ROM goes
        sta $01
        lda #$2F
        sta $00

; ---- 128K, by 8K blocks through MAP: all filled first, so that a block that shows twice is found ----
        lda #0
.mfill: sta BLOCK
        jsr memory_block
.mfillp: tza
        eor SEED
        eor PTR+1
        sta (PTR),z
        inz
        bne .mfillp
        inc PTR+1
        lda PTR+1
        cmp #hi(WINDOW)+$20
        bne .mfillp
        lda BLOCK
        inc a
        cmp #16
        bne .mfill
        lda #0
.mcheck: sta BLOCK
        jsr memory_block
.mcheckp: tza
        eor SEED
        eor PTR+1
        cmp (PTR),z
        bne .mfault
        eor #$FF
        sta (PTR),z
        cmp (PTR),z
        beq .mgood
.mfault: lda BLOCK              ; blocks 0 to 7 are bank 0
        lsr a
        lsr a
        lsr a
        tax
        inc FAULTS+F_BANK0,x
.mgood: inz
        bne .mcheckp
        inc PTR+1
        lda PTR+1
        cmp #hi(WINDOW)+$20
        bne .mcheckp
        lda BLOCK
        inc a
        cmp #16
        bne .mcheck

; ---- the expansion, at $80000: 64K blocks that keep their own numbers. $D0A0 bit 3 shows the second 512K ----
        ldx #0
.emark: jsr expansion_block
        stx WINDOW
        txa
        eor #$FF
        sta WINDOW+1
        inx
        cpx #16
        bne .emark
        ldx #0
.ecount: jsr expansion_block
        cpx WINDOW
        bne .ecounted
        txa
        eor #$FF
        cmp WINDOW+1
        bne .ecounted
        inx
        cpx #16
        bne .ecount
.ecounted:
        stx EXPAND
        lda #0
        sta $D0A0
        jsr unmap

; ---- the 65CE02's own instructions ----
        ldz #$7F
        inz
        tza
        cmp #$80
        bne .cbad
        ldz #0
        lda #5
        neg
        cmp #$FB
        bne .cbad
        lda #$81                ; ASR keeps the sign and gives bit 0 to the carry
        asr
        bcc .cbad
        cmp #$C0
        bne .cbad
        lda #$FF
        sta WORD
        lda #0
        sta WORD+1
        inw WORD
        lda WORD
        bne .cbad
        lda WORD+1
        cmp #1
        bne .cbad
        dew WORD
        lda WORD
        cmp #$FF
        bne .cbad
        lda #$81
        sta WORD+1
        asw WORD                ; $81FF
        bcc .cbad
        lda WORD+1
        cmp #$03
        bne .cbad
        phw #$1234              ; the low byte goes first
        pla
        cmp #$12
        bne .cbad
        pla
        cmp #$34
        bne .cbad
        lda #hi(LIST)           ; the base page moves
        tab
        sta $50
        lda #0
        tab
        lda LIST & $FF00 | $50
        cmp #hi(LIST)
        bne .cbad
        lda #hi(sample)         ; a pointer in the stack
        pha
        lda #lo(sample)
        pha
        ldy #1
        lda (1,sp),y
        plx
        plx
        cmp #$C7
        bne .cbad
        sed
        clc
        lda #$19
        adc #$28
        cld
        cmp #$47
        bne .cbad
        lda #0
        bsr far
        cmp #$99
        beq .cgood
.cbad:  inc FAULTS+F_CPU
.cgood: ldz #0

; ---- MAP: by 256 bytes, in the upper half, and in the place of the I/O ----
        lda #$5A
        sta $2345
        lda #$E3                ; $4045 is $02345
        ldx #$4F
        ldy #0
        ldz #0
        map
        eom
        lda WINDOW+$45
        cmp #$5A
        bne .pbad
        lda #0                  ; $8000 is $12000
        tax
        ldy #$A0
        ldz #$10
        map
        eom
        lda #$77
        sta $8001
        lda #9                  ; and so is block 9
        jsr set_block
        lda WINDOW+1
        cmp #$77
        bne .pbad
        jsr unmap
        lda #0
        sta $D020
        sta $5020
        tax
        ldy #$80                ; $C000 is $04000, and there is no I/O there
        ldz #$4F
        map
        eom
        lda #3
        sta $D020
        jsr unmap
        lda $5020
        cmp #3
        bne .pbad
        lda $D020
        and #15
        beq .pgood
.pbad:  inc FAULTS+F_MAP
.pgood: jsr unmap

; ---- $D030: the C65's ROMs come before RAM, and the colour memory's second K before the CIAs ----
        ldx #look_end-look_start-1
.copy:  lda look_start,x
        sta LOOK,x
        dex
        bpl .copy
        lda #$11
        sta $8000
        sta $C000
        ldx #0
.rom:   lda rom_tests,x         ; $D030, the address's high byte, the byte that must be there
        sta TMP
        lda #0
        sta PTR
        lda rom_tests+1,x
        sta PTR+1
        lda TMP
        jsr LOOK
        cmp rom_tests+2,x
        bne .rbad
        inx
        inx
        inx
        cpx #rom_tests_end-rom_tests
        bne .rom
        lda #1
        sta $D030
        lda #$3C
        sta $DC05
        lda #0
        sta $D030
        lda #15
        jsr set_block
        lda WINDOW+$1C05        ; $1FC05
        cmp #$3C
        bne .rbad
        jsr unmap
        lda #$32                ; the port shows the C64's characters in the place of the I/O
        sta $01
        lda $D000+'A'*8
        ldx $D000+'A'*8+1
        ldy #$36
        sty $01
        cmp #$38
        bne .rbad
        cpx #$44
        beq .rgood
.rbad:  inc FAULTS+F_ROMS
.rgood: jsr unmap

; ---- the DMA controller. The first F018 takes the direction from the bank byte, the F018B from the command ----
        lda #0
        tax
.dzero: sta SCRATCH,x
        inx
        bne .dzero
.dfill: txa
        inc a
        sta SCRATCH+$20,x       ; 1 to 8
        inx
        cpx #8
        bne .dfill
        lda #5                  ; with 3 it has every pair of bits
        sta SCRATCH+$28
        lda #lo(list_fill)
        ldx #hi(list_fill)
        jsr dma_rom
        lda #lo(list_copy)
        ldx #hi(list_copy)
        jsr dma_rom
        lda #lo(list_swap)
        ldx #hi(list_swap)
        jsr dma_rom
        lda #lo(list_down)
        ldx #hi(list_down)
        jsr dma_rom
        ldx SCRATCH+$41
        lda #lo(lists_first)
        ldy #hi(lists_first)
        cpx #3
        beq .drun
        inc REVISION
        lda #lo(lists_second)
        ldy #hi(lists_second)
        cpx #1
        bne .dbad
.drun:  phy
        plx
        jsr dma_rom
        ldx #0
.dcheck: ldy dma_tests,x
        lda SCRATCH,y
        cmp dma_tests+1,x
        bne .dbad
        inx
        inx
        cpx #dma_tests_end-dma_tests
        bne .dcheck
        lda $D703
        bpl .dgood
.dbad:  inc FAULTS+F_DMA
.dgood:

; ---- interrupts, and the last raster line ----
.high:  bit $D011
        bpl .high
.line:  lda $D012
        ldy $D011
        bpl .top
        sta LAST
        bra .line
.top:   lda #250
        sta $D012
        lda #$1B
        sta $D011
        lda #1
        sta $D019
        sta $D01A
        lda #$7F
        sta $DC0D
        sta $DD0D
        lda $DC0D
        lda $DD0D
        cli
        jsr frame
        lda #0
        sta $DC04
        sta $DD04
        lda #$10
        sta $DC05
        sta $DD05
        lda #$81
        sta $DC0D
        sta $DD0D
        lda #$19                ; once
        sta $DC0E
        sta $DD0E
        ldx #2
        jsr frames
        lda #$7F
        sta $DC0D
        sta $DD0D
        lda TIMERS
        cmp #1
        beq .irq
        inc FAULTS+F_IRQ
.irq:   lda NMIS
        cmp #1
        beq .nmi
        inc FAULTS+F_NMI
.nmi:   lda #$FF                ; and a frame in the timer's cycles
        sta $DD04
        sta $DD05
        jsr frame
        lda #$11
        sta $DD0E
        jsr frame
        lda #0
        sta $DD0E
        lda $DD04
        eor #$FF
        sta CYCLES
        lda $DD05
        eor #$FF
        sta CYCLES+1

; ---- the SIDs: their third oscillators can be read ----
        ldx #0
        jsr oscillator
        beq .left
        inc FAULTS+F_RIGHT
.left:  ldx #$40
        jsr oscillator
        beq .tones
        inc FAULTS+F_LEFT
.tones: ldx #0
        lda #$1D
        jsr tone

; ---- the C64's mode: 40 columns, the C64's characters, two sprites on each other, 1 MHz ----
        ldx #0
.text:  txa
        sta MATRIX40,x
        sta MATRIX40+$100,x
        sta MATRIX40+$200,x
        sta MATRIX40+$2E8,x
        and #15
        sta $D800,x
        sta $D900,x
        sta $DA00,x
        sta $DAE8,x
        inx
        bne .text
        ldx #39
.title: lda title40,x
        sta MATRIX40,x
        lda #1
        sta $D800,x
        dex
        bpl .title
        ldx #62
        lda #$FF
.sprite: sta SPRITE,x
        dex
        bpl .sprite
        lda #SPRITE/64
        sta MATRIX40+$3F8
        sta MATRIX40+$3F9
        lda #100
        sta $D000
        sta $D001
        lda #112
        sta $D002
        sta $D003
        lda #7
        sta $D027
        lda #2
        sta $D028
        lda #3
        sta $D015
        lda #14
        sta $D020
        lda #6
        sta $D021
        lda #$08
        sta $D016
        lda #$14                ; the matrix at $0400, the characters at $1000
        sta $D018
        lda #0
        sta $D031
        sta $D02F
        jsr frame
        lda $D01E
        ldx #2
        jsr frames
        lda $D01E
        and #3
        cmp #3
        beq .sprites
        inc FAULTS+F_SPRITE
.sprites:
        jsr loops
        stx LOOPS1
        sty LOOPS1+1
        lda #0
        sta $D015

; ---- the same at 3.5 MHz, with the characters turned over in RAM ----
        lda #$A5
        sta $D02F
        lda #$96
        sta $D02F
        lda #$40
        sta $D031
        lda #hi(CHARS)
        sta PTR+1
        lda #$D0
        sta TMP+1
        lda #0
        sta PTR
        sta TMP
        tay
        sei
        lda #$32
        sta $01
.chars: lda (TMP),y
        eor #$FF
        sta (PTR),y
        iny
        bne .chars
        inc PTR+1
        inc TMP+1
        lda TMP+1
        cmp #$D8
        bne .chars
        lda #$36
        sta $01
        cli
        lda #$18
        sta $D018
        jsr loops
        stx LOOPS3
        sty LOOPS3+1
        lda #$14                ; and with the C65's own set
        sta $D018
        lda #$40
        sta $D030
        ldx #3
        jsr frames
        lda #0
        sta $D030

; ---- the video memory in the expansion: a copy of all 128K, with part of its text changed ----
        lda EXPAND
        beq .none
        lda #lo(list_expand0)
        ldx #hi(list_expand0)
        jsr dma_rom
        lda #lo(list_expand1)
        ldx #hi(list_expand1)
        jsr dma_rom
        lda #lo(list_expandx)
        ldx #hi(list_expandx)
        jsr dma_rom
        lda #1
        sta $D0A0
        ldx #3
        jsr frames
        lda #0
        sta $D0A0
.none:

; ---- a multicolour bitmap in the C64's place, then 640 dots ----
        ldx #0
        jsr tone_off
        ldx #$40
        lda #$2B
        jsr tone
        lda #0
        sta PTR
        tay
        lda #hi(CHARS)
        sta PTR+1
.bits:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .bits
        inc PTR+1
        lda PTR+1
        cmp #hi(CHARS)+$20
        bne .bits
        lda #$3B
        sta $D011
        lda #$18
        sta $D016
        sta $D018
        ldx #3
        jsr frames
        ldx #0                  ; its matrix is 2K at $0800, its picture 16K at $4000
.wide:  txa
        sta SCREEN,x
        sta SCREEN+$100,x
        sta SCREEN+$200,x
        sta SCREEN+$300,x
        eor #$FF
        sta SCREEN+$400,x
        sta SCREEN+$500,x
        sta SCREEN+$600,x
        sta SCREEN+$700,x
        inx
        bne .wide
        jsr planes
        lda #$08
        sta $D016
        lda #$28
        sta $D018
        lda #$C0
        sta $D031
        ldx #3
        jsr frames

; ---- bitplanes: each cell of eight lines has its own number as its colour, and the palette goes through 4096 ----
        ldx #0
.palette: txa
        lsr a
        lsr a
        lsr a
        lsr a
        sta $D100,x
        txa
        and #15
        sta $D200,x
        txa
        lsr a
        lsr a
        and #15
        sta $D300,x
        inx
        bne .palette
        lda #$04
        sta $D030
        lda #$1B
        sta $D011
        ldx #7
.where: lda planes320,x
        sta $D033,x
        dex
        bpl .where
        lda #$FF
        sta $D032
        lda #0
        sta $D03B
        lda #$50
        sta $D031
        ldx #3
        jsr frames
        lda #3                  ; cell 3 of the second row, line 2: byte $15A of each plane
        sta $D03C
        lda #10
        sta $D03D
        lda $D040
        pha
        lda #$A6
        sta $D040
        cmp $4000+$15A
        bne .abad
        lda #10                 ; $14000
        jsr set_block
        lda $D041
        pha
        lda #$59
        sta $D041
        cmp WINDOW+$15A
        beq .agood
        inc FAULTS+F_PLANE
.agood: pla
        sta $D041
        bra .aback
.abad:  inc FAULTS+F_PLANE
.aback: pla
        sta $D040
        jsr unmap
        lda #$FF                ; the complement of every plane
        sta $D03B
        ldx #2
        jsr frames
        lda #0
        sta $D03B
        ldx #0                  ; both tones
        lda #$1D
        jsr tone
        ldx #3
.where2: lda planes640,x
        sta $D033,x
        dex
        bpl .where2
        lda #$0F
        sta $D032
        lda #$D0
        sta $D031
        ldx #3
        jsr frames
        lda #$DD                ; 1280 dots, 400 lines, interlace
        sta $D031
        ldx #5
        jsr frames

; ---- the report: 80 columns with attributes, in the ROM's colours ----
        lda #$E0
        sta $D031
        lda #0
        sta $D030
        lda #$24
        sta $D018
        lda #$0F                ; highlighted, the letters are yellow and the paper dark
        sta $D100+17
        sta $D200+17
        lda #0
        sta $D300+17
        sta $D100+22
        sta $D200+22
        lda #8
        sta $D300+22
        ldx #0
        jsr tone_off
        ldx #$40
        jsr tone_off
        lda #lo(list_blank)
        ldx #hi(list_blank)
        jsr dma_rom
        lda #lo(list_white)
        ldx #hi(list_white)
        jsr dma_rom

        lda #lo(t_title)
        ldx #hi(t_title)
        jsr say
        ldx #attributes_end-attributes-1
.attribute: lda attributes,x
        sta $D800+80+12,x
        dex
        bpl .attribute
        ldx #0
.results: lda results,x         ; a text, then the number of its result
        beq .numbers
        phx
        pha
        lda results-1,x
        plx
        jsr say
        plx
        ldy results+1,x
        phx
        lda FAULTS,y
        jsr verdict
        plx
        inx
        inx
        inx
        bra .results
.numbers:
        lda #lo(t_expansion)
        ldx #hi(t_expansion)
        jsr say
        lda EXPAND              ; blocks of 64K
        lsr a
        lsr a
        jsr hex
        lda EXPAND
        and #3
        lsr a
        ror a
        ror a
        jsr hex
        lda #lo(t_second)
        ldx #hi(t_second)
        ldy REVISION
        bne .revision
        lda #lo(t_first)
        ldx #hi(t_first)
.revision:
        jsr say
        lda #lo(t_cycles)
        ldx #hi(t_cycles)
        jsr say
        lda CYCLES+1
        jsr hex
        lda CYCLES
        jsr hex
        lda #lo(t_last)
        ldx #hi(t_last)
        jsr say
        lda LAST
        jsr hex
        lda #lo(t_loops1)
        ldx #hi(t_loops1)
        jsr say
        lda LOOPS1+1
        jsr hex
        lda LOOPS1
        jsr hex
        lda #lo(t_loops3)
        ldx #hi(t_loops3)
        jsr say
        lda LOOPS3+1
        jsr hex
        lda LOOPS3
        jsr hex
        ldx #0                  ; three lines of characters
.set:   txa
        sta SCREEN+12*80,x
        inx
        cpx #240
        bne .set
        jsr frame
        jsr loops
        stx LOOPS80
        sty LOOPS80+1
        lda #lo(t_loops80)
        ldx #hi(t_loops80)
        jsr say
        lda LOOPS80+1
        jsr hex
        lda LOOPS80
        jsr hex
        lda #lo(t_keys)
        ldx #hi(t_keys)
        jsr say
        lda #lo(t_keys5)
        ldx #hi(t_keys5)
        jsr say
        lda #lo(t_caps)
        ldx #hi(t_caps)
        jsr say
        lda #lo(t_restore)
        ldx #hi(t_restore)
        jsr say
        lda #lo(t_done)
        ldx #hi(t_done)
        jsr say

; ---- the keyboard, for ever: a look a frame ----
        lda #$FF
        sta $DC02
        lda #0
        sta $DC03
keys:   jsr frame
        ldx #7
.column: lda drive,x
        sta $DC00
        lda $DC01
        eor #$FF
        ora SEEN,x
        sta SEEN,x
        dex
        bpl .column
        lda #$FF                ; the ninth column is a line of its own
        sta $DC00
        lda #2
        sta $D608
        lda #0
        sta $D607
        lda $DC01
        eor #$FF
        ora SEEN+8
        sta SEEN+8
        lda #0
        sta $D608
        ldx #0
.show:  lda key_places,x
        sta CUR
        lda key_places+9,x
        sta CUR+1
        lda SEEN,x
        ldy #0
.bit:   lsr a                   ; row 0 first
        pha
        lda #'0'
        adc #0
        sta (CUR),y
        pla
        iny
        cpy #8
        bne .bit
        inx
        cpx #9
        bne .show
        lda $D607               ; low when it is down
        and #1
        eor #'1'
        sta SCREEN+18*80+10
        lda RESTORE
        ora #'0'
        sta SCREEN+18*80+21
        bra keys

; ---- the parts used above ----
; The window shows the 8K block A of the memory; the other blocks aren't mapped. Changes A, X, Y, and Z to 0.
set_block:
        sec
        sbc #2                  ; the window's own block
        pha
        lsr a
        lsr a
        lsr a
        and #$0F
        ora #$40
        tax
        pla
        asl a
        asl a
        asl a
        asl a
        asl a
        ldy #0
        ldz #0
        map
        eom
        rts

unmap:  lda #0
        tax
        tay
        taz
        map
        eom
        rts

; BLOCK in the window, for the memory test: PTR at its start, Z 0, and a seed that is the block's own. Pages 0 and 1
; are in use.
memory_block:
        lda BLOCK
        jsr set_block
        lda BLOCK
        eor #$A5
        sta SEED
        lda #0
        sta PTR
        lda #hi(WINDOW)
        ldx BLOCK
        bne .whole
        lda #hi(WINDOW)+2
.whole: sta PTR+1
        rts

; The expansion's 64K block X in the window; keeps X.
expansion_block:
        phx
        txa
        and #8
        sta $D0A0
        txa
        and #7
        clc
        adc #$47                ; $80000 less the window's own $4000
        tax
        lda #$C0
        ldy #0
        ldz #0
        map
        eom
        plx
        rts

; Copied to RAM: the byte at (PTR) with A in $D030. Keeps X.
look_start:
        sta $D030
        ldy #0
        lda (PTR),y
        sty $D030
        rts
look_end:

; Runs the list at XA, in the ROM or in the RAM.
dma_rom:
        ldy #2
        bra dma
dma_ram:
        ldy #0
dma:    sty $D702
        stx $D701
        sta $D700
        rts

; Eight planes of 8K, four from $04000 and four from $14000: 8 << plane bytes of 0, as many of $FF, and so on.
planes: lda #0
        sta PLANE
        lda #8
        sta RUN
        lda #0
        sta RUN+1
.plane: lda PLANE
        lsr a
        asl a
        asl a
        asl a
        asl a
        asl a
        adc #$40
        sta PAGE
        lda PLANE
        and #1
        sta LIST+5              ; the source's bank and the target's
        sta LIST+8
        lda #0
        sta LIST+3              ; the fill's byte
        sta LIST+4
        sta LIST+6
        sta LIST+9
        sta LIST+10
        sta LIST+11
        lda #3
        sta LIST
        lda RUN
        sta LIST+1
        lda RUN+1
        sta LIST+2
        lda PAGE
        sta LIST+7
        jsr .list
        lda RUN
        sta LIST+6
        lda RUN+1
        clc
        adc PAGE
        sta LIST+7
        lda #$FF
        sta LIST+3
        jsr .list
        lda #0                  ; the rest is copied from what is there
        sta LIST
        sta LIST+3
        lda PAGE
        sta LIST+4
        asl abs:RUN
        rol abs:RUN+1
        lda RUN
        sta LIST+6
        lda RUN+1
        clc
        adc PAGE
        sta LIST+7
        sec
        lda #0
        sbc RUN
        sta LIST+1
        lda #$20
        sbc RUN+1
        sta LIST+2
        jsr .list
        inc PLANE
        lda PLANE
        cmp #8
        lbne .plane
        rts
.list:  lda #lo(LIST)
        ldx #hi(LIST)
        jmp dma_ram

; The next raster interrupt, or X of them.
frame:  lda FRAMES
.wait:  cmp FRAMES
        beq .wait
        rts
frames: jsr frame
        dex
        bne frames
        rts

; Loops between two raster interrupts, in YX.
loops:  lda #0
        sta COUNT
        sta COUNT+1
        jsr frame
        lda FRAMES
.loop:  inw COUNT
        cmp FRAMES
        beq .loop
        ldx COUNT
        ldy COUNT+1
        rts

; The SID at X: Z set if its third oscillator runs.
oscillator:
        lda #$10
        sta $D40F,x
        lda #$20                ; a sawtooth, without its envelope
        sta $D412,x
        ldy $D41B,x
        sty TMP
        ldz #100
.wait:  dez
        bne .wait
        lda $D41B,x
        eor TMP
        tay
        lda #0
        sta $D412,x
        tya
        beq .stopped
        lda #0
        rts
.stopped:
        lda #1
        rts

; A triangle of pitch A on the SID at X.
tone:   sta $D401,x
        lda #0
        sta $D400,x
        sta $D405,x
        lda #$F0
        sta $D406,x
        lda #$0F
        sta $D418,x
        lda #$11
        sta $D404,x
        rts
tone_off:
        lda #$10
        sta $D404,x
        rts

; Prints the text at XA: its place, then its letters up to a 0. CUR is then after it.
say:    sta PTR
        stx PTR+1
        ldy #0
        lda (PTR),y
        sta CUR
        iny
        lda (PTR),y
        sta CUR+1
        lda PTR
        clc
        adc #2
        sta PTR
        bcc print
        inc PTR+1
print:  ldy #0
.letter: lda (PTR),y
        beq .end
        sta (CUR),y
        iny
        bne .letter
.end:   tya
        clc
        adc CUR
        sta CUR
        bcc .done
        inc CUR+1
.done:  rts

; A 0 is GOOD.
verdict:
        cmp #0
        bne .fault
        lda #lo(t_good)
        ldx #hi(t_good)
        bra .print
.fault: lda #lo(t_fault)
        ldx #hi(t_fault)
.print: sta PTR
        stx PTR+1
        bra print

; A in hexadecimal at CUR.
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .number
        adc #'A'-'0'-11
.number: adc #'0'
        ldy #0
        sta (CUR),y
        inw CUR
        rts

irq:    pha
        lda $D019
        and #1
        beq .timer
        sta $D019
        inc FRAMES
.timer: lda $DC0D
        bpl .end
        inc TIMERS
.end:   pla
        rti

nmi:    pha
        lda $DD0D
        bmi .timer
        lda #1
        sta RESTORE
        pla
        rti
.timer: inc NMIS
        pla
        rti

; ---- tables ----
sample: db $00,$C7
rom_tests:                      ; $D030, the address's high byte, what is there
        db $08,$80,$38, $10,$A0,$3A, $20,$C0,$2C, $80,$E0,$3E, $00,$80,$11, $00,$C0,$11
rom_tests_end:
; command, count, source, target, then zeros that both revisions take alike
list_fill: db 3
        dw 16,$00A5
        db 0
        dw SCRATCH
        db 0,0,0,0
list_copy: db 0
        dw 8,SCRATCH+$20
        db 0
        dw SCRATCH+$30
        db 0,0,0,0
list_swap: db 2
        dw 1,SCRATCH+$30
        db 0
        dw SCRATCH
        db 0,0,0,0
list_down: db $10               ; the F018B takes the source downwards; the first F018 has a minterm there
        dw 2,SCRATCH+$21
        db 0
        dw SCRATCH+$40
        db 0,0,0,0
lists_first:                    ; an exclusive or, a fill, a copy to one place and a fill of three rows, in a chain
        db $65
        dw 1,SCRATCH+$22
        db 0
        dw SCRATCH+$28
        db 0,0,0
        db $07
        dw 4,$0011
        db 0
        dw SCRATCH+$50
        db 0,0,0
        db $04
        dw 4,SCRATCH+$20
        db 0
        dw SCRATCH+$58
        db $10,0,0
        db $03,2,3
        dw $0022
        db 0
        dw SCRATCH+$60
        db $20,6,0
lists_second:
        db $05
        dw 1,SCRATCH+$22
        db 0
        dw SCRATCH+$28
        db 0,$60,0,0
        db $07
        dw 4,$0011
        db 0
        dw SCRATCH+$50
        db 0,0,0,0
        db $04
        dw 4,SCRATCH+$20
        db 0
        dw SCRATCH+$58
        db 0,$08,0,0
        db $03,2,3
        dw $0022
        db 0
        dw SCRATCH+$60
        db 0,$04,6,0
dma_tests:                      ; a byte of SCRATCH and what it must be
        db $00,$01, $01,$A5, $0F,$A5, $10,$00, $30,$A5, $31,$02, $37,$08, $38,$00, $40,$02
        db $28,$06, $53,$11, $54,$00, $58,$04, $59,$00
        db $60,$22, $61,$22, $62,$00, $68,$22, $69,$22, $6A,$00, $70,$22, $71,$22, $72,$00, $78,$00
dma_tests_end:
list_expand0: db 0              ; a count of 0 is 64K
        dw 0,0
        db $00
        dw 0
        db $0C,0,0,0
list_expand1: db 0
        dw 0,0
        db $01
        dw 0
        db $0D,0,0,0
list_expandx: db 3
        dw 400,$0058
        db 0
        dw MATRIX40+200
        db $0C,0,0,0
list_blank: db 3
        dw 2048,$0020
        db 0
        dw SCREEN
        db 0,0,0,0
list_white: db 3
        dw 2048,$0001
        db 0
        dw $F800
        db 1,0,0,0
; a plane's 8K for the even and the odd field
planes320: db $44,$44,$66,$66,$88,$88,$AA,$AA
planes640: db $44,$44,$88,$88
drive:  db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F
; where each column's rows are shown: low bytes, then high ones
KEYS0   equ SCREEN+16*80+9
KEYS5   equ SCREEN+17*80+9
key_places:
        db lo(KEYS0),lo(KEYS0+9),lo(KEYS0+18),lo(KEYS0+27),lo(KEYS0+36)
        db lo(KEYS5),lo(KEYS5+9),lo(KEYS5+18),lo(KEYS5+27)
        db hi(KEYS0),hi(KEYS0+9),hi(KEYS0+18),hi(KEYS0+27),hi(KEYS0+36)
        db hi(KEYS5),hi(KEYS5+9),hi(KEYS5+18),hi(KEYS5+27)
; colours for BLINK REVERSE HIGHLIGHT UNDERLINE
attributes:
        ds 5,$11
        db $01
        ds 7,$21
        db $01
        ds 9,$41
        db $01
        ds 9,$81
attributes_end:
title40: db "VITRINE TEST ROM, COMMODORE 65, C64 MODE"
        db 0                    ; low byte of a text, high byte of it, its result: the low byte is at results-1
        db lo(t_low)
results: db hi(t_low),F_LOW,lo(t_bank0),hi(t_bank0),F_BANK0,lo(t_bank1),hi(t_bank1),F_BANK1
        db lo(t_cpu),hi(t_cpu),F_CPU,lo(t_map),hi(t_map),F_MAP,lo(t_roms),hi(t_roms),F_ROMS
        db lo(t_dma),hi(t_dma),F_DMA,lo(t_irq),hi(t_irq),F_IRQ,lo(t_nmi),hi(t_nmi),F_NMI
        db lo(t_right),hi(t_right),F_RIGHT,lo(t_left),hi(t_left),F_LEFT
        db lo(t_sprites),hi(t_sprites),F_SPRITE,lo(t_planes),hi(t_planes),F_PLANE,0,0

t_title: dw SCREEN
        db "VITRINE TEST ROM - COMMODORE 65"
        ds 49,' '
        db "ATTRIBUTES: BLINK REVERSE HIGHLIGHT UNDERLINE",0
t_low:  dw SCREEN+3*80
        db "PAGES 0 AND 1 ",0
t_bank0: dw SCREEN+3*80+22
        db "RAM BANK 0 ",0
t_bank1: dw SCREEN+3*80+41
        db "RAM BANK 1 ",0
t_cpu:  dw SCREEN+4*80
        db "PROCESSOR ",0
t_map:  dw SCREEN+4*80+22
        db "MAP ",0
t_roms: dw SCREEN+4*80+41
        db "ROMS AT $D030 ",0
t_expansion: dw SCREEN+5*80
        db "EXPANSION RAM, HEX K: ",0
t_dma:  dw SCREEN+6*80
        db "DMA ",0
t_first: dw SCREEN+6*80+22
        db "F018",0
t_second: dw SCREEN+6*80+22
        db "F018B",0
t_irq:  dw SCREEN+7*80
        db "CIA 1 IRQ ",0
t_nmi:  dw SCREEN+7*80+22
        db "CIA 2 NMI ",0
t_cycles: dw SCREEN+7*80+41
        db "1 MHZ CYCLES A FRAME ",0
t_right: dw SCREEN+8*80
        db "RIGHT SID ",0
t_left: dw SCREEN+8*80+22
        db "LEFT SID ",0
t_sprites: dw SCREEN+9*80
        db "SPRITES ",0
t_planes: dw SCREEN+9*80+22
        db "BITPLANES ",0
t_last: dw SCREEN+9*80+41
        db "LAST LINE 1",0
t_loops1: dw SCREEN+10*80
        db "LOOPS A FRAME: 1 MHZ ",0
t_loops3: dw SCREEN+10*80+27
        db "3.5 MHZ ",0
t_loops80: dw SCREEN+10*80+41
        db "80 COLUMNS ",0
t_keys: dw SCREEN+16*80
        db "KEYS 0-4 ",0
t_keys5: dw SCREEN+17*80
        db "KEYS 5-8 ",0
t_caps: dw SCREEN+18*80
        db "CAPS LOCK ",0
t_restore: dw SCREEN+18*80+13
        db "RESTORE ",0
t_done: dw SCREEN+20*80
        db "DONE",0
t_good: db "GOOD",0
t_fault: db "FAULT",0

        org $F000               ; further away than a branch of one byte
far:    lda #$99
        rts

        org $FFFA
        dw nmi,start,irq
        org $1FFFF              ; the last byte of the 128K
        db $FF
