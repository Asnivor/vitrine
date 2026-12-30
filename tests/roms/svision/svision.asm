; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Watara Supervision: 64K on the cartridge slot. Banks 0, 1 and 2 start with markers
; and bank 3 (the last 16K, always at C000h) holds this program. It fills the video RAM with all four greys, scrolls
; it in X then in Y, sounds channel 0, channel 1, the noise and a sample from bank 0, counts the vblank's NMI and the
; timer's IRQ, shows the eight buttons as boxes and in hex, switches the lower bank, and writes what passed to the RAM
; at 0200h. The top of the picture shows the counts and the sound channel.
        cpu 65c02

NMI_LO  equ $00
NMI_HI  equ $01
IRQ_LO  equ $02
IRQ_HI  equ $03
DMA_LO  equ $04
DMA_HI  equ $05
PHASE   equ $06
KEYMASK equ $07
SEEN    equ $08
FLAGS   equ $09
RESPTR  equ $0A
RESPTR_HI equ $0B
PTR     equ $0C
PTR_HI  equ $0D
HEXVAL  equ $0E
HEXVAL_HI equ $0F
HEXOUT  equ $10
HEXOUT_HI equ $11
TMP     equ $12
TMP2    equ $13
TROW    equ $14
TCOL    equ $16
ROW_OFF equ $17
VPTR    equ $18
VPTR_HI equ $19
GPTR    equ $1A
GPTR_HI equ $1B
TEXT_VROW equ $1C
TEXT_VROW_HI equ $1D
FILL_LINE equ $1F
KEYLAST equ $20
SHOWN   equ $21

KEYS    equ $2020
XSIZE   equ $2000
YSIZE equ $2001
XPOS    equ $2002
YPOS    equ $2003
TIMER_START equ $2023
TIMER_ACK equ $2024
SAMPLE_ACK equ $2025
BANK_REG equ $2026
IRQ_STATUS equ $2027
VRAM    equ $4000
TEXTBUF equ $0300
RESULT  equ $0200

; ---- bank 0: marker, and the sample the DMA channel plays ----
        org $0000
        db $11
        org $0100
sample:
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10
        db $01,$23,$45,$67,$89,$AB,$CD,$EF,$FE,$DC,$BA,$98,$76,$54,$32,$10

        org $4000
        db $22
        org $8000
        db $33

; ---- bank 3: marker, then the program ----
        org $C000
        db $44
start:
        sei
        cld
        ldx #$FF
        txs
        lda #0
        sta NMI_LO
        sta NMI_HI
        sta IRQ_LO
        sta IRQ_HI
        sta DMA_LO
        sta DMA_HI
        sta PHASE
        sta KEYMASK
        sta KEYLAST
        sta SHOWN
        sta SEEN
        sta FLAGS
        lda #$00
        sta RESPTR
        lda #$02
        sta RESPTR_HI
        ; the text buffer's template
        ldx #0
.copy:
        lda text_template,x
        sta TEXTBUF,x
        inx
        cpx #90
        bne .copy
        ; 160 by 160, no scroll yet
        lda #160
        sta XSIZE
        sta YSIZE
        lda #0
        sta XPOS
        sta YPOS
        ; display on, NMI, timer and sample interrupts, lower bank 0
        lda #$0F
        sta BANK_REG
        jsr banktest
        jsr fill_vram
        lda #lo(str_video)
        ldx #hi(str_video)
        jsr say_str
        lda #0
        sta KEYMASK
        jsr update_text_fields
        jsr drawalltext
        lda #64
        sta TIMER_START
        cli
main:
        jsr check_results
        jmp main

; ---- the bank markers: 00h, 22h, 33h, 44h, and bank 4 wraps to 0 on 64K ----
banktest:
        ldx #0
.bank:
        txa
        asl a
        asl a
        asl a
        asl a
        asl a
        ora #$0F
        sta BANK_REG
        lda $8000
        cmp markers,x
        bne .fail
        inx
        cpx #4
        bne .bank
        lda #$8F
        sta BANK_REG
        lda $8000
        cmp #$11
        bne .fail
        lda #$0F
        sta BANK_REG
        lda #lo(str_bank)
        ldx #hi(str_bank)
        jmp say_str
