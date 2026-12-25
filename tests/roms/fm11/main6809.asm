; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; The FM-11's test ROM for its 6809 card. What it finds, it has display.asm show.
        cpu 6809
        include "../common/names6809.asm"
RAMSTART equ $0000
RAMEND  equ $5000
STACK   equ $1000
SIDE    equ $2000               ; where the test of the RAM under this ROM runs
; 80 to 85 are ../common/text6809.asm's
COLUMNS equ 160                 ; for its `line`, which nothing here uses
SCREEN  equ $8000
FAULTS  equ $90
TICKS   equ $92
FITTED  equ $94
SEEN    equ $95                 ; the display's events

KEYS    equ $FD00
MASK    equ $FD02
IRQS    equ $FD03
EVENTS  equ $FD04
CONTROL equ $FD05
SMALL   equ $FD18
SWITCHES equ $FD23
DISK    equ $FD30
TIMER   equ $FD38
DMA     equ $FD40
PAGES   equ $FD80
CONTEXT equ $FD90
WINDOW  equ $FD91
MAPPING equ $FD93
PALETTE equ $FD98
MAILBOX equ $FC80
VECTORS equ $FFF0

        org $5000
start:
        orcc #$50
        include "../common/ram6809.asm"
        clra
        tfr a,dp
        lds #STACK
        sty FAULTS
        ldx #vectors
        ldy #VECTORS
.vector:
        ldd ,x++
        std ,y++
        cmpx #vectors+14        ; the reset's is the ROM's
        bne .vector
        ldx #colours
        ldy #PALETTE
.colour:
        lda ,x+
        sta ,y+
        cmpx #colours+8
        bne .colour

        ldx #under              ; the RAM from 5000 to 7FFF, with the ROM out of the way
        ldy #SIDE
.copy:  ldd ,x++
        std ,y++
        cmpx #underend
        bcs .copy
        ldy FAULTS
        jsr SIDE
        sty FAULTS

.ready: lda CONTROL             ; the display is testing its memory
        bmi .ready
        clr SEEN
        andcc #$BF
        ldx #t_ram
        ldy FAULTS
        jsr report
        jsr test_pages
        jsr test_dma
        jsr test_disk
        jsr show_loops

        lda #$40                ; the display's interrupt, until it is taken
        sta CONTROL
        ldd #0
.pause: subd #1
        bne .pause
        clr CONTROL
        ldx #t_tone
        jsr print
        lda #50
        jsr wait_ticks
        ldx #t_done
        jsr print
        clr MASK                ; the timer is still; the keys go to the display

.break: lda SEEN
        bita #2
        beq .break
        orcc #$10               ; polled: a key that waits holds the interrupt line
        lda #$80                ; and now to this side
        sta MASK
        ldx #t_mine
        jsr print
.keys:  lda IRQS
        bita #$40
        beq .keys
        ldd KEYS
        jsr hexword
        lda #' '
        jsr put
        bra .keys

; ---- the text: one letter at a time through the mailbox, and each is answered ----
put:    pshs a
.busy:  lda MAILBOX
        bne .busy
        puls a
        sta MAILBOX+1
        clr MAILBOX+2
        inc MAILBOX
.wait:  tst MAILBOX
        bne .wait
        rts
report: jsr print
        jsr verdict
newline:
        lda #10
        bra put

; ---- the page table ----
; How many pages are different ones: each is given its own number, the highest first, and then they are read. What isn't
; fitted repeats what is, so those that keep it are the ones there are. Then a page by another context, and the window.
test_pages:
        ldx #PAGES
        clra
.same:  sta ,x+
        inca
        cmpa #16
        bne .same
        lda #$80                ; the table, and this ROM over it
        sta MAPPING
        lda #$FF
.write: sta PAGES+8
        sta $8000
        deca
        cmpa #$10
        bcc .write
        clrb
.read:  inca
        sta PAGES+8
        cmpa $8000
        bne .other
        incb
