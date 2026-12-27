; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the display processor of Fujitsu's FM-7 and its relatives: 2K of letters, and the program. It tests that
; side of the machine, shows what it found, and then each key's code and the lines that the main processor sends (main.asm).
; The words are in ASCII from $C000 on as well.

        include "ports.asm"
SCREEN  equ $C000
COLUMNS equ 80
BOTTOM  equ 23                  ; the row for the main processor's last words
KEYROW  equ 24
STACK   equ $D37F
MAILBOX equ $D380
RAMSTART equ $C000
RAMEND  equ $D400
PAGE    equ $D0                 ; the direct page, with what follows
ROW     equ $86
KEYAT   equ $87
TICKS   equ $89
PLACE   equ $8B
WIDE    equ $8D                 ; an FM-77AV
FAULTS  equ $8E

KEY     equ $D400
CANCEL  equ $D402
BUZZER  equ $D403
ATTENTION equ $D404
SHOW    equ $D408
READY   equ $D40A
SCROLL  equ $D40E
DRAW    equ $D410               ; the FM-77AV's: the operation, colour, mask; the planes left out, tile, line
MODE    equ $D430

        org $D800
letters: ds 256,0
        font 8
        org $E000
start:  orcc #$50
        lda #$80                ; no ticks (only the FM-77AV can say so)
        sta MODE
        include "../common/ram6809.asm"
        lda #PAGE
        tfr a,dp
        lds #STACK
        sty FAULTS
        clr WIDE
        clrb
        lda MODE
        inca
        beq .plain
        inc WIDE
        ldx #DRAW               ; and no drawing for it
.quiet: clr ,x+
        cmpx #DRAW+28
        bne .quiet
.plain: ldd #0
        std SCROLL
        std TICKS
        ldx #SCREEN+KEYROW*80
        stx KEYAT

        ldx #$C000              ; the picture's 48K
        stx LIMIT
        ldx #0
        ldy #0
        jsr ramtest
        tst WIDE
        beq .one
        lda #$A0                ; and its second page
        sta MODE
        ldx #0
        jsr ramtest
        lda #$80
        sta MODE
.one:   lda SHOW
        sty PLACE
        ldx #t_title
        clra
        jsr line
        ldx #t_ram
        lda #1
        jsr line
        ldy FAULTS
        jsr verdict
        ldx #t_video
        jsr print
        ldy PLACE
        jsr verdict

        clr MODE                ; the ticks, fifty a second
        ldx #t_loops
        lda #2
        jsr line
        jsr loops
        jsr hexword
        jsr bars
        tst WIDE
        beq .ready
        jsr drawing
.ready: lda #3
        sta ROW
        ldx #SCREEN+3*80
        stx CURSOR
        clr MAILBOX
        lda READY               ; not busy
        andcc #$AF
wait:   lda MAILBOX
        beq wait
        ldx #MAILBOX+1
.next:  lda ,x+
        beq .end
        cmpa #7
        beq .call
        cmpa #13
        beq .bottom
        cmpa #10
        beq .down
        jsr put
        bra .next
.call:  lda ATTENTION
        lda BUZZER
        bra .next
.bottom: lda #BOTTOM-1
        sta ROW
.down:  inc ROW
        lda ROW
        ldb #80
        mul
        addd #SCREEN
        std CURSOR
        bra .next
.end:   clr MAILBOX
        lda READY
        bra wait

; D: how often a loop goes round between two ticks
loops:  ldx TICKS
.wait:  cmpx TICKS
        beq .wait
        ldx TICKS
        ldy #0
.count: leay 1,y
        cmpx TICKS
        beq .count
        tfr y,d
        rts

; the eight colours, ten letters wide each, over the rows 20 to 22
bars:   ldx #20*640
.row:   clra
.bar:   ldb #10
.byte:  pshs a,b
        clrb
        lsra
        bcc .red
        comb
.red:   stb ,x
        clrb
        lsra
        bcc .green
        comb
.green: stb $4000,x
        clrb
        lsra
        bcc .dark
        comb
.dark:  stb $8000,x
        puls a,b
        leax 1,x
        decb
        bne .byte
        inca
        cmpa #8
        bne .bar
        cmpx #23*640
        bne .row
        rts

; the FM-77AV's drawing: a tile painted by reads, colours compared, and lines
drawing: ldy #0
        ldx #20*640
        ldd #$8600              ; paint
        std DRAW
        clr DRAW+2
        ldd #$0081
        std DRAW+11
        ldd #$4224
        std DRAW+13
        lda ,x
        clr DRAW
        lda ,x
        cmpa #$81
        beq .red
        leay 1,y
.red:   lda $4000,x
        cmpa #$42
        beq .compare
        leay 1,y
.compare: ldd #$8780            ; where is it colour 1, and none of the others
        sta DRAW
        ldu #DRAW+3
        lda #1
.seven: sta ,u+
        tfr b,a
        cmpu #DRAW+11
        bne .seven
        lda 1,x                 ; (in the black bar)
        lda DRAW+3
        beq .none
        leay 1,y
.none:  lda 10,x                ; and in the blue one
        lda DRAW+3
        cmpa #$FF
        beq .lines
        leay 1,y
.lines: ldd #$8007
        std DRAW
        ldd #0
        std DRAW+16
        ldu #linelist
.line:  ldd ,u++
        std DRAW+18
        ldd ,u++
        std DRAW+20
        ldd ,u++
        std DRAW+22
        ldd ,u++
        std DRAW+24
        ldd ,u++
        std DRAW+26
.busy:  lda MODE
        bita #$10
        beq .busy
        cmpu #linelistend
        bne .line
        clr DRAW
        ldx #t_drawing
        jsr print
        jmp verdict

; ---- interrupts ----
nmi:    ldd TICKS
        addd #1
        std TICKS
        rti
irq:    lda CANCEL
        ldx #t_cancel
        jsr print
        rti
firq:   pshs a,b,x,y,u
        ldx CURSOR
        pshs x
        ldx KEYAT
        stx CURSOR
        ldd KEY
        jsr hexword
        lda #' '
        jsr put
        ldx CURSOR
        cmpx #SCREEN+25*80
        bcs .kept
        ldx #SCREEN+KEYROW*80
.kept:  stx KEYAT
        puls x
        stx CURSOR
        puls a,b,x,y,u
        rti

; the character A at CURSOR, white
put:    pshs cc,a,b,x,u
        orcc #$50
        ldx CURSOR
        sta ,x+
        stx CURSOR
        ldb #8
        mul
        addd #letters
        tfr d,u
        tfr x,d
        subd #SCREEN+1
        tfr d,x
.row:   subd #80
        bcs .found
        leax 560,x
        bra .row
.found: ldb #8
.line:  lda ,u+
        sta ,x
        sta $4000,x
        sta $8000,x
        leax 80,x
        decb
        bne .line
        puls cc,a,b,x,u
        rts

        include "../common/text6809.asm"
t_title: db "VITRINE TESTS THE FM-7, THE DISPLAY SIDE",0
t_ram:  db "RAM ",0
t_video: db " VIDEO RAM ",0
t_loops: db "LOOPS A TICK ",0
t_drawing: db " DRAWING ",0
t_cancel: db "CANCEL SEEN ",0
linelist: dwbe $FFFF,400,24,639,60, $F0F0,639,24,400,60, $AAAA,400,60,639,60, $FFFF,520,20,520,64
linelistend:

        org $FFF0
        dwbe start,start,start,firq,irq,start,nmi,start
