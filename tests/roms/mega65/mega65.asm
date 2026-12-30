; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the MEGA65: 128K in the place of the ROM that the hypervisor loads to $20000-$3FFFF. An
; address here is one in the ROM's first 64K, so the program stands at $E000, where the C64's KERNAL is after a reset.
; It tests, in this order:
;   - the DMA controller's enhanced lists: a fill of the screen, one of the colour RAM at $FF80000, a copy to the
;     attic RAM at $8000000 and back
;   - the 45GS02: Q (NEG NEG), flat pointers (NOP), MAP with a megabyte
;   - the arithmetic unit, the hypervisor's getversion, and the ROM's write protection with the calls that lift it
;   - how many times a loop runs in a frame at 40 MHz and at 1 MHz, and the VIC-II's last raster line
;   - two sprites, one over the text and one of two-bit dots over the first, and what they hit
;   - two bitplanes of 640 dots, shown for 25 frames
; and writes what it found in 80 columns, each result GOOD or FAULT. Then, for as long as it runs, it shows the
; keyboard's nine columns as $D613 gives them (1 = pressed, each key kept once it has been seen) and the last
; character typed at $D610, with all four SIDs sounding.
; The screen holds ASCII, and our letters stand at their ASCII places in the character set.
        cpu 65ce02

; ---- variables ----
PTR     equ $02
CUR     equ $04                 ; where print writes
LINE    equ $06                 ; the start of its line
FAR     equ $08                 ; a pointer of four bytes
COUNT   equ $0C
LAST    equ $0E
COLUMN  equ $0F
FAULT   equ $10                 ; the result being worked out: 0 is good
SEEN    equ $20                 ; nine bytes: keys seen, a column each

SCREEN  equ $0800
SCRATCH equ $1800
WINDOW  equ $4000               ; MAP's block 2, through which the attic is seen
SHAPES  equ $1000               ; two sprites' pictures
POINTERS equ $0FF8              ; the sprites' pointers, at the end of the screen's 2K

        org $0000               ; the ROM's first byte, which the protection test tries to change
        db $20

        org $D000               ; the C64's character set, which the hypervisor copies for the VIC-IV
        ds 256,$00
        include "../common/font.asm"

        org $E000
start:  sei
        cld
        ldx #$FF
        txs
        lda #$47                ; the MEGA65's own registers
        sta $D02F
        lda #$53
        sta $D02F
        lda #$00                ; no ROM in the map but this one's KERNAL part, and the characters from the VIC-IV's 4K
        sta $D030
        lda #65                 ; 40 MHz whatever the VIC says
        sta $00
        lda #6
        sta $D020
        sta $D021
        lda #0
        ldx #8
.seen:  sta SEEN,x
        dex
        bpl .seen

; ---- the DMA controller: the screen cleared, the colours white ----
        lda #hi(list_clear)
        sta $D701
        lda #$02                ; the list is in the ROM, at $2xxxx
        sta $D702
        lda #lo(list_clear)
        sta $D705
        lda #lo(SCREEN)
        sta CUR
        sta LINE
        lda #hi(SCREEN)
        sta CUR+1
        sta LINE+1
        lda #lo(t_title)
        ldx #hi(t_title)
        jsr print
        jsr newline
        jsr newline

        lda #0
        sta FAULT
        lda SCREEN+1999
        cmp #' '
        beq .filled
        inc FAULT
.filled: lda $D800              ; the colour RAM's first byte, as the I/O area shows it
        cmp #1
        beq .white
        inc FAULT
.white: ldx #7                  ; eight bytes to the attic and back
.put:   txa
        eor #$A5
        sta SCRATCH,x
        lda #0
        sta SCRATCH+$20,x
        dex
        bpl .put
        lda #hi(list_attic)
        sta $D701
        lda #$02
        sta $D702
        lda #lo(list_attic)
        sta $D705
        ldx #7
