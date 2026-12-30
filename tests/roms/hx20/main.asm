; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the Epson HX-20's main processor: the last 8K of its 32K. It tests the memory, the clock chip and the
; display, asks the other processor (slave.asm) for a tone and a printed line, and then shows the keys. The words are in
; ASCII at $0200 as well. With a TF-20 (tf20.asm), it asks that for the sum of what it read and for a byte turned round.

        cpu 6801
        include "../common/names6801.asm"
RAMSTART equ $0100
RAMEND  equ $1000
SCREEN  equ $0200
COLUMNS equ 20
STROBES equ $20                 ; the keyboard's rows, low; its columns 0 to 7, and 8 and 9 in STATUS
KEYS    equ $22
CONTROL equ $26                 ; the display's chip, 1 to 6, and 8 for a command
STATUS  equ $28
DISPLAY equ $2A                 ; its eight bits, each of which a read sends
MEMORY  equ $32                 ; a read chooses the expansion's memory, not its ROM
CLOCK   equ $40
FRAMES  equ $84
THIS    equ $86
ACROSS  equ $88
CHIP    equ $89
MASK    equ $8A
WIDTH   equ $8B
MORE    equ $8C

        org $E000
start:  sei
        ldaa MEMORY
        include "../common/ram6800.asm"
        tba
        ldx #$0080              ; the processor's own 128 bytes, which a bit goes through
inside: ldab #1
.bit:   stab 0,x
        cmpb 0,x
        beq .good
        oraa #1
.good:  aslb
        bne .bit
        inx
        cpx #$0100
        bne inside
        lds #$00FF
        psha
        ldaa #6                 ; each of the display's chips: on, and what comes is written
.chip:  tab
        orab #8
        stab CONTROL
        ldab #$64
        jsr send
        ldab #$09
        jsr send
        ldab #$80
        jsr send
        staa CONTROL
        ldx #128
.clear: clrb
        jsr send
        dex
        bne .clear
        deca
        bne .chip

        ldx #t_title
        jsr line
        ldaa #1
        ldx #t_ram
        jsr line
        ldx #$4000
        ldaa #$5A
        staa 0,x
        cmpa 0,x
        bne .there
        ldx #$8000
.there: stx LIMIT
        pulb
        ldx #RAMEND
        jsr ramtest
        pshb
        ldd LIMIT
        jsr hexword
        ldaa #' '
        jsr put
        pulb
        jsr verdict

        ldaa #2                 ; the clock's memory, and its interrupts, 64 a second
        ldx #t_clock
        jsr line
        clrb
        ldx #CLOCK+14
        ldaa #$A5
.fill:  staa 0,x
        adda #$1D
        inx
        cpx #CLOCK+64
        bne .fill
        ldx #CLOCK+14
        ldaa #$A5
.check: cmpa 0,x
        beq .kept
        incb
.kept:  adda #$1D
        inx
        cpx #CLOCK+64
        bne .check
        tstb
        beq .right
        ldx #t_fault
        jsr print
.right: clr FRAMES
        ldaa #$2A
        staa CLOCK+10
        ldaa #$42
        staa CLOCK+11
        ldaa CLOCK+12
        cli
        ldx #15360              ; a tenth of a second
.wait:  dex
        bne .wait
        sei
        ldaa #$02
        staa CLOCK+11
        ldaa FRAMES
        jsr hex

        ldx #t_slave            ; the other processor: two bytes that it turns round, a tone and a printed line
        jsr print
        ldaa #$04
        staa RATE
        ldaa #$16
        staa DIR2
        staa PORT2
        ldaa #$0A
        staa SERIAL
        ldaa RECEIVED
        clr MORE
        ldx #t_asked
.ask:   ldaa 0,x
        jsr ask
        cmpa 1,x
        beq .same
        inc MORE
.same:  inx
        inx
        cpx #t_asked+8
        bne .ask
        ldab MORE
        ldx #t_ok
        tstb
        beq .say
        ldx #t_bad