.fail:
        lda #$0F
        sta BANK_REG
        lda #lo(str_fault)
        ldx #hi(str_fault)
        jmp say_str

markers:
        db $11,$22,$33,$44

; ---- video RAM: lines 0-47 blank for the text, 48-159 a diagonal four-grey pattern ----
fill_vram:
        lda #$00
        sta PTR
        lda #$40
        sta PTR_HI
        ldx #9
        ldy #0
        lda #0
.clear:
        sta (PTR),y
        iny
        bne .clear
        inc PTR_HI
        dex
        bne .clear
        lda #$00
        sta PTR
        lda #$49
        sta PTR_HI
        lda #48
        sta FILL_LINE
.line:
        ldy #0
.col:
        tya
        clc
        adc FILL_LINE
        and #63
        tax
        lda pattern,x
        sta (PTR),y
        iny
        cpy #48
        bne .col
        lda PTR
        clc
        adc #48
        sta PTR
        bcc .nc
        inc PTR_HI
.nc:
        inc FILL_LINE
        lda FILL_LINE
        cmp #160
        bne .line
        rts

; ---- what passed, into the RAM at 0200h ----
check_results:
        lda FLAGS
        and #$04
        bne .keys
        lda NMI_LO
        cmp #10
        bcc .keys
        lda IRQ_LO
        ora IRQ_HI
        beq .keys
        lda #lo(str_timer)
        ldx #hi(str_timer)
        jsr say_str
        lda #lo(str_nmi)
        ldx #hi(str_nmi)
        jsr say_str
        lda FLAGS
        ora #$04
        sta FLAGS
.keys:
        lda FLAGS
        and #$10
        bne .snd
        lda SEEN
        cmp #$FF
        bne .snd
        lda #lo(str_keys)
        ldx #hi(str_keys)
        jsr say_str
        lda FLAGS
        ora #$10
        sta FLAGS
.snd:
        lda FLAGS
        and #$20
        bne .dma
        lda NMI_LO
        cmp #110
        bcc .dma
        lda #lo(str_snd)
        ldx #hi(str_snd)
        jsr say_str
        lda FLAGS
        ora #$20
        sta FLAGS
.dma:
        lda FLAGS
        and #$40
        bne .done
        lda DMA_LO
        ora DMA_HI
        beq .done
        lda #lo(str_dma)
        ldx #hi(str_dma)
        jsr say_str
        lda FLAGS
        ora #$40
        sta FLAGS
.done:
        rts

; ---- one frame's picture: scroll in X for 40 frames, then in Y for 40, then still ----
update_video:
        lda NMI_LO
        cmp #41
        bcc .horiz
        cmp #81
        bcc .vert
        lda #0
        sta XPOS
        sta YPOS
        rts
.horiz:
        sec
        sbc #1
        asl a
        asl a
        sta XPOS
        lda #0
        sta YPOS
        rts
.vert:
        sec
        sbc #41
        asl a
        sta YPOS
        lda #0
        sta XPOS
        rts

; ---- one sound channel at a time, in twenty-frame turns from frame 20 ----
update_sound:
        lda NMI_LO
        ldx #0
        cmp #20
        bcc .have
        ldx #1
        cmp #40
        bcc .have
        ldx #2
        cmp #60
        bcc .have
        ldx #3
        cmp #80
        bcc .have
        ldx #4
        cmp #100
        bcc .have
        ldx #5
.have:
        stx TMP
        txa
        cmp PHASE
        bne .changed
        jmp .label
.changed:
        sta PHASE
        cmp #1
        beq .ch0
        cmp #2
        beq .ch1
        cmp #3
        beq .noise
        cmp #4
        beq .dma
        lda #0
        sta $2012
        sta $2016
        sta $201C
        sta $202A
        jmp .label
.ch0:
        lda #$FA
        sta $2010
        lda #0
        sta $2011
        lda #$6A
        sta $2012
        lda #$FF
        sta $2013
        jmp .label
.ch1:
        lda #0
        sta $2012
        lda #$FA
        sta $2014
        lda #0
        sta $2015
        lda #$6A
        sta $2016
        lda #$FF
        sta $2017
        jmp .label