.back:  lda SCRATCH,x
        cmp SCRATCH+$20,x
        beq .same
        inc FAULT
.same:  dex
        bpl .back
        lda #lo(t_dma)
        ldx #hi(t_dma)
        jsr result

; ---- Q: $12345678 twice is $2468ACF0 ----
        lda #0
        sta FAULT
        ldx #3
.value: lda q_value,x
        sta SCRATCH,x
        dex
        bpl .value
        neg
        neg
        lda SCRATCH             ; LDQ
        clc
        neg
        neg
        adc SCRATCH             ; ADCQ
        neg
        neg
        sta SCRATCH+4           ; STQ
        ldx #3
.sum:   lda SCRATCH+4,x
        cmp double,x
        beq .right
        inc FAULT
.right: dex
        bpl .sum
        lda #lo(t_q)
        ldx #hi(t_q)
        jsr result

; ---- a flat pointer: the attic RAM at $8000100, which the DMA's copy left alone ----
        lda #0
        sta FAULT
        sta FAR
        sta FAR+2
        lda #$01
        sta FAR+1
        lda #$08
        sta FAR+3
        ldz #0
        lda #$5A
        eom
        sta (FAR),z
        lda #0
        eom
        lda (FAR),z
        cmp #$5A
        beq .flat
        inc FAULT
.flat:  lda #lo(t_flat)
        ldx #hi(t_flat)
        jsr result

; ---- MAP: megabyte $80 for the lower half, then block 2 at $8000000 ----
        lda #0
        sta FAULT
        lda #$80
        ldx #$0F
        ldy #0
        ldz #0
        map
        lda #$C0                ; $FC000 and $4000 make $100000: the megabyte's first byte
        ldx #$4F
        map
        eom
        lda WINDOW+$100
        cmp #$5A
        beq .mapped
        inc FAULT
.mapped: lda #0
        ldx #$0F
        map
        lda #0
        tax
        map
        eom
        lda #lo(t_map)
        ldx #hi(t_map)
        jsr result

; ---- the arithmetic unit: $1234 times $5678 is $06260060 ----
        lda #0
        sta FAULT
        ldx #7
.factors: lda factors,x
        sta $D770,x
        dex
        bpl .factors
        ldx #3
.product: lda $D778,x
        cmp product,x
        beq .equal
        inc FAULT
.equal: dex
        bpl .product
        lda #lo(t_maths)
        ldx #hi(t_maths)
        jsr result

; ---- the hypervisor: its version, with the carry set ----
        lda #0
        sta FAULT
        clc
        lda #$00
        sta $D640
        clv
        bcs .answered
        inc FAULT
.answered:
        lda #lo(t_hyppo)
        ldx #hi(t_hyppo)
        jsr result

; ---- the ROM: read only, until the hypervisor is asked ----
        lda #0
        sta FAULT
        sta FAR
        sta FAR+1
        sta FAR+3
        lda #$02
        sta FAR+2               ; $0020000
        ldz #0
        lda #$A5
        eom
        sta (FAR),z
        eom
        lda (FAR),z
        cmp #$20
        beq .kept
        inc FAULT
.kept:  lda #$02                ; ROM write enable
        sta $D641
        clv
        lda #$A5
        eom
        sta (FAR),z
        eom
        lda (FAR),z
        cmp #$A5
        beq .written
        inc FAULT
.written: lda #$00              ; and protected again
        sta $D641
        clv
        lda #$70                ; the older call turns it round: writable, which A's bit 2 says, and protected again
        sta $D640
        clv
        and #$04
        beq .open
        inc FAULT
.open:  lda #$5A
        eom
        sta (FAR),z
        lda #$70
        sta $D640
        clv
        and #$04
        bne .shut
        inc FAULT
.shut:  lda #$A5
        eom
        sta (FAR),z
        eom
        lda (FAR),z
        cmp #$5A
        beq .turned
        inc FAULT