.say:   jsr print

        ldaa #$F7               ; the fourth switch says that there is a disk unit: it is asked twice
        staa STROBES
        ldaa STATUS
        bita #2
        bne keys
        ldaa #$12               ; the line is the unit's
        staa PORT2
        clra
        ldx #t_disk
        jsr line
        ldaa #$31
        jsr ask
        jsr hex
        ldaa #' '
        jsr put
        ldaa #$5A
        jsr ask
        jsr hex

; ---- the keys: columns 0 to 7 of each row, then the sums of the rows with something down (or a switch on, for the
; country) in the columns 8 and 9 ----
keys:   ldd #SCREEN+60
        std CURSOR
        clr FRAMES
        clr FRAMES+1
        ldaa #$FE
        ldab #1
.row:   staa STROBES
        psha
        ldaa STATUS
        bita #1
        bne .no8
        pshb
        addb FRAMES
        stab FRAMES
        pulb
.no8:   bita #2
        bne .no9
        pshb
        addb FRAMES+1
        stab FRAMES+1
        pulb
.no9:   ldaa KEYS
        jsr hex
        pula
        incb
        sec
        rola
        bcs .row
        ldaa FRAMES
        jsr hex
        ldaa FRAMES+1
        jsr hex
        bra keys

; B to the display's chip, its lowest bit first
send:   stab DISPLAY
        pshx
        ldx DISPLAY-1           ; a read of the port is a bit's clock
        ldx DISPLAY-1
        ldx DISPLAY-1
        ldx DISPLAY-1
        ldx DISPLAY-1
        ldx DISPLAY-1
        ldx DISPLAY-1
        ldx DISPLAY-1
        pulx
        rts

; A to the other processor, and its answer in A, or 0 if none comes in four seconds
ask:    pshx
.full:  ldab SERIAL
        bitb #$20
        beq .full
        staa SEND
        ldab #4
        ldx #0
.wait:  ldaa SERIAL
        bmi .come
        nop
        nop
        dex
        bne .wait
        decb
        bne .wait
        clra
        pulx
        rts
.come:  ldaa RECEIVED
        pulx
        rts

; the character A at CURSOR, six dots across; keeps B and X
put:    pshb
        pshx
        ldx CURSOR
        staa 0,x
        inx
        stx CURSOR
        suba #' '
        ldab #8
        mul
        addd #letters
        std THIS
        ldd CURSOR
        subd #SCREEN+1
        clra                    ; the chip and the place in it
.row:   subb #20
        bcs .found
        inca
        bra .row
.found: addb #20
        psha
        ldaa #6
        mul
        stab ACROSS
        pula
        clr CHIP
        lsra
        ldab #0
        bcc .upper
        ldab #$40
.upper: orab #$80
        tsta
        beq .above
        ldaa #3
.above: inca
        staa CHIP
        ldaa ACROSS
.chip:  cmpa #40
        bcs .place
        suba #40
        inc CHIP
        bra .chip
.place: aba                     ; the pointer's command
        staa ACROSS
        ldaa #$10
        staa MASK
        ldaa #6
        staa WIDTH
.column: ldaa CHIP
        oraa #8
        staa CONTROL
        ldab ACROSS
        jsr send
        ldaa CHIP
        staa CONTROL
        ldx THIS
        ldab #$80               ; which comes out at the end; the letter's first row is the lowest bit
.dot:   ldaa 0,x
        inx
        anda MASK
        adda #$FF
        rorb
        bcc .dot
        jsr send
        lsr MASK
        inc ACROSS
        ldaa ACROSS
        anda #$3F
        cmpa #40
        bne .same
        ldaa ACROSS
        suba #40
        staa ACROSS
        inc CHIP
.same:  dec WIDTH
        bne .column
        pulx
        pulb
        rts

irq:    inc FRAMES
        ldaa CLOCK+12           ; the answer
none:   rti
        include "../common/text6801.asm"
letters: font 8, narrow

t_title: db "VITRINE TESTS HX-20",0
t_ram:  db "RAM ",0
t_clock: db "CLOCK ",0
t_slave: db " SLAVE ",0
t_disk: db "TF-20 ",0
t_ok:   db "GOOD",0
t_bad:  db "BAD",0
t_asked: db $55,$AA,$F0,$0F,"T","T","P","P"

        org $FFEE
        dwbe none,none,none,none,none,irq,none,none,start
