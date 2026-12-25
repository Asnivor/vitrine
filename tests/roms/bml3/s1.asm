; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Hitachi S1: the 64K from E0000 of its megabyte, in the place of its three ROMs, with
; font.asm for the characters. Only the last 4K of the processor's addresses are ROM at the start, and the 4K before
; them RAM, so the program is in those and keeps its variables in these. The planes of dots come first, 640 and 320 in a
; line, and 80 characters in a row over them; then the words:
;   row 0       the title
;   row 1       the 64K of RAM, of which 4K are tested before there is a stack, and that it is seen again at F0000
;   row 2       the three planes; writing them through the kept bytes; the 32K of RAM from B4000
;   row 3       words from the two halves of the ROM, through the mapper
;   row 4       loops counted in a field at 1 MHz and at 2, by the timer's fast interrupt
;   row 5       the speaker, then the AY-3-8910's voices, noise and envelope, and a register read back
;   row 6       the two sticks, 1 = closed, each contact kept once it has been seen; the switches BASIC reads
;   rows 8-10   the 96 numbers of the keyboard's counter, a 1 for each key that has interrupted; presses of BREAK
;   row 12      every colour, with ordinary and with reversed letters
;   row 13      characters drawn by the program, in eight colours
;   rows 15-21  all 256 characters
;   row 23      dots under the last word, in the darker colours
        cpu 6809
        include "../common/names6809.asm"
RAMSTART equ $E000
RAMEND  equ $F000
VARIABLES equ $E000
STACK   equ $F000
SCREEN  equ $1000               ; BC000, by the mapper
START   equ 0
WINDOW  equ $8000               ; 16K for whatever is being tested
DRAWN   equ $6000               ; BD000
MAP     equ $FE00
HOW     equ $FE20               ; writing dots: bit 7, by a mask in the colour of the lowest three
PLANES  equ $FE21               ; the planes a write reaches; bit 3, through the kept bytes
SHOWN   equ $FE23
DOTMODE equ $FE24
PALETTE equ $FE28
STICKS  equ $FE40
STICKSC equ $FE41
MUSIC   equ $FFE4
MUSICREG equ $FFE5
SPEED   equ $FFEB

PAGE    equ $93
STICK1  equ $94
STICK2  equ $95
CELL    equ $96

        org $0000
        db "FIRST ROM",0
        org $8000
        db "  SECOND ROM",0

        org $F000
        include "../common/text6809.asm"
        include "shared.asm"

start:  orcc #$50
        lda #2
        sta SPEED
        include "../common/ram6809.asm"
        lds #STACK
        lda #hi(VARIABLES)
        tfr a,dp
        lda #7
        sta INK
        ldx #wide
        jsr crtc

; ---- the RAM, 4K at a time ----
        ldd #WINDOW+$1000
        std LIMIT
        lda #$80
.page:  cmpa #$84               ; the one the variables are in
        beq .next
        sta PAGE
        sta MAP+8
        ldx #WINDOW
        jsr ramtest
        lda PAGE
.next:  inca
        cmpa #$90
        bne .page
        pshs y
        ldy #0
        ldd #$81F1
        std MAP+8
        lda #$A7
        sta WINDOW+$123
        cmpa WINDOW+$1123
        beq .same
        leay 1,y
.same:  coma
        sta WINDOW+$1123
        cmpa WINDOW+$123
        beq .same2
        leay 1,y
.same2: pshs y

; ---- the planes, 16K each ----
        ldy #0
        ldd #$B0B1
        std MAP+8
        ldd #$B2B3
        std MAP+10
        ldd #WINDOW+$4000
        std LIMIT
        lda #4
.plane: sta PLANES
        pshs a
        ldx #WINDOW
        jsr ramtest
        puls a
        lsra
        bne .plane
        lda #1                  ; each has a byte of its own at an address
        ldb #$11
