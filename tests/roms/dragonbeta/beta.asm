; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own boot ROM for the Dragon Beta, of whose 16K it takes the last 8K. It tests all the memory through the page
; registers, lets the second processor run for a while, and shows the pictures, the interrupts, the serial port, the disk
; controller and the keys.

        cpu 6809
        include "../common/names6809.asm"
SCREEN  equ $2000
COLUMNS equ 160                 ; 80 characters and their colours
COPY    equ $1400
RAMSTART equ 0
RAMEND  equ $1000
LINES   equ $90
PAGES   equ $92
MARK    equ $94                 ; what the second processor leaves
ROW     equ $96
WINDOW  equ $8000               ; the ninth page register's
PIA0    equ $FC20
PIA1    equ $FC24
SERIAL  equ $FC40
CRTC    equ $FC80
COLOURS equ $FCA0
PIA2    equ $FCC0
DISK    equ $FCE0
MAP     equ $FE00

        org $E000
start:  lda PIA1+1              ; the second processor comes here as well, after the first has set this
        bita #4
        lbne second
        orcc #$50
        include "../common/ram6809.asm"
        lds #$0400
        clra
        tfr a,dp
        pshs y

; ---- the PIAs ----
        ldx #PIA1
        ldd #$04C3              ; the drives off, the second processor standing still
        sta 1,x
        stb ,x
        clr 1,x
        stb ,x
        sta 1,x
        ldd #$0402              ; the beeper, and this processor going on
        sta 3,x
        stb 2,x
        clr 3,x
        lda #3
        sta 2,x
        lda #4
        sta 3,x
        ldx #PIA2
        ldd #$04C0              ; the page registers off
        sta 1,x
        stb ,x
        clr 1,x
        lda #$CF
        sta ,x
        clr 3,x
        lda #$FF
        sta 2,x
        lda #4
        sta 1,x
        sta 3,x
        ldx #PIA0
        clr 1,x
        clr 3,x
        lda #$FF
        sta ,x
        lda #$10
        sta 2,x
        lda #$34
        sta 1,x
        sta 3,x

; ---- the memory, 4K a page ----
        ldx #MAP
        clra
.map:   sta ,x+
        inca
        cmpa #$0E
        bne .map
        ldd #$FEFF
        std ,x
        lda #$80
        sta PIA2
        ldb #$BF                ; every page gets its number, from the top
.number: stb MAP+8
        stb WINDOW+$0F00
        decb
        cmpb #$FF
        bne .number
        clr PAGES
        clr PAGES+1
        ldy #0
        ldb #$BF
.look:  stb MAP+8
        cmpb WINDOW+$0F00
        bne .next
        inc PAGES+1
        pshs b
        ldx #WINDOW+$1000
        stx LIMIT
        ldx #WINDOW
        jsr ramtest
        puls b
.next:  decb
        bne .look
        inc PAGES+1             ; and page 0, where this is
        pshs y

; ---- words ----
        ldd #$2038
        ldx #SCREEN
.clear: std ,x++
        cmpx #SCREEN+25*COLUMNS
        bne .clear
        ldx #wide
        jsr crtc
        lda #$28
        sta PIA2+2
        clra
        ldx #t_title
        jsr line
        lda #2
        ldx #t_ram
        jsr line
        puls d
        addd ,s++
        tfr d,y
        lda PAGES+1
        jsr hex
        ldx #t_pages
        jsr print
        jsr verdict

; ---- loops and lines in a picture ----
        lda #3
        ldx #t_loops
        jsr line
        tst PIA0+2
        tst PIA2+2
.sync:  tst PIA2+2
        ldb PIA2+3
        andb #$40
        beq .sync
        tst PIA2+2
        ldd #0
        std LINES
        lda #$35                ; a line's start interrupts
        sta PIA0+3
        ldx #0
        andcc #$BF
.count: leax 1,x
        ldb PIA2+3
        andb #$40
        beq .count
        orcc #$50
        lda #$34
        sta PIA0+3
        tfr x,d
        jsr hexword
        ldx #t_lines
        jsr print
        ldd LINES
        jsr hexword

; ---- the second processor ----
        lda #4
        ldx #t_second
        jsr line
        ldd #0
        std MARK
        lda #$43
        sta PIA1
        ldx #0
.wait:  leax -1,x
        bne .wait
        lda #$C3
        sta PIA1
        ldy MARK
        leay -$5AC3,y
        jsr verdict

; ---- the serial port, the disk controller, the beeper ----
        lda #5
        ldx #t_serial
        jsr line
        ldd #$0A1E
        std SERIAL+2
        ldd SERIAL+2
        subd #$0A1E
        tfr d,y
        jsr verdict
        lda #6
        ldx #t_disk
        jsr line
        ldd #$5A33
        std DISK+1
        nop
        ldd DISK+1
        subd #$5A33
        tfr d,y
        jsr verdict
        lda #7
        ldx #t_sound
        jsr line
        lda #100
