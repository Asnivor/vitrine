; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The FM-11's test ROM for its display processor. It tests that side of the machine and shows what it found; then it shows
; every key's code, and the text that the main processor's part (main6809.asm or main8088.asm) sends. The mailbox:
;   FC80 / 9F80  not 0: a text is waiting; cleared when it has been shown, and then the display calls the main processor
;   FC81 / 9F81  the text, up to a 0: 10 is a new line, 7 lets the timer's tone through and 6 stops it
; What is shown is kept as plain text from 9100 on as well.
        cpu 6809
        include "../common/names6809.asm"
COLUMNS equ 160                 ; bytes: a character and its attribute
SCREEN  equ $8000
SCREENEND equ SCREEN+25*COLUMNS
KEYROW  equ SCREEN+18*COLUMNS
LOG     equ $9100
LOGEND  equ $9700
MAILBOX equ $9F80
RAMSTART equ $8000
RAMEND  equ $9F80
STACK   equ $9F00
; the direct page is 90; 80 to 85 are ../common/text6809.asm's
ATTRIBUTE equ $86
LOGAT   equ $87
TICKS   equ $89
KEYAT   equ $8B
ROWAT   equ $8D
FAULTS  equ $8F                 ; a word
PLANE   equ $91
PAGE    equ $93                 ; PLANE is a word
ROWS    equ $94
COLOUR  equ $95

MODE    equ $AFE0
PLANES  equ $AFE1
SHOWN   equ $AFE2
ACCESS  equ $AFE3
CAUSES  equ $AFE4
CANCELLED equ $AFE5
STATUS  equ $AFE6
CALL    equ $AFE7
OFFSET  equ $AFE8
START   equ $AFEA
KEY     equ $AFEC
CRTC    equ $AFEE
BUZZER  equ $AFF8

        org $C000
start:
        orcc #$50
        include "../common/ram6809.asm"
        lda #$90
        tfr a,dp
        lds #STACK
        sty FAULTS
        ldx #SCREEN
        stx CURSOR
        stx ROWAT
        ldx #KEYROW
        stx KEYAT
        ldx #LOG
        stx LOGAT
        ldd #0
        std TICKS
        lda #$07
        sta ATTRIBUTE
        ldx #SCREEN
.clear: ldd #$2007
        std ,x++
        cmpx #SCREENEND
        bne .clear
        ldd #0
        std OFFSET
        std START
        sta ACCESS
        jsr set_crtc

        ldx #t_title
        jsr print
        ldx #t_ram
        ldy FAULTS
        jsr report
        jsr test_planes
        ldx #t_planes
        jsr report
        jsr test_window
        ldx #t_window
        jsr report
        ldd $B000
        cmpd #$4558             ; "EX"
        bne .short
        ldx #$B000
        bra .rom
.short: ldx #t_short
.rom:   jsr print
        jsr newline
        jsr draw_bars

        lda #$08                ; 80 columns, and still busy; the timer's interrupt comes from here on
        sta MODE
        ldx #t_tick
        jsr print
        ldx TICKS
.wait:  cmpx TICKS
        beq .wait
        ldx TICKS
        ldy #0
.count: leay 1,y
        cmpx TICKS
        beq .count
        tfr y,d
        jsr hexword
        jsr newline
        ldx #t_field
        jsr print
        ldy #0
.shown: lda STATUS
        bmi .shown
.blank: lda STATUS
        bpl .blank
.down:  leay 1,y
        lda STATUS
        bmi .down
.up:    leay 1,y
        lda STATUS
        bpl .up
        tfr y,d
        jsr hexword
        jsr newline

        clr MAILBOX
        lda #$09                ; ready
        sta MODE
        andcc #$AF
wait:   lda MAILBOX
        beq wait
        ldx #MAILBOX+1
        jsr print
        clr MAILBOX
        lda CALL
        bra wait

; X's text and what Y says of it
report: pshs y
        jsr print
        puls y
        jsr verdict
newline:
        lda #10
        jmp put

; ---- interrupts ----
nmi:    ldd TICKS
        addd #1
        std TICKS
        rti
irq:    lda CANCELLED
        ldx #t_cancel
        jsr print
        jsr newline
        rti
firq:   pshs a,b,x
        lda CAUSES
        ldx CURSOR
        pshs x
        ldx KEYAT
        stx CURSOR
        lda #$03                ; purple
        sta ATTRIBUTE
        ldd KEY
        jsr hexword
        lda #' '
        jsr put
        lda #$07
        sta ATTRIBUTE
        ldx CURSOR
        cmpx #SCREENEND
        bcs .kept
        ldx #KEYROW
.kept:  stx KEYAT
        puls x
        stx CURSOR
        puls a,b,x
        rti