.own:   sta PLANES
        stb WINDOW
        aslb
        asla
        cmpa #8
        bne .own
        lda #7                  ; read together, they are put together
        sta PLANES
        lda WINDOW
        cmpa #$77
        beq .one
        leay 1,y
.one:   lda #2
        sta PLANES
        lda WINDOW
        cmpa #$22
        beq .two
        leay 1,y
.two:   pshs y

        ldy #0                  ; F0 as a mask, in the colour of the first and the third plane
        lda #$0F
        sta PLANES
        lda #$85
        sta HOW
        lda WINDOW
        lda #$F0
        sta WINDOW
        clr HOW                 ; and the three bytes to the next address
        lda WINDOW
        sta WINDOW+1
        lda #1
        ldx #t_masked
.masked: sta PLANES
        ldb WINDOW
        cmpb ,x
        beq .right
        leay 1,y
.right: ldb WINDOW+1
        cmpb ,x+
        beq .right2
        leay 1,y
.right2: asla
        cmpa #8
        bne .masked
        pshs y

        ldy #0                  ; the RAM behind them, which the planes have no say in
        lda #1
        sta PLANES
        ldd #$B4B5
        bsr upper
        ldd #$B8B9
        bsr upper
        lda #$5A
        sta WINDOW
        lda #4
        sta PLANES
        lda WINDOW
        cmpa #$5A
        beq .kept
        leay 1,y
.kept:  clr WINDOW
        pshs y
        jmp pictures

; tests the 16K whose first two pages are in D
upper:  std MAP+8
        addd #$0202
        std MAP+10
        ldx #WINDOW
        jmp ramtest

; ---- pictures ----
pictures:
        clr FIELDOFF
        andcc #$BF
        lda #$BC
        sta MAP+1
        ldd #$B0B1
        std MAP+8
        ldd #$B2B3
        std MAP+10
        clr INK
        jsr clear
        ldd #$0108
.dots:  sta PLANES              ; the planes' patterns differ
        pshs d
        ldx #WINDOW
.dot:   tfr x,d
        mul
        eorb ,s
        eorb 1,s
        stb ,x+
        cmpx #WINDOW+$4000
        bne .dot
        puls d
        addb #$35
        asla
        cmpa #8
        bne .dots
        lda #$E0
        sta SHOWN
        ldb #8                  ; the brighter eight colours
        jsr palette
        lda #3                  ; 640 dots
        sta DOTMODE
        lda #16
        jsr hold
        clr DOTMODE             ; 320
        lda #16
        jsr hold
        lda #$E2                ; their other page
        sta SHOWN
        lda #16
        jsr hold
        lda #$47                ; 640, one plane, and 80 characters in a row
        sta SHOWN
        lda #7
        sta DOTMODE
        sta INK
        clra
        jsr everything
        lda #16
        jsr hold

; ---- words ----
        jsr clear
        lda #7
        sta PLANES
        ldx #WINDOW
.empty: clr ,x+
        cmpx #WINDOW+$4000
        bne .empty
        lda #$E0
        sta SHOWN
        lda #3
        sta DOTMODE
        clrb                    ; the darker colours
        jsr palette
        clra
        ldx #t_title
        jsr line
        lda #2                  ; the results, from the last
        ldx #t_upper
        ldb #27
        jsr result
        ldx #t_mask
        ldb #14
        lda #2
        jsr result
        ldx #t_planes
        clrb
        lda #2
        jsr result
        ldx #t_again
        ldb #10
        lda #1
        jsr result
        ldx #t_ram
        clrb
        lda #1
        jsr result
        lda #$E0
        sta MAP+4
        lda #$E8
        sta MAP+5
        lda #3
        ldx #$4000
        jsr line
        ldx #$5000
        jsr print

        lda #4
        ldx #t_loops
        jsr line
        clr SPEED
        jsr count
        lda #2
        sta SPEED
        lda #' '
        jsr put
        jsr count

        lda #5
        ldx #t_sound
        jsr line
        ldx #t_speaker
        jsr print
        jsr tones
        ldx #t_music
        jsr print
        jsr music
        ldy #0
        lda #11                 ; the envelope's low byte, still there
        sta MUSICREG
        lda MUSIC
        cmpa #$34
        beq .music
        leay 1,y
