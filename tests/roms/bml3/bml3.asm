; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Hitachi Basic Master Level 3 Mark 5: 24K in the place of BASIC's three ROMs, with
; font.asm for the characters and mp1802.asm for the disk interface's ROM. First come pictures of dots, 320 and 640 in a
; line, and of blocks; then the words, interlaced if the switch says so:
;   row 0       the title
;   row 1       the first 1K of RAM, tested before there is a stack, the picture's 16K and the RAM up to the ROMs
;   row 2       the RAM under the three ROMs
;   row 3       words from the first two ROMs, and from the disk interface's if it is there
;   row 4       the disk controller: whether two of its registers keep what is written; the switches BASIC reads
;   row 5       loops counted in a field, by the timer's fast interrupt
;   row 6       the speaker: three tones
;   rows 8-10   the 96 numbers of the keyboard's counter, a 1 for each key that has interrupted; presses of BREAK
;   row 12      every colour, with ordinary and with reversed letters
;   row 13      characters drawn by the program, in eight colours
;   rows 15-21  all 256 characters
; The kanji ROM is not tested.
        cpu 6809
        include "../common/names6809.asm"
RAMSTART equ $0000
RAMEND  equ $0400
SCREEN  equ $0400
START   equ $0400
VIDEOEND equ $4400
FIRST   equ $A000
SECOND  equ $C000
DISK    equ $FF00
DISKCONTROL equ $FF04
PORT    equ $FFC0               ; which ROMs give way to RAM
PORTC   equ $FFC1
UPPER   equ $FFE8
STACK   equ $0400
VARIABLES equ 0
AWAY    equ $4800               ; a copy of the memory test, for when this ROM is switched off

        org FIRST
        db "FIRST ROM",0
        org SECOND
        db "  SECOND ROM  ",0

        org $E000               ; the disk interface's vectors come here too
        jmp start
        jmp firq
        jmp irq
        jmp nmi
none:   rti

; ---- copied to RAM: tests the RAM under this ROM ----
rest:   lda #$80
        sta PORT
        lda #1
        sta UPPER
        ldy #0
        ldx #DISK
        stx LIMIT
        ldx #$E000
        bsr ramtest
        clr UPPER
        clr PORT
        rts
        include "../common/text6809.asm"
        include "shared.asm"

start:  orcc #$50
        include "../common/ram6809.asm"
        lds #STACK
        clra
        tfr a,dp
        lda #7
        sta INK
        pshs y
        ldx #narrow
        jsr crtc
        clr PORTC
        lda #$FF
        sta PORT
        lda #4
        sta PORTC
        clr PORT
        ldy #0
        ldx #VIDEOEND
        stx LIMIT
        ldx #SCREEN
        jsr ramtest
        ldx #FIRST
        stx LIMIT
        ldx #VIDEOEND
        jsr ramtest
        pshs y

; ---- dots ----
        clr FIELDOFF
        andcc #$BF
        clr MODE
        ldx #SCREEN
        lda #$81
.dots:  tfr x,d
        lsrb
        lsrb
        andb #7                 ; the colour changes every four bytes
        orb #$10
        stb COLOUR
        tfr x,d
        mul
        eorb #$5A
        stb ,x+
        cmpx #VIDEOEND
        bne .dots
        lda #16
        jsr hold
        ldx #wide
        jsr crtc
        lda #$80
        sta MODE
        lda #16
        jsr hold
        ldx #narrow
        jsr crtc
        lda #$41                ; blocks, on blue
        sta MODE
        lda #16
        jsr hold

; ---- words ----
        lda #$87
        sta COLOUR
        lda #' '
        ldx #SCREEN
.clear: sta ,x+
        cmpx #SCREEN+25*COLUMNS
        bne .clear
        lda #$40
        sta MODE
        clra
        ldx #t_title
        jsr line
        lda #1
        ldx #t_ram
        jsr line
        puls x
        puls y
        pshs x
        jsr verdict
        ldx #t_video
        jsr print
        puls y
        jsr verdict

        lda #2
        ldx #t_under
        jsr line
        lda #$40
        sta PORT
        ldy #0
        ldx #SECOND
        stx LIMIT
        ldx #FIRST
        jsr ramtest
        clr PORT
        jsr verdict
        lda #' '
        jsr put
        lda #$88
        sta PORT
        ldy #0
        ldx #$E000
        stx LIMIT
        ldx #SECOND
        jsr ramtest
        clr PORT
        jsr verdict
        lda #' '
        jsr put
        ldx #rest               ; this ROM
        ldu #AWAY
.copy:  lda ,x+
        sta ,u+
        cmpx #ramtestend
        bne .copy
        orcc #$50
        jsr AWAY
        andcc #$BF
        jsr verdict

        lda #3
        ldx #FIRST
        jsr line
        ldx #SECOND
        jsr print
        ldx #$F800
        jsr print

        lda #4
        ldx #t_disk
        jsr line
        lda #$40                ; the controller doesn't interrupt
        sta DISKCONTROL
        ldd #$5A33
        std DISK+1
        ldy #0
        cmpd DISK+1
        beq .there
        ldx #t_none
        jsr print
        bra .fitted
.there: ldd #$A5CC
        std DISK+1
        cmpd DISK+1
        beq .kept
        leay 1,y
.kept:  jsr verdict
.fitted: ldx #t_blank
        jsr print
        ldx #t_switches
        jsr print
        lda SWITCHES
        jsr hex

        lda #5
        ldx #t_loops
        jsr line
        jsr count
        lda #6
        ldx #t_sound
        jsr line
        ldx #t_speaker
        jsr print
        jsr tones

        lda #12
        jsr colours
        ldx #FIRST
        jsr patterns
        lda #13
        ldx #t_nothing
        jsr line
        lda #$20
        sta INK
        lda #COLUMNS
.drawn: jsr put
        deca
        bne .drawn
        lda #7
        sta INK
        lda #15
        jsr everything
        lda SWITCHES
        bita #2
        beq .fields
        lda #8                  ; characters of 16 lines
        sta TALL
        ldx #narrow2
        jsr crtc
.fields: lda #23
        ldx #t_done
        jsr line
        lda #$C0                ; keys and BREAK interrupt
        sta KEYS
        andcc #$AF
.look:  lda #8
        jsr keys
        bra .look

t_title: db "VITRINE TEST ROM - LEVEL 3 MARK 5",0
t_ram:  db "RAM ",0
t_video: db "  PICTURE AND THE REST ",0
t_under: db "UNDER THE ROMS ",0
t_disk: db "DISK CONTROLLER ",0
t_none: db "NONE",0
t_blank: db "  ",0

        org $F800
        db "NO DISK ROM",0
        org $FFF0
        dwbe none,none,none,firq,irq,none,nmi,start
