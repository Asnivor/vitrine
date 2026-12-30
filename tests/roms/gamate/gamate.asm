; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Gamate, in the place of its 4K BIOS (cart.asm is its card).
; It tests the 1K of RAM and its mirrors, the card's protection handshake, reads a banked card's fixed
; and switched banks, shows the four greys in a pattern that scrolls in x and y both ways, keeps a status bar in
; the window with the timer's interrupt count and the buttons, sounds each channel of the sound chip in turn, and
; writes its results as words into the RAM at 0280h. There is no picture interrupt on this machine: the ROM counts
; the timer's only.
        cpu 6502

Row         equ $10
Col         equ $11
RowBase     equ $12
Temp        equ $13
FontLo      equ $14
FontHi      equ $15
CharByte    equ $16
PtrLo       equ $17
PtrHi       equ $18
Index       equ $19
ByteVal     equ $1A
IrqCount    equ $20           ; two bytes
LastIrq     equ $22
Buttons     equ $23
LastBtn     equ $24
Seen        equ $25
LastSeen    equ $26
SoundTmr    equ $27
SoundCh     equ $28
AllShown    equ $29
RamFlag     equ $2A
CardFlag    equ $2B

ResultRam   equ $0280
ResultCard  equ $0290
ResultIrq   equ $02A0
ResultKeys  equ $02B0
ResultSeen  equ $02C0
ResultAll   equ $02D0
ResultSound equ $02E0

Sound       equ $4000
ButtonsPort equ $4400
Video       equ $5000
VramWrite   equ $5007
CardWrite   equ $C000
CardUpper   equ $A200
CardLower   equ $6100

        org $F000
reset:
        sei
        cld
        ldx #$FF
        txs
; ---- the 1K of RAM, both pages, then the mirrors every 400h ----
        ldx #0
.fill:
        txa
        eor #$A5
        sta $0000,x
        sta $0100,x
        sta $0200,x
        sta $0300,x
        inx
        bne .fill
        ldx #0
.check:
        txa
        eor #$A5
        cmp $0000,x
        bne .fail
        cmp $0100,x
        bne .fail
        cmp $0200,x
        bne .fail
        cmp $0300,x
        bne .fail
        inx
        bne .check
        lda #$3C
        sta $0010
        cmp $0410
        bne .fail
        cmp $0810
        bne .fail
        cmp $0C10
        bne .fail
        cmp $1010
        bne .fail
        cmp $1410
        bne .fail
        cmp $1810
        bne .fail
        cmp $1C10
        bne .fail
        lda #$C3
        sta $1C20
        lda $0020
        cmp #$C3
        bne .fail
        lda #1
        jmp .ramdone
.fail:
        lda #0
.ramdone:
        sta RamFlag
        ldx #$FF
        txs

; ---- the variables ----
        lda #0
        sta $00
        sta $01
        sta $04
        sta IrqCount
        sta IrqCount+1
        sta LastIrq
        sta Seen
        sta LastSeen
        sta SoundTmr
        sta SoundCh
        sta AllShown
        sta CardFlag
        lda #$FF
        sta Buttons
        sta LastBtn

; ---- the picture: window on, a four-tone pattern on rows 0..199 ----
        lda #$20
        sta Video+1
        lda #0
        sta Video+2
        sta Video+3
        sta Row
.pattern:
        lda Row
        lsr a
        lsr a
        lsr a
        and #$03
        tax
        lda Row
        sta Video+5
        lda #$00
        sta Video+4
        lda Plane0Tab,x
        ldy #32
.wp0:
        sta VramWrite
        dey
        bne .wp0
        lda Row
        sta Video+5
        lda #$80
        sta Video+4
        lda Plane1Tab,x
        ldy #32
.wp1:
        sta VramWrite
        dey
        bne .wp1
        inc Row
        lda Row
        cmp #200
        bne .pattern

; ---- the window's two lines cleared ----
        lda #$D0
        sta Row
.clear:
        lda Row
        sta Video+5
        lda #$00
        sta Video+4
        ldy #32
        lda #0
.c0:
        sta VramWrite
        dey
        bne .c0
        lda Row
        sta Video+5
        lda #$80
        sta Video+4
        ldy #32
        lda #0
.c1:
        sta VramWrite
        dey
        bne .c1
        inc Row
        lda Row
        cmp #$E0
        bne .clear

; ---- the words in the RAM ----
        ldx #0
.strings:
        lda RamOkText,x
        sta ResultRam,x
        lda CardNoText,x
        sta ResultCard,x
        lda IrqText,x
        sta ResultIrq,x
        lda KeysText,x
        sta ResultKeys,x
        lda SeenText,x
        sta ResultSeen,x
        lda SpacesText,x
        sta ResultAll,x
        lda SoundAText,x
        sta ResultSound,x
        inx
        cpx #16
        bne .strings
        lda RamFlag
        bne .ramgood
        ldx #0
.badram:
        lda RamBadText,x
        sta ResultRam,x
        inx
        cpx #16
        bne .badram
.ramgood:

; ---- the status bar's title and the button boxes ----
        lda #lo(TitleText)
        sta PtrLo
        lda #hi(TitleText)
        sta PtrHi
        ldx #0
        ldy #$D0
        jsr draw_string
        lda #lo(BtnText)
        sta PtrLo
        lda #hi(BtnText)
        sta PtrHi
        ldx #0
        ldy #$D8
        jsr draw_string
        jsr draw_buttons
        jsr draw_irq_count

; ---- the card ----
        jsr card_test
        sta CardFlag
        beq .cardno
        ldx #0
.goodcard:
        lda CardOkText,x
        sta ResultCard,x
        inx
        cpx #16
        bne .goodcard
        jmp .carddone
.cardno:
        ldx #0
.badcard:
        lda CardNoText,x
        sta ResultCard,x
        inx
        cpx #16
        bne .badcard
.carddone:

; ---- the sound chip: a note on channel A first ----
        lda #$80
        sta Sound+0
        lda #$01
        sta Sound+1
        lda #$40
        sta Sound+2
        lda #$01
        sta Sound+3
        lda #$00
        sta Sound+4
        lda #$02
        sta Sound+5
        lda #3
        sta Sound+6
        lda #0
        sta SoundCh
        jsr sound_select

        cli
main:
        lda ButtonsPort
        sta Buttons
        eor #$FF
        ora Seen
        sta Seen
        lda Buttons
        cmp LastBtn
        beq .keys_same
        sta LastBtn
        jsr update_keys
        jsr draw_buttons
.keys_same:
        lda Seen
        cmp LastSeen
        beq .seen_same
        sta LastSeen
        jsr update_seen
.seen_same:
        lda IrqCount
        cmp LastIrq
        beq .irq_same
        sta LastIrq
        jsr draw_irq_count
        jsr update_irq_text
.irq_same:
        jmp main

; ---- the timer's interrupt: scroll, sound, count ----
irq:
        pha
        txa
        pha
        tya
        pha
        inc IrqCount
        bne .nohigh
        inc IrqCount+1
.nohigh:
        lda IrqCount+1
        and #$03
        cmp #0
        bne .p1
        lda IrqCount
        sta Video+2
        lda #0
        sta Video+3
        jmp .sound
.p1:
        cmp #1
        bne .p2
        lda #0
        sta Video+2
        lda IrqCount
        lsr a
        sta Video+3
        jmp .sound
.p2:
        cmp #2
        bne .p3
        lda IrqCount
        eor #$FF
        sta Video+2
        lda #0
        sta Video+3
        jmp .sound
.p3:
        lda #0
        sta Video+2
        lda IrqCount
        eor #$FF
        lsr a
        and #$7F
        sta Video+3
.sound:
        inc SoundTmr
        lda SoundTmr
        cmp #64
        bne .out
        lda #0
        sta SoundTmr
        inc SoundCh
        lda SoundCh
        cmp #3
        bne .select
        lda #0
        sta SoundCh
.select:
        jsr sound_select
.out:
        pla
        tay
        pla
        tax
        pla
        rti

nmi:
        rti

; ---- the card: protection handshake, then the banks ----
card_test:
        lda $5A00                ; a 3 in the low two bits, the address's high byte in the rest
        cmp #$5B
        bne .bad
        ldx #0
.char:
        lda BitText,x
        sta $04
        ldy #9
.bits:
        asl $04
        rol a
        rol a
        rol a
        sta $6000
        dey
        bne .bits
        inx
        cpx #15
        bne .char
        lda #0
        sta $04
        ldx #8
.sig:
        lda $6000
        lsr a
        lsr a
        rol $04
        dex
        bne .sig
        lda $04
        cmp #$47
        bne .bad
        jsr card_banks
        beq .bad
        lda #1
        jmp .done
.bad:
        lda #0
.done:
        rts

; The fixed lower window and the four banks of the upper one.
card_banks:
        lda CardLower
        cmp #$33
        bne .bad
        lda CardUpper
        cmp #$11
        bne .bad
        lda #1
        sta CardWrite
        lda CardUpper
        cmp #$22
        bne .bad
        lda CardLower
        cmp #$33
        bne .bad
        lda #2
        sta CardWrite
        lda CardUpper
        cmp #$44
        bne .bad
        lda #3
        sta CardWrite
        lda CardUpper
        cmp #$88
        bne .bad
        lda #0
        sta CardWrite
        lda CardUpper
        cmp #$11
        bne .bad
        lda #1
        jmp .done
.bad:
        lda #0
.done:
        rts

; ---- sound: one channel at a time ----
sound_select:
        ldx SoundCh
        lda MixerTab,x
        sta Sound+7
        lda #0
        sta Sound+8
        sta Sound+9
        sta Sound+10
        lda #$0F
        sta Sound+8,x
        lda SoundLetters,x
        sta ResultSound+6
        rts

; ---- drawing ----
; A character into the window: A = character, X = column, Y = row base (0D0h or 0D8h).
draw_char:
        stx Col
        sty RowBase
        sec
        sbc #32
        pha
        lda #0
        sta FontHi
        pla
        asl a
        rol FontHi
        asl a
        rol FontHi
        asl a
        rol FontHi
        clc
        adc #lo(FontTable)
        sta FontLo
        lda FontHi
        adc #hi(FontTable)
        sta FontHi
        ldy #0
