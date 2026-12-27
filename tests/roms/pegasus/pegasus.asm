; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own monitor for the Aamber Pegasus, 4K at $F000. The processor makes the picture: an interrupt a field, and then for
; each line it runs through $F600 to $F7FF, whose instructions do nothing but have their addresses fetch the characters.
; The words are in the picture's own memory at $BE00, 32 to a row.

        cpu 6809
        include "../common/names6809.asm"
SCREEN  equ $BE00
COLUMNS equ 32
RAMSTART equ $B000
RAMEND  equ $C000
STACK   equ $BE00
FIELDS  equ $86
FAULTS  equ $88
WANTED  equ $8A
SHAPES  equ $E200               ; the picture's place chooses the character, port A the line
USER    equ $E400
DATA_A  equ $E600               ; the keyboard's columns, and a character's line
CONTROL_A equ $E601
DATA_B  equ $E602
CONTROL_B equ $E603
OFF     equ $01                 ; port B: the picture; whose characters; and which half of the keys
OURS    equ $02
LOW     equ $08

        org $F000
start:  orcc #$50
        include "../common/ram6809.asm"
        lda #$B0
        tfr a,dp
        lds #STACK
        sty FAULTS
        clr CONTROL_A
        clr CONTROL_B
        lda #$FF
        sta DATA_A
        lda #OFF|LOW
        sta DATA_B
        lda #$3C                ; the registers' data, and no interrupt from the field yet
        sta CONTROL_A
        lda #$34
        sta CONTROL_B
        lda #OFF
        sta DATA_B

        ldy #0                  ; the characters' own memory: each place of the picture shows another
        ldx #SCREEN
        clra
.places: sta ,x+
        inca
        bpl .places
        lda #$F0
.line:  sta DATA_A
        ldx #SHAPES
        ldb #$35
.write: jsr mixed
        sta ,x+
        cmpx #SHAPES+128
        bne .write
        lda DATA_A
        inca
        bne .line
        lda #$F0
.again: sta DATA_A
        ldb #$35
        ldx #SHAPES
.read:  jsr mixed
        cmpa ,x+
        beq .right
        leay 1,y
.right: cmpx #SHAPES+128
        bne .read
        lda DATA_A
        inca
        bne .again
        lda #$F0                ; and then our letters upside down in it, for later
.turn:  sta DATA_A
        sta LIMIT
        ldx #SHAPES
        ldu #letters
        coma
        anda #$0F
        leau a,u
.copy:  lda ,u
        leau 16,u
        sta ,x+
        cmpx #SHAPES+128
        bne .copy
        lda LIMIT
        inca
        bne .turn
        pshs y

        ldx #SCREEN
.clear: lda #' '|$80
        sta ,x+
        cmpx #SCREEN+512
        bne .clear
        ldd #0
        std FIELDS
        lda #OFF-1              ; the picture, and its interrupt
        sta DATA_B
        lda #$3C
        sta CONTROL_B
        andcc #$BF

        ldx #t_title
        clra
        jsr line
        ldx #t_ram
        lda #2
        jsr line
        ldy FAULTS
        jsr verdict
        ldx #t_more             ; the expansion
        lda #3
        jsr line
        ldx #$5000
        ldd #$5AA5
        std ,x
        ldy #0
        cmpd ,x
        bne .none
        ldy #$B000
        sty LIMIT
        ldy #0
        jsr ramtest
        jsr verdict
        bra .shapes
.none:  ldx #t_none
        jsr print
.shapes: ldx #t_shapes
        lda #4
        jsr line
        puls y
        jsr verdict
        ldx #t_user             ; the free port's directions and its two sides
        lda #5
        jsr line
        ldy #0
        clr USER+1
        clr USER+3
        ldd #$FF5A
        sta USER
        sta USER+2
        lda #4
        sta USER+1
        sta USER+3
        stb USER
        comb
        stb USER+2
        cmpb USER+2
        beq .b_good
        leay 1,y
.b_good: comb
        cmpb USER
        beq .a_good
        leay 1,y
.a_good: jsr verdict
        ldx #t_loops
        lda #6
        jsr line
        lda #1
        jsr wait
        ldx FIELDS
        ldy #0
.count: leay 1,y
        cmpx FIELDS
        beq .count
        tfr y,d
        jsr hexword

        ldx #t_tape             ; a tone to the recorder
        lda #7
        jsr line
        ldy #200
.tone:  lda #$34
        sta CONTROL_A
        ldb #60
.high:  decb
        bne .high
        lda #$3C
        sta CONTROL_A
        ldb #60
.low:   decb
        bne .low
        leay -1,y
        bne .tone
        ldx #t_done
        jsr print
        lda #OURS               ; the letters from the memory for a second
        sta DATA_B
        lda #50
        jsr wait
        clr DATA_B
        ldx #SCREEN+13*32       ; every sign that there is
        lda #' '
.signs: sta ,x+
        inca
        cmpa #$60
        bne .signs
        ldx #t_ready
        lda #9
        jsr line

keys:   ldx #t_keys
        lda #10
        jsr line
        ldb #$FE
.row:   orcc #$50               ; the picture uses the same port
        stb DATA_A
        lda DATA_B
        andcc #$BF
        lsra
        lsra
        lsra
        lsra
        jsr digit
        orcc #$50
        stb DATA_A
        lda #LOW
        sta DATA_B
        lda DATA_B
        clr DATA_B
        andcc #$BF
        lsra
        lsra
        lsra
        lsra
        jsr digit
        orcc #1
        rolb
        bcs .row
        bra keys
digit:  jmp hex.digit

; the next byte of a pattern, in A, from B
mixed:  tfr b,a
        addb #$1D
        adcb #0
        rts

; A fields
wait:   ldx FIELDS
.same:  cmpx FIELDS
        beq .same
        deca
        bne wait
        rts

; ---- the picture: 256 lines of exactly 64 cycles ----
firq:   pshs a,b,x,y
        lda #$34
        sta CONTROL_B
        lda #$3C
        sta CONTROL_B
        inc FIELDS+1
        bne .same
        inc FIELDS
.same:  ldx #row0
        ldy #back
        ldd #$FF20
        bra next
back:   deca                    ; the line's number goes down
        cmpa #$EF
        beq .row
        nop
        nop
        nop
        nop
        nop
        brn next
        bra next
.row:   lda #$FF
        abx                     ; the next 32 characters
        cmpx #row0+512
        beq shown
        nop
        nop
next:   sta DATA_A
        jmp ,x
shown:  puls a,b,x,y
        rti

; the character A at CURSOR, white
put:    pshs x,a
        ldx CURSOR
        ora #$80
        sta ,x+
        stx CURSOR
        puls x,a,pc

        include "../common/text6809.asm"
t_title: db "VITRINE TESTS THE PEGASUS",0
t_ram:  db "RAM B000 TO C000 ",0
t_more: db "RAM 5000 TO B000 ",0
t_none: db "NONE",0
t_shapes: db "CHARACTERS ",0
t_user: db "USER PORT ",0
t_loops: db "LOOPS A FIELD ",0
t_tape: db "TAPE OUTPUT ",0
t_done: db "DONE",0
t_ready: db "READY",0
t_keys: db "KEYS ",0

        ds $F600-$,$FF
; 30 characters of `cmpa #cmpa`, two cycles for every two, and then two more of a jump
row0:
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
        db $81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$81,$6E,$A4
letters: ds 512,0
        font 16
        ds $FFF0-$,0
        dwbe start,start,start,firq,start,start,start,start