.noise:
        lda #0
        sta $2016
        lda #$0A
        sta $2028
        lda #$FF
        sta $2029
        lda #$1E
        sta $202A
        jmp .label
.dma:
        lda #0
        sta $202A
        lda #$00
        sta $2018
        lda #$81
        sta $2019
        lda #16
        sta $201A
        lda #$0C
        sta $201B
        lda #$80
        sta $201C
.label:
        lda PHASE
        asl a
        clc
        adc PHASE
        tax
        lda chlabels,x
        sta $034B
        lda chlabels+1,x
        sta $034C
        lda chlabels+2,x
        sta $034D
        rts

; ---- the keys: read 2020h (active low), remember every one seen ----
update_input:
        lda KEYS
        eor #$FF
        sta KEYMASK
        ora SEEN
        sta SEEN
        rts

; ---- the text buffer's changing fields ----
update_text_fields:
        lda NMI_LO
        sta HEXVAL
        lda NMI_HI
        sta HEXVAL_HI
        lda #$28
        sta HEXOUT
        lda #$03
        sta HEXOUT_HI
        jsr puthex4
        lda IRQ_LO
        sta HEXVAL
        lda IRQ_HI
        sta HEXVAL_HI
        lda #$31
        sta HEXOUT
        lda #$03
        sta HEXOUT_HI
        jsr puthex4
        lda KEYMASK
        lsr a
        lsr a
        lsr a
        lsr a
        jsr hexnib
        sta $033B
        lda KEYMASK
        and #$0F
        jsr hexnib
        sta $033C
        rts

; ---- append a string from ROM to the result buffer ----
say_str:
        sta PTR
        stx PTR_HI
.loop:
        ldy #0
        lda (PTR),y
        beq .end
        sta (RESPTR),y
        inc PTR
        bne .n1
        inc PTR_HI
.n1:
        inc RESPTR
        bne .loop
        inc RESPTR_HI
        jmp .loop
.end:
        lda #32
        sta (RESPTR),y
        inc RESPTR
        bne .done
        inc RESPTR_HI
.done:
        rts

; ---- hex digits ----
puthex4:
        ldy #0
        lda HEXVAL_HI
        pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr hexnib
        sta (HEXOUT),y
        iny
        pla
        and #$0F
        jsr hexnib
        sta (HEXOUT),y
        iny
        lda HEXVAL
        pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr hexnib
        sta (HEXOUT),y
        iny
        pla
        and #$0F
        jsr hexnib
        sta (HEXOUT),y
        iny
        tya
        clc
        adc HEXOUT
        sta HEXOUT
        bcc .done
        inc HEXOUT_HI
.done:
        rts

hexnib:
        cmp #10
        bcc .digit
        clc
        adc #55
        rts
.digit:
        clc
        adc #48
        rts

; ---- the text on the LCD: a row of 18 letters in 8x8 cells, shade 3 on shade 0 ----
drawalltext:
        ldx #0
.loop:
        txa
        pha
        jsr drawrow
        pla
        tax
        inx
        cpx #5
        bne .loop
        rts

; A = the row 0 to 4
drawrow:
        sta TROW
        sta TMP
        asl a
        clc
        adc TMP
        sta TMP
        lda #0
        sta TMP2
        ldx #7
.shift:
        asl TMP
        rol TMP2
        dex
        bne .shift
        lda TMP
        sta TEXT_VROW
        lda TMP2
        clc
        adc #$40
        sta TEXT_VROW_HI
        ldx TROW
        lda row_offsets,x
        sta ROW_OFF
        lda #0
        sta TCOL
.col:
        lda ROW_OFF
        clc
        adc TCOL
        tax
        lda TEXTBUF,x
        sec
        sbc #32
        sta TMP
        lda #0
        sta TMP2
        asl TMP
        rol TMP2
        asl TMP
        rol TMP2
        asl TMP
        rol TMP2
        lda #lo(glyphs)
        clc
        adc TMP
        sta GPTR
        lda #hi(glyphs)
        adc TMP2
        sta GPTR_HI
        lda TCOL
        asl a
        clc
        adc TEXT_VROW
        sta VPTR
        lda TEXT_VROW_HI
        adc #0
        sta VPTR_HI
        ldx #8