.row:
        tya
        clc
        adc RowBase
        sta Video+5
        lda Col
        sta Video+4
        lda (FontLo),y
        sta VramWrite
        tya
        clc
        adc RowBase
        sta Video+5
        lda Col
        ora #$80
        sta Video+4
        lda (FontLo),y
        sta VramWrite
        iny
        cpy #8
        bne .row
        rts

; A string at (PtrLo) into the window: X = starting column, Y = row base.
draw_string:
        stx Col
        sty RowBase
.next:
        ldy #0
        lda (PtrLo),y
        beq .done
        ldx Col
        ldy RowBase
        jsr draw_char
        inc Col
        inc PtrLo
        bne .next
        inc PtrHi
        jmp .next
.done:
        rts

; A byte as two hex digits: A = byte, X = column, Y = row base.
draw_hex_byte:
        stx Col
        sty RowBase
        sta Temp
        lsr a
        lsr a
        lsr a
        lsr a
        tax
        lda HexDigits,x
        ldx Col
        ldy RowBase
        jsr draw_char
        inc Col
        lda Temp
        and #$0F
        tax
        lda HexDigits,x
        ldx Col
        ldy RowBase
        jsr draw_char
        inc Col
        rts

draw_irq_count:
        lda IrqCount+1
        ldx #11
        ldy #$D0
        jsr draw_hex_byte
        lda IrqCount
        ldx #13
        ldy #$D0
        jsr draw_hex_byte
        rts

draw_buttons:
        lda Buttons
        eor #$FF
        sta Temp
        lda #0
        sta Index
.cell:
        ldy #0
.boxrow:
        lda Temp
        and #$01
        beq .hollow
        lda #$FF
        jmp .send
.hollow:
        lda BoxRows,y
.send:
        sta CharByte
        tya
        clc
        adc #$D8
        sta Video+5
        lda Index
        clc
        adc #12
        sta Video+4
        lda CharByte
        sta VramWrite
        tya
        clc
        adc #$D8
        sta Video+5
        lda Index
        clc
        adc #12
        ora #$80
        sta Video+4
        lda CharByte
        sta VramWrite
        iny
        cpy #8
        bne .boxrow
        lsr Temp
        inc Index
        lda Index
        cmp #8
        bne .cell
        rts

; ---- the words in the RAM ----
update_keys:
        lda Buttons
        eor #$FF
        pha
        lda #lo(ResultKeys+5)
        sta PtrLo
        lda #hi(ResultKeys+5)
        sta PtrHi
        pla
        jsr put_hex
        rts

update_seen:
        lda Seen
        pha
        lda #lo(ResultSeen+5)
        sta PtrLo
        lda #hi(ResultSeen+5)
        sta PtrHi
        pla
        jsr put_hex
        lda Seen
        cmp #$FF
        bne .done
        lda AllShown
        bne .done
        inc AllShown
        ldx #0
.copy:
        lda AllKeysText,x
        sta ResultAll,x
        inx
        cpx #16
        bne .copy
.done:
        rts

update_irq_text:
        lda #lo(ResultIrq+4)
        sta PtrLo
        lda #hi(ResultIrq+4)
        sta PtrHi
        lda IrqCount+1
        jsr put_hex
        lda PtrLo
        clc
        adc #2
        sta PtrLo
        lda PtrHi
        adc #0
        sta PtrHi
        lda IrqCount
        jsr put_hex
        rts

; Two hex digits of A at (PtrLo).
put_hex:
        sta Temp
        lsr a
        lsr a
        lsr a
        lsr a
        tax
        lda HexDigits,x
        ldy #0
        sta (PtrLo),y
        lda Temp
        and #$0F
        tax
        lda HexDigits,x
        ldy #1
        sta (PtrLo),y
        rts

; ---- the data ----
        align 256
FontTable:
        font 8

Plane0Tab:
        db $33, $CC, $33, $CC
Plane1Tab:
        db $0F, $0F, $F0, $F0
MixerTab:
        db $3E, $3D, $3B
SoundLetters:
        db "ABC"
HexDigits:
        db "0123456789ABCDEF"
BoxRows:
        db $00, $7E, $42, $42, $42, $42, $7E, $00

TitleText:
        db "GAMATE  IRQ ", 0
BtnText:
        db "BUTTONS", 0
BitText:
        db "BIT CORPORATION"
RamOkText:
        db "RAM OK          "
RamBadText:
        db "RAM BAD         "
CardOkText:
        db "CARD OK         "
CardNoText:
        db "CARD NO         "
IrqText:
        db "IRQ 0000        "
KeysText:
        db "KEYS 00         "
SeenText:
        db "SEEN 00         "
SpacesText:
        db "                "
AllKeysText:
        db "ALL KEYS        "
SoundAText:
        db "SOUND A         "

        org $FFFA
        dw nmi, reset, irq