.turned:
        lda #lo(t_rom)
        ldx #hi(t_rom)
        jsr result
        jsr newline

; ---- time: loops in a frame at 40 MHz and at 1 MHz, and the last raster line ----
        lda #lo(t_loops)
        ldx #hi(t_loops)
        jsr print
        jsr measure
        jsr number
        lda #64                 ; the speed that the VIC's bits ask for: neither FAST nor VFAST
        sta $00
        lda #$80
        sta $D031
        lda #$00
        sta $D054
        jsr measure
        lda #65
        sta $00
        lda #$E0
        sta $D031
        lda #lo(t_slow)
        ldx #hi(t_slow)
        jsr print
        jsr number
        lda #lo(t_last)
        ldx #hi(t_last)
        jsr print
        jsr frame
.upper: bit $D011               ; into the lines past 255
        bpl .upper
        lda #0
        sta LAST
.line:  lda $D012
        cmp LAST
        bcc .wrapped
        sta LAST
        bra .line
.wrapped: lda LAST
        jsr hex

; ---- sprites: 0 over the title, 1 with two-bit dots over 0; then both where nothing is ----
        lda #0
        sta FAULT
        ldx #63
.shape: lda #$FF
        sta SHAPES,x
        lda #$AA                ; every pair "10": the sprite's own colour
        sta SHAPES+64,x
        dex
        bpl .shape
        lda #lo(SHAPES/64)
        sta POINTERS
        lda #lo(SHAPES/64+1)
        sta POINTERS+1
        lda #100
        sta $D000
        lda #104
        sta $D002
        lda #50
        sta $D001
        lda #54
        sta $D003
        lda #7
        sta $D027
        lda #5
        sta $D028
        lda #2
        sta $D01C
        lda #3
        sta $D015
        jsr frame
        lda $D01E               ; what was hit before both were in place
        lda $D01F
        jsr frame
        jsr frame
        lda $D01E
        cmp #3
        beq .met
        inc FAULT
.met:   lda $D01F
        and #1
        bne .touched
        inc FAULT
.touched: lda #150
        sta $D001
        lda #154
        sta $D003
        lda #lo(t_sprites)
        ldx #hi(t_sprites)
        jsr result
        jsr newline

; ---- two bitplanes of 640 dots: stripes of four colours, for 25 frames ----
        lda #hi(list_planes)
        sta $D701
        lda #$02
        sta $D702
        lda #lo(list_planes)
        sta $D705
        lda #$D0                ; the planes in the first 128K
        sta $D07C
        lda #$04                ; plane 0 at $4000, plane 2 at $8000
        sta $D033
        lda #$08
        sta $D035
        lda #$05
        sta $D032
        lda #$00
        sta $D03B
        lda #$F0
        sta $D031
        ldx #25
.shown: phx
        jsr frame
        plx
        dex
        bne .shown
        lda #$E0
        sta $D031

; ---- four SIDs, a note each ----
        ldx #3
.sids:  ldy sid_at,x
        lda #$0F
        sta $D418,y
        lda sid_note,x
        sta $D401,y
        lda #$00
        sta $D400,y
        sta $D405,y
        lda #$F0
        sta $D406,y
        lda #$11
        sta $D404,y
        dex
        bpl .sids

        lda #lo(t_done)
        ldx #hi(t_done)
        jsr print
        jsr newline
        lda #lo(t_keys)
        ldx #hi(t_keys)
        jsr print

; ---- the keyboard, a frame at a time ----
keys:   jsr frame
        lda #lo(SCREEN+5*80+5)
        sta CUR
        lda #hi(SCREEN+5*80+5)
        sta CUR+1
        ldx #0
.column: stx $D614
        stx COLUMN
        lda $D613
        eor #$FF
        ora SEEN,x
        sta SEEN,x
        jsr hex
        inw CUR
        ldx COLUMN
        inx
        cpx #9
        bne .column
        lda $D610               ; a character typed: shown, and taken off the queue
        beq keys
        sta SCREEN+5*80+40
        sta $D610
        bra keys

