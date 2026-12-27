; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own system ROM for the Polys: 4K at $F000. The four ROMs of BASIC lie in the user's memory, and this only looks at
; a byte of each. The words are on the first page of teletext.

        cpu 6809
        include "../common/names6809.asm"
VIDEO   equ $E000
SERIAL  equ $E004
KEYBOARD equ $E00C
SELECT  equ $E014
DISK    equ $E018
TIMER   equ $E020
NETWORK equ $E030
USER    equ $E040
MAP     equ $E050
SCREEN  equ $E800
SECOND  equ $EC00
COLUMNS equ 40
RAMSTART equ 0
RAMEND  equ $C000
WINDOW  equ $C000
MOVED   equ $0500
MESSAGE equ $0600
KEY     equ $90

        org $F000
start:  orcc #$50
        ldx #MAP                ; the first six pages of 8K in their places
        ldd #$0F06
.map:   sta ,x+
        deca
        decb
        bne .map
        lda #7                  ; and page 8 in the window
        sta ,x
        include "../common/ram6809.asm"
        lds #$0400
        clra
        tfr a,dp
        ldb #7                  ; pages 8 to 15
.page:  stb MAP+6
        ldx #WINDOW+$2000
        stx LIMIT
        ldx #WINDOW
        jsr ramtest
        decb
        bpl .page
        pshs y

        ldx #VIDEO              ; both ports out
        clr 1,x
        clr 3,x
        ldd #$FF04
        sta ,x
        sta 2,x
        stb 1,x
        stb 3,x
        ldd #$8841              ; both pages of words, on blue
        sta ,x
        stb 2,x
        ldx #KEYBOARD           ; all in
        clr 1,x
        clr 3,x
        clr ,x
        clr 2,x
        stb 1,x
        lda #4
        sta 3,x
        ldx #TIMER              ; the first timer goes round in 20000 cycles
        lda #1
        sta 1,x
        lda #$42
        sta ,x
        ldd #19999
        std 2,x

        ldx #SCREEN
        lda #' '
.clear: sta ,x+
        cmpx #SCREEN+$800
        bne .clear
        clra
        ldx #t_title
        jsr line
        lda #2
        ldx #t_ram
        jsr line
        puls y
        jsr verdict
        lda #3
        ldx #t_basic
        jsr line
        lda #9                  ; BASIC's pages are 6 and 7
.rom:   sta MAP+6
        pshs a
        lda WINDOW
        jsr put
        lda WINDOW+$1000
        jsr put
        puls a
        deca
        cmpa #8
        beq .rom

        lda #4                  ; a part of the program goes on in the user's mode
        ldx #t_user
        jsr line
        lda #6
        sta MAP+7
        ldx #user
        ldu #MOVED
.copy:  lda ,x+
        sta ,u+
        cmpx #userend
        bne .copy
        ldy #1
        jsr MOVED
        jsr verdict

        lda #5
        ldx #t_loops
        jsr line
        jsr tick
        ldx #0
.count: leax 1,x
        lda TIMER+1
        bita #1
        beq .count
        tfr x,d
        jsr hexword
        lda #6
        ldx #t_irq
        jsr line
        jsr tick
        ldy #2
        andcc #$EF
        lda #3
.wait:  ldx #2083               ; two interrupts, if they come
.pass:  leax -1,x
        bne .pass
        deca
        bne .wait
        orcc #$10
        cmpy #0
        jsr verdict

        lda #7
        ldx #t_serial
        jsr line
        lda #3
        sta SERIAL
        lda #$15
        sta SERIAL
        lda SERIAL
        jsr hex
        lda #8
        ldx #t_disk
        jsr line
        clr SELECT
        lda #$5A
        sta DISK+1
        mul
        mul
        lda DISK+1
        jsr hex
        lda #9
        ldx #t_server
        jsr line
        jsr network

        lda #10
        ldx #t_sound
        jsr line
        clr TIMER+1             ; the third timer's output
        lda #$82
        sta TIMER
        lda #1
        sta TIMER+1
        lda #$08
        sta VIDEO
        ldx #100
.tone:  stx TIMER+6
        lda #10
        jsr hold
        tfr x,d
        addd ,x
        leax 150,x
        cmpx #700
        bcs .tone
        lda #$88
        sta VIDEO
        ldx #t_done
        jsr print

        ldx #0                  ; colours and blocks of teletext on the second page
.codes: tfr x,d
        tfr b,a
        anda #$7F
        sta SECOND+520,x
        leax 1,x
        cmpx #240
        bne .codes
        lda #20
        jsr hold
        ldx #$4000              ; the pages of dots
        ldu #$8000
.dots:  tfr x,d
        mul
        eorb #$C5
        stb ,x+
        rolb
        stb ,u+
        cmpx #$6000
        bne .dots
        ldx #modes
.mode:  ldd ,x++
        beq .ready
        sta VIDEO
        stb VIDEO+2
        lda #12
        jsr hold
        bra .mode
.ready: ldd #$8841
        sta VIDEO
        stb VIDEO+2
        lda #22
        ldx #t_ready
        jsr line

keys:   ldd #SCREEN+22*COLUMNS+10
        std CURSOR
        lda KEYBOARD+2
        bmi .down
        clra
.down:  jsr hex
        bra keys

; A times 20000 cycles
hold:   bsr tick
        deca
        bne hold
        rts
tick:   pshs a
.wait:  lda TIMER+1
        bita #1
        beq .wait
        lda TIMER+2             ; reading the counter is the answer
        puls a,pc
irq:    lda TIMER+1
        bita #1
        beq .other
        lda TIMER+2
        leay -1,y
        sty 6,s                 ; the one that the program gets back
.other: rti

; what the server says
network: lda #$C1
        sta NETWORK
        clr NETWORK+2
        lda #$1E
        sta NETWORK+6
        lda #$80
        sta NETWORK
        clr NETWORK+2
        ldx #0
.start: leax 1,x                ; until a frame begins
        beq .none
        lda NETWORK+2
        bita #1
        beq .start
        lda NETWORK+4
        lda #$20
        sta NETWORK+2
        ldu #MESSAGE
        ldx #0
.byte:  leax 1,x
        beq .none
        lda NETWORK+2
        bita #$82
        beq .byte
        ldb NETWORK+4
        stb ,u+
        bita #2
        beq .byte
        ldx #MESSAGE
        jmp print
.none:  ldx #t_none
        jmp print

; ---- runs at MOVED ----
user:   sta USER
        nop
        nop
        lda #$5A                ; now there is RAM instead of this ROM and the ports
        sta $F123
        lda $F123
        cmpa #$5A
        bne .bad
        leay -1,y
.bad:   swi                     ; and that is over
        rts
userend:
none:   rti

put:    pshs x
        ldx CURSOR
        sta ,x+
        stx CURSOR
        puls x,pc
        include "../common/text6809.asm"

modes:  db $88,$00, $A8,$20, $AA,$20, $B8,$40, $EC,$57, $E8,$73, 0,0
t_title: db "VITRINE TESTS THE POLY",0
t_ram:  db "RAM 112K ",0
t_basic: db "BASIC ",0
t_user: db "USER MODE ",0
t_loops: db "LOOPS ",0
t_irq:  db "IRQ ",0
t_serial: db "SERIAL ",0
t_disk: db "DISK ",0
t_server: db "SERVER ",0
t_sound: db "SOUND ",0
t_done: db "DONE",0
t_none: db "NONE",0
t_ready: db "READY KEY ",0

        org $FFF0
        dwbe none,none,none,none,irq,none,none,start