.music: jsr verdict

        lda #12
        jsr colours
        lda #$BD
        sta MAP+6
        ldx #DRAWN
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
        lda #$08                ; eight stripes of the eight colours behind row 23, of all its lines
        sta PLANES
        ldx #WINDOW+23*80
.stripes: ldy #80
.stripe: tfr y,d
        lsrb
        lsrb
        lsrb
        andb #7
        orb #$80
        stb HOW
        lda #$0F
        sta PLANES
        lda ,x
        lda #$7E
        sta ,x+
        leay -1,y
        bne .stripe
        leax $800-80,x
        cmpx #WINDOW+$4000
        bcs .stripes
        lda #23
        ldx #t_done
        jsr line

; ---- the keyboard and the sticks, for ever ----
        clr STICKSC
        lda #$40                ; bit 6 chooses the stick
        sta STICKS
        lda #4
        sta STICKSC
        lda #$C0                ; keys and BREAK interrupt
        sta KEYS
        andcc #$AF
look:   lda #6
        ldx #t_sticks
        jsr line
        clr STICKS
        lda STICKS
        coma
        anda #$2F
        ora STICK1
        sta STICK1
        jsr hex
        lda #' '
        jsr put
        lda #$40
        sta STICKS
        lda STICKS
        coma
        anda #$2F
        ora STICK2
        sta STICK2
        jsr hex
        ldx #t_blank
        jsr print
        ldx #t_switches
        jsr print
        lda SWITCHES
        jsr hex
        lda #8
        jsr keys
        bra look

; ---- the parts used above ----
; X's text on row A from column B, and the verdict on the count under this call's place on the stack
result: pshs b
        jsr at
        puls b
        puls x                  ; where to go back to
        puls y
        pshs x
        jmp verdict
at:     pshs b,x
        ldb #COLUMNS
        mul
        addd #SCREEN
        std CURSOR
        puls b,x
        clra
        addd CURSOR
        std CURSOR
        jmp print

; spaces of INK's colour
clear:  lda INK
        ora #$80
        sta COLOUR
        lda #' '
        ldx #SCREEN
.space: sta ,x+
        cmpx #SCREEN+$1000
        bne .space
        rts

; the eight colours from B
palette: ldx #PALETTE
.next:  stb ,x+
        incb
        cmpx #PALETTE+8
        bne .next
        rts

; the AY: a voice at a time, the three together, noise, and a voice under the envelope
music:  ldx #t_registers
.next:  lda ,x+
        bmi .end
        cmpa #$20               ; or a rest, in fields
        bcc .rest
        sta MUSICREG
        lda ,x+
        sta MUSIC
        bra .next
.rest:  suba #$20
        jsr hold
        bra .next
.end:   rts

t_registers:
        db 0,142,1,0,2,113,3,0,4,95,5,0
        db 8,15,9,0,10,0,7,$3E,$20+10
        db 9,15,8,0,7,$3D,$20+10
        db 10,15,9,0,7,$3B,$20+10
        db 8,12,9,12,10,12,7,$38,$20+10
        db 6,9,7,$07,$20+10
        db 9,0,10,0,8,16,11,$34,12,$02,13,14,7,$3E,$20+30
        db 8,0,7,$3F,$FF
t_masked: db $F1,$02,$F4       ; what the mask leaves in each plane
t_title: db "VITRINE TEST ROM - S1",0
t_ram:  db "RAM ",0
t_again: db "SEEN TWICE ",0
t_planes: db "PLANES ",0
t_mask: db "MASK ",0
t_upper: db "B4000 ",0
t_music: db ", MUSIC ",0
t_sticks: db "STICKS ",0
t_blank: db "  ",0

none:   rti
        org $FFF0
        dwbe none,none,none,firq,irq,none,nmi,start