.tone:  ldx #400
.wave:  ldb #3
        stb PIA1+2
        pshs a
.high:  deca
        bne .high
        ldb #2
        stb PIA1+2
        lda ,s
.low:   deca
        bne .low
        puls a
        leax -1,x
        bne .wave
        lsra
        cmpa #20
        bcc .tone
        ldx #t_done
        jsr print
        lda #20
        jsr hold

; ---- the characters and their colours ----
        lda #9
        ldb #COLUMNS
        mul
        addd #SCREEN
        tfr d,x
        clra
.set:   tfr a,b
        std ,x++
        inca
        bne .set
        lda #16
        jsr hold
        lda #$2A                ; the second set
        sta PIA2+2
        lda #16
        jsr hold

; ---- graphics, at $10000 in the memory ----
        ldb #$10
.page:  stb MAP+8
        ldx #WINDOW
.dots:  pshs b
        tfr x,d
        mul
        eorb ,s
        stb ,x+
        puls b
        cmpx #WINDOW+$1000
        bne .dots
        incb
        cmpb #$1A
        bne .page
        ldd #$090A
        std COLOURS
        ldd #$0C0F
        std COLOURS+2
        ldx #narrow
        jsr crtc
        ldx #modes
.mode:  lda ,x+
        beq .modes
        cmpa #$34
        bne .set2
        pshs a,x
        ldx #fine
        jsr crtc
        puls a,x
.set2:  anda #$FE
        sta PIA2+2
        lda #12
        jsr hold
        bra .mode
.modes: ldx #wide
        jsr crtc
        lda #$28
        sta PIA2+2
        lda #14
        ldx #t_ready
        jsr line

; ---- the ten rows of keys ----
keys:   lda #15
        ldx #t_keys
        jsr line
        ldb #10                 ; a nought goes through the row shifter
        lda #$10
        sta PIA0+2
.ones:  bsr row
        decb
        bne .ones
        clr PIA0+2
        bsr row
        lda #10
        sta ROW
        lda #$10
.row:   sta PIA0+2
        bsr row
        clrb
        pshs b
        ldb #7
.bit:   clr PIA0+2
        lda #$10
        sta PIA0+2
        lda PIA0+2
        anda #$20
        adda #$FF               ; to the carry
        rol ,s
        decb
        bne .bit
        puls a
        jsr hex
        lda #' '
        jsr put
        lda #$10
        dec ROW
        bne .row
        bra keys
row:    pshs a
        lda #$3C
        sta PIA0+3
        lda #$34
        sta PIA0+3
        puls a,pc

; A pictures
hold:   tst PIA2+2
.wait:  pshs a
.look:  lda PIA2+3
        anda #$40
        beq .look
        puls a
        deca
        bne hold
        rts

; the 6845's registers from X
crtc:   clrb
.next:  lda ,x+
        stb CRTC
        sta CRTC+1
        incb
        cmpb #16
        bne .next
        rts

put:    pshs b
        ldb #$38
        stx NUMBER
        ldx CURSOR
        std ,x++
        stx CURSOR
        pshs a                  ; and the code alone, for whoever reads the memory
        tfr x,d
        suba #$20
        lsra
        rorb
        addd #COPY
        tfr d,x
        puls a
        sta ,x
        ldx NUMBER
        puls b,pc

second: orcc #$50               ; the second processor's program
        ldd #0
.count: addd #1
        cmpd #$1000
        bne .count
        ldd #$5AC3
        std MARK
.stay:  bra .stay

firq:   inc LINES+1
        bne .same
        inc LINES
.same:  tst PIA0+2
none:   rti

        include "../common/text6809.asm"

wide:   db 111,80,88,$28,30,2,25,27,$50,9,$20,0,$10,0,0,0
narrow: db 55,40,44,$24,38,0,32,35,0,7,$20,0,$10,0,0,0
fine:   db 111,80,88,$28,38,0,32,35,0,7,$20,0,$10,0,0,0
modes:  db 1,$14,$10,$34,$30,$20,0      ; sixteen colours, two, four, and then twice as many dots

t_title: db "VITRINE TESTS THE DRAGON BETA",0
t_ram:  db "RAM ",0
t_pages: db " PAGES OF 4K ",0
t_loops: db "LOOPS ",0
t_lines: db " LINES ",0
t_second: db "SECOND 6809 ",0
t_serial: db "SERIAL ",0
t_disk: db "DISK ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0

        org $FFF0
        dwbe none,none,none,firq,none,none,none,start