; ---- the text ----
put:    pshs cc,a,b,x
        orcc #$50
        cmpa #10
        beq .line
        cmpa #7
        beq .on
        cmpa #6
        beq .off
        jsr log
        ldx CURSOR
        sta ,x+
        ldb ATTRIBUTE
        stb ,x+
        stx CURSOR
.end:   puls cc,a,b,x
        rts
.line:  lda #' '
        jsr log
        ldx ROWAT
        leax COLUMNS,x
        stx ROWAT
        stx CURSOR
        bra .end
.on:    lda BUZZER
        bra .end
.off:   sta BUZZER
        bra .end
log:    ldx LOGAT
        sta ,x+
        cmpx #LOGEND
        bcs .kept
        ldx #LOG
.kept:  stx LOGAT
        rts

; ---- the picture ----
set_crtc:
        ldx #high_table
        lda #$47                ; the planes, and 400 lines
        ldb STATUS
        bitb #$40
        bne .high
        ldx #low_table
        lda #$07
.high:  sta SHOWN
        clrb
.next:  stb CRTC
        lda ,x+
        sta CRTC+1
        incb
        cmpb #16
        bne .next
        rts

; Eight bars of ten bytes over the last lines, the colours 0 to 7 of the palette
draw_bars:
        ldx #320*80
        lda #64
        ldb STATUS
        bitb #$40
        bne .high
        ldx #160*80
        lda #32
.high:  sta ROWS
.row:   clr COLOUR
.bar:   ldy #plane_modes
        ldb COLOUR
.plane: lda ,y+
        beq .done
        sta PLANES
        clra
        lsrb
        bcc .dark
        coma
.dark:  sta ,x
        sta 1,x
        sta 2,x
        sta 3,x
        sta 4,x
        sta 5,x
        sta 6,x
        sta 7,x
        sta 8,x
        sta 9,x
        bra .plane
.done:  leax 10,x
        inc COLOUR
        lda COLOUR
        cmpa #8
        bne .bar
        dec ROWS
        bne .row
        rts

; ---- the planes ----
; Each alone, in two halves; then that the three are apart, and that a write clears those neither written nor kept
test_planes:
        ldy #0
        ldx #plane_modes
.plane: lda ,x+
        beq .apart
        sta PLANES
        stx PLANE
        clra
.half:  sta PAGE
        sta ACCESS
        ldx #$8000
        stx LIMIT
        ldx #0
        jsr ramtest
        lda PAGE
        eora #$10
        bne .half
        ldx PLANE
        bra .plane
.apart: clr ACCESS
        ldd #$3911
        jsr .write
        ldd #$7A22
        jsr .write
        ldd #$BC33
        jsr .write
        ldd #$3911
        jsr .check
        ldd #$7A22
        jsr .check
        ldd #$BC33
        jsr .check
        ldd #$2144              ; blue written, green kept, red cleared
        jsr .write
        ldd #$3944
        jsr .check
        ldd #$7A00
        jsr .check
        ldd #$BC33
        jsr .check
        ldd #$0700
.write: sta PLANES
        stb abs:$0000
        rts
.check: sta PLANES
        cmpb abs:$0000
        beq .good
        leay 1,y
.good:  rts

; The window's place: by an offset and by a page
test_window:
        ldy #0
        lda #$39
        sta PLANES
        ldd #$0100
        std OFFSET
        lda #$5A
        sta abs:$0002
        clr $0102
        ldd #0
        std OFFSET
        lda $0102
        cmpa #$5A
        beq .offset
        leay 1,y
.offset:
        lda #$08
        sta ACCESS
        lda #$A5
        sta abs:$0004
        clr ACCESS
        lda $4004
        cmpa #$A5
        beq .page
        leay 1,y
.page:  clr $4004
        clr $0102
        clr $0202
        rts

plane_modes:                    ; one is written, the others are kept, and the same one is read
        db $39,$7A,$BC,0
high_table:
        db $35,$28,$2C,$04,$1A,$08,$19,$19,$00,$0F,$20,$00,$00,$00,$00,$00
low_table:
        db $3F,$28,$32,$04,$1F,$06,$19,$19,$00,$07,$20,$00,$00,$00,$00,$00

t_title: db "VITRINE FM-11 TEST",10,0
t_ram:  db "DISPLAY RAM ",0
t_planes: db "PLANES ",0
t_window: db "WINDOW ",0
t_short: db "NO EXTENSION ROM",0
t_tick: db "LOOPS A TICK ",0
t_field: db "LOOPS A FIELD ",0
t_cancel: db "CANCEL SEEN",0

        include "../common/text6809.asm"

        org $FFF0
        dwbe start,start,start,firq,irq,start,nmi,start
