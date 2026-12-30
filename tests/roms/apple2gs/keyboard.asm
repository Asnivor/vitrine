; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own program for the keyboard microcontroller of the Apple IIGS, a 740 (a 6502 and more) at 895 kHz: 1K, over and over. It
; lets the 65816 go, asks the keyboard and the mouse on the Apple Desktop Bus what is new and hands it over by the GLU's
; registers, resets the 65816 for Control and Reset, and answers each command with every bit turned round.
        cpu 6502
GLU     equ $E0                 ; the GLU's data, and then the directions
SELECT  equ $E4                 ; which of its registers (bits 0-2), bit 4 low to reach it, 5: no reset; 7 is the bus
OUT     equ $E8                 ; bit 3 pulls the bus low, 4 and 5 are Option and Open Apple
KEYDATA equ 0
COMMAND equ 1
MOUSEX  equ 2
MOUSEY  equ 3
FLAGS   equ 4
ANYKEY  equ 5
MODIFIERS equ 6
DATA    equ 7
first   equ $00                 ; what a device said
second  equ $01
high    equ $02                 ; what OUT is, and with the bus pulled low
low     equ $03
held    equ $04                 ; how the modifiers are
code    equ $05
        org $1C00
start:  sei
        cld
        ldx #$5F
        txs
        lda #0
        sta high
        sta held
        sta GLU+1
        sta OUT
        lda #8
        sta low
        lda #$38
        sta OUT+1
        lda #$30                ; and the 65816 goes
        sta SELECT
        lda #$3F
        sta SELECT+1

main:   lda #$2C                ; the keyboard's register 0
        jsr talk
        bcc .mouse
        lda first
        jsr key
        lda second
        cmp #$FF
        beq .mouse
        jsr key
.mouse: lda #$3C
        jsr talk
        bcc .command
        lda first
        ldx #MOUSEY
        jsr put
        lda second
        ldx #MOUSEX
        jsr put
.command:
        ldx #FLAGS
        jsr get
        and #$40
        beq main
        ldx #COMMAND
        jsr get
        eor #$FF
        ldx #DATA
        jsr put
        jmp main

; A to the GLU's register X, and from it
put:    ldy #$FF
        sty GLU+1
        sta GLU
        txa
        ora #$20
        sta SELECT
        lda #$30
        sta SELECT
        lda #0
        sta GLU+1
        rts
get:    txa
        ora #$20
        sta SELECT
        ldy GLU
        lda #$30
        sta SELECT
        tya
        rts

; ---- the bus: a command, and two bytes with C set if there is an answer ----
talk:   ldx low
        stx OUT
        ldy #140                ; attention: 800 us
.attention:
        nop
        dey
        bne .attention
        ldx high
        stx OUT
        ldx #11                 ; sync: 65
.sync:  dex
        bne .sync
        ldy #8
.bit:   ldx low                 ; 35 low for a one, 65 for a zero
        stx OUT
        ldx #4
.short: dex
        bne .short
        asl a
        bcc .zero
        ldx high
        stx OUT
        ldx #9
        bne .rest
.zero:  ldx #6
.long:  dex
        bne .long
        ldx high
        stx OUT
        ldx #3
.rest:  dex
        bne .rest
        dey
        bne .bit
        ldx low
        stx OUT
        ldx #11
.stop:  dex
        bne .stop
        ldx high
        stx OUT
.free:  bit SELECT              ; another device may hold it, to be asked
        bpl .free
        ldy #17                 ; a start bit and the sixteen
.next:  ldx #60
.wait:  bit SELECT
        bpl .fell
        dex
        bne .wait
        clc                     ; nobody
        rts
.fell:  ldx #6
.middle:
        dex
        bne .middle
        lda SELECT              ; high already: a one
        asl a
        rol second
        rol first
.rise:  bit SELECT
        bpl .rise
        dey
        bne .next
        ldx #60                 ; past the stop bit
.end:   dex
        bne .end
        sec
        rts

; ---- a key's code in A, bit 7 when it comes up ----
key:    cmp #$FF
        beq .done
        cmp #$7F                ; Reset
        bne .code
        lda held
        and #2
        beq .done
        lda #$10
        sta SELECT
        ldy #0
.hold:  ldx #0
.inner: dex
        bne .inner
        dey
        bne .hold
        lda #$30
        sta SELECT
.done:  rts
.code:  sta code
        and #$7F
        ldx #.last-.which-1
.look:  cmp .which,x
        beq .modifier
        dex
        bpl .look
        tax
        lda #0
        bit code
        bmi .up
        lda keys,x
        ldx #KEYDATA
        jsr put
        lda #$80
.up:    ldx #ANYKEY
        jmp put
.modifier:
        lda .bits,x
        bit code
        bmi .off
        ora held
        bne .set
.off:   eor #$FF
        and held
.set:   sta held
        ldx #MODIFIERS
        jsr put
        lda held                ; the last two are the buttons of the game port as well
        lsr a
        lsr a
        pha
        and #$20
        sta high
        pla
        and #$10
        ora high
        sta high
        sta OUT
        ora #8
        sta low
        rts
.which: db $38,$36,$39,$3A,$37
.last:
.bits:  db 1,2,4,$40,$80

; The characters of the codes
keys:   db "ASDFHGZXCV",0,"BQWERYT123465=97-80]OU[IP",13,"LJ'K;"
        db $5C,",/NM.",9," `",8,0,27
        ds keys+$3B-$,0
        db 8,21,10,11
        ds keys+$41-$,0
        db ".",0,"*",0,"+",0,24,0,0,0,"/",13,0,"-",0,0,"=01234567",0,"89"
        ds keys+$80-$,0
        org $1FF4
        dw start,start,start,start,start,start