; ---- routines ----

; The text at X:A, to CUR.
print:  sta PTR
        stx PTR+1
        ldy #0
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

newline: lda LINE
        clc
        adc #80
        sta LINE
        sta CUR
        lda LINE+1
        adc #0
        sta LINE+1
        sta CUR+1
        rts

; The text at X:A, then GOOD if FAULT is 0.
result: jsr print
        lda FAULT
        bne .fault
        lda #lo(t_good)
        ldx #hi(t_good)
        bra print
.fault: lda #lo(t_fault)        ; in two pieces, so that the word is nowhere in the ROM itself
        ldx #hi(t_fault)
        jsr print
        lda #lo(t_fault_end)
        ldx #hi(t_fault_end)
        bra print

; COUNT in hexadecimal.
number: lda COUNT+1
        jsr hex
        lda COUNT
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

; Waits for a frame to begin: the raster's ninth bit going from 1 to 0.
frame:  bit $D011
        bpl frame
.low:   bit $D011
        bmi .low
        rts

; Counts the turns of a loop over one frame.
measure: jsr frame
        lda #0
        sta COUNT
        sta COUNT+1
.first: inw COUNT
        bit $D011
        bpl .first
.second: inw COUNT
        bit $D011
        bmi .second
        rts

; ---- tables ----
q_value: db $78,$56,$34,$12
double: db $F0,$AC,$68,$24
factors: db $34,$12,0,0, $78,$56,0,0
product: db $60,$00,$26,$06
sid_at: db $00,$20,$40,$60
sid_note: db $1C,$24,$2B,$39

; The screen filled with spaces, then the colour RAM at $FF80000 with white.
list_clear:
        db $0B,$00              ; twelve bytes a job; no more options
        db $07                  ; fill, and another job follows
        dw 2000,' '
        db 0
        dw SCREEN
        db 0
        db 0
        dw 0
        db $81,$FF,$00          ; the target's megabyte
        db $03                  ; fill
        dw 2000,1
        db 0
        dw $0000
        db $08
        db 0
        dw 0
; 16000 bytes of plane 0 and of plane 2.
list_planes:
        db $0B,$00
        db $07
        dw 16000,$F0
        db 0
        dw $4000
        db 0
        db 0
        dw 0
        db $00
        db $03
        dw 16000,$CC
        db 0
        dw $8000
        db 0
        db 0
        dw 0
; Eight bytes to the attic RAM at $8000000, and from there to SCRATCH+$20.
list_attic:
        db $0B,$81,$80,$00
        db $04                  ; copy, and another job follows
        dw 8,SCRATCH
        db 0
        dw $0000
        db 0
        db 0
        dw 0
        db $80,$80,$81,$00,$00  ; the source's megabyte, and the target's back to 0
        db $00                  ; copy
        dw 8,$0000
        db 0
        dw SCRATCH+$20
        db 0
        db 0
        dw 0

t_title: db "VITRINE TEST ROM - MEGA65",0
t_dma:  db "DMA ",0
t_q:    db "Q ",0
t_flat: db "FLAT ",0
t_map:  db "MAP ",0
t_maths: db "MATHS ",0
t_hyppo: db "HYPPO ",0
t_rom:  db "ROM ",0
t_good: db "GOOD   ",0
t_fault: db "FAUL",0
t_fault_end: db "T  ",0
t_loops: db "LOOPS A FRAME AT 40 MHZ ",0
t_slow: db " AT 1 MHZ ",0
t_last: db "  LAST LINE ",0
t_sprites: db "  SPRITES ",0
t_done: db "DONE",0
t_keys: db "KEYS",0

irq:
nmi:    rti

        org $FFFA
        dw nmi,start,irq
        org $1FFFF              ; the last byte of the 128K
        db $FF