.other: cmpa #$FF
        bne .read
        stb FITTED
        ldy #0
        lda #8
        sta PAGES+8
        ldd #$1234
        std $8000
        lda #1                  ; in the context 1 the page 8 is the 9th of the RAM, and the others the same
        sta CONTEXT
        ldx #PAGES
        clra
.again: sta ,x+
        inca
        cmpa #16
        bne .again
        lda #9
        sta PAGES+8
        ldd #$5678
        std $8000
        clr CONTEXT
        ldd $8000
        cmpd #$1234
        beq .contexts
        leay 1,y
.contexts:
        ldd $9000
        cmpd #$5678
        beq .window
        leay 1,y
.window:
        ldd #$0014              ; 7C00 + 1400 = 9000
        std WINDOW
        lda #$C0
        sta MAPPING
        ldd $7C00
        cmpd #$5678
        beq .seen
        leay 1,y
.seen:  clr MAPPING
        ldd $7C00
        cmpd #$5678
        bne .shut
        leay 1,y
.shut:  sty FAULTS
        ldx #t_pages
        jsr print
        lda FITTED
        jsr hex
        jsr newline
        ldx #t_contexts
        ldy FAULTS
        jmp report

; ---- the chips: that their registers are there, and keep what they are given ----
test_dma:
        ldy #0
        ldd #$1234
        std DMA+4
        ldd #$5678
        std DMA+6
        ldd DMA+4
        cmpd #$1234
        beq .count
        leay 1,y
.count: ldd DMA+6
        cmpd #$5678
        beq .end
        leay 1,y
.end:   ldx #t_dma
        jmp report
test_disk:
        ldu #DISK
        lda SWITCHES
        cmpa #$DF               ; the 2D drives' controller
        bne .large
        ldu #SMALL
.large: ldy #0
        lda #$D0                ; stop, and the head's place is kept
        sta ,u
        ldd #$2A15
        std 1,u
        ldd 1,u
        cmpd #$2A15
        beq .end
        leay 1,y
.end:   ldx #t_disk
        jmp report

; ---- the timer: 19,200 Hz over 192, a hundred interrupts a second; its square wave is the tone ----
show_loops:
        lda #1
        sta TIMER+1
        clr TIMER
        ldd #191
        std TIMER+2
        ldd #0
        std TICKS
        lda #$C0                ; the outside clock, its interrupt and its output
        ldb #1
        stb TIMER+1
        sta TIMER
        lda #$10
        sta MASK
        andcc #$EF
        lda #1
        jsr wait_ticks
        ldx TICKS
        ldy #0
.count: leay 1,y
        cmpx TICKS
        beq .count
        sty NUMBER
        ldx #t_loops
        jsr print
        ldd NUMBER
        jsr hexword
        jmp newline
; A of them
wait_ticks:
        ldx TICKS
.wait:  cmpx TICKS
        beq .wait
        deca
        bne wait_ticks
        rts

irq:    lda IRQS
        bita #1
        beq .end
        lda TIMER+1             ; its flag, and its count, clear it
        ldd TIMER+2
        ldd TICKS
        addd #1
        std TICKS
.end:   rti
firq:   pshs a
        lda EVENTS
        sta EVENTS
        ora SEEN
        sta SEEN
        puls a
        rti
other:  rti

; copied to SIDE
under:  lda #1
        sta MAPPING
        ldx #$8000
        stx LIMIT
        ldx #$5000
        bsr ramtest
        clr MAPPING
        rts
        include "../common/text6809.asm"
underend:

vectors: dwbe other,other,other,firq,irq,other,other
colours: db 0,9,10,3,12,5,14,7   ; bright and dim

t_ram:  db "MAIN RAM ",0
t_pages: db "PAGES OF 4K: ",0
t_contexts: db "CONTEXTS AND WINDOW ",0
t_dma:  db "MC6844 ",0
t_disk: db "DISK CONTROLLER ",0
t_loops: db "LOOPS A TIMER INTERRUPT ",0
t_tone: db "TONE",7,10,0
t_done: db 6,"DONE",10,0
t_mine: db "KEYS TO THE MAIN PROCESSOR ",0

        org $5FFE
        dwbe start