.gline:
        ldy #0
        lda (GPTR),y
        sta TMP
        lsr a
        lsr a
        lsr a
        lsr a
        tay
        lda nib2,y
        ldy #0
        sta (VPTR),y
        lda TMP
        and #$0F
        tay
        lda nib2,y
        ldy #1
        sta (VPTR),y
        inc GPTR
        bne .g1
        inc GPTR_HI
.g1:
        lda VPTR
        clc
        adc #48
        sta VPTR
        lda VPTR_HI
        adc #0
        sta VPTR_HI
        dex
        bne .gline
        inc TCOL
        lda TCOL
        cmp #18
        bne .col
        rts

; ---- eight boxes for the eight buttons (bits 0 to 7 of the key mask), lines 40 to 47 ----
drawkeys:
        lda #$80
        sta VPTR
        lda #$47
        sta VPTR_HI
        lda #0
        sta TMP
.line:
        ldx #0
.bit:
        txa
        asl a
        asl a
        tay
        lda pow2,x
        and KEYMASK
        beq .off
        lda #$FF
        bne .draw
.off:
        lda #$55
.draw:
        sta (VPTR),y
        iny
        sta (VPTR),y
        iny
        sta (VPTR),y
        inx
        cpx #8
        bne .bit
        lda VPTR
        clc
        adc #48
        sta VPTR
        bcc .nc
        inc VPTR_HI
.nc:
        inc TMP
        lda TMP
        cmp #8
        bne .line
        rts

; ---- the vblank: NMI ----
nmi:
        pha
        txa
        pha
        tya
        pha
        inc NMI_LO
        bne .n
        inc NMI_HI
.n:
        jsr update_video
        jsr update_sound
        jsr update_input
        jsr update_text_fields
        lda #2
        jsr drawrow
        lda KEYMASK
        cmp KEYLAST
        beq .keys_same
        sta KEYLAST
        lda #3
        jsr drawrow
.keys_same:
        lda PHASE
        cmp SHOWN
        beq .phase_same
        sta SHOWN
        lda #4
        jsr drawrow
.phase_same:
        jsr drawkeys
        pla
        tay
        pla
        tax
        pla
        rti

; ---- the timer's and the sample's interrupts ----
irq:
        pha
        txa
        pha
        tya
        pha
        lda IRQ_STATUS
        and #$01
        beq .no_timer
        inc IRQ_LO
        bne .tclear
        inc IRQ_HI
.tclear:
        lda TIMER_ACK
        lda #64
        sta TIMER_START
.no_timer:
        lda IRQ_STATUS
        and #$02
        beq .done
        inc DMA_LO
        bne .dclear
        inc DMA_HI
.dclear:
        lda SAMPLE_ACK
.done:
        pla
        tay
        pla
        tax
        pla
        rti

str_video: db "VIDEO OK",0
str_bank:  db "BANK OK",0
str_fault: db "FAULT",0
str_timer: db "TIMER OK",0
str_nmi:   db "NMI OK",0
str_keys:  db "KEYS OK",0
str_snd:   db "SND OK",0
str_dma:   db "DMA OK",0

text_template:
        db "WATARA SUPERVISION"
        db "VIDEO OK BANK OK  "
        db "NMI 0000 IRQ 0000 "
        db "KEYS 00           "
        db "CH:---            "

chlabels:
        db "---","CH0","CH1","NOI","DMA","---"

row_offsets:
        db 0,18,36,54,72

pow2:
        db 1,2,4,8,16,32,64,128

; a glyph row's four bits to four two-bit dots, shade 3 for a lit dot and 0 for a dark one
nib2:
        db $00,$C0,$30,$F0,$0C,$CC,$3C,$FC,$03,$C3,$33,$F3,$0F,$CF,$3F,$FF

pattern:
        db $00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00,$00
        db $55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55,$55
        db $AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA,$AA
        db $FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF,$FF

glyphs:
        font 8

        org $FFFA
        dw nmi, start, irq
