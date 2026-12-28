; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own Super Game Boy: 32K for the console's side of the ICD2, with sgbgame.asm as the Game Boy's cartridge. It
; takes the cartridge's header from the six messages that come first, says the title's first eight letters, gives the
; Game Boy both controllers when it asks for two players, and shows its picture. What the game answers is in the last two
; lines: the players that it has seen, their buttons up to now, and how often it has told.
        cpu 65816
MSG     equ $20                 ; sixteen bytes
COUNT   equ $30
SUM     equ $31
WRONG   equ $32
ROW     equ $34                 ; of the ICD2's four, the next one to take
PLACE   equ $36
LOGAT   equ $38
TURN    equ $3A
NOW     equ $3C
BLANKED equ $3E
FRESH   equ $3F                 ; an answer to show
INDEX   equ $40
PADAT   equ $42
CONTROL equ $44
LOG     equ $1000
ANSWER  equ LOG+$80
PICTURE equ $2000               ; 18 rows of 320 bytes, in the second 64K
TEXTMAP equ $7400
GAMEMAP equ $7000
TEXTAT  equ $2000

        org $8000
start:  sei
        clc
        xce
        rep #$38
        ldx #$1FFF
        txs
        lda #$0000
        tcd
        sep #$20
        phk
        plb
        lda #$80
        sta $2100
        stz $4200
        stz $420B
        stz $420C
        ldx #$2101
.quiet: stz $0000,x
        stz $0000,x
        inx
        cpx #$2134
        bne .quiet
        ldx #$0000
.clear: stz $0000,x
        inx
        cpx #$1F00
        bne .clear

        lda #$80
        sta $2115
        ldx #$0000
        stx $2116
        ldy #$0000
.vclear: sty $2118
        inx
        cpx #$8000
        bne .vclear
        ldx #TEXTAT+$100
        stx $2116
        ldx #$0000
.font:  lda letters,x
        sta $2118
        stz $2119
        inx
        cpx #$0200
        bne .font
; the Game Boy's picture: tiles from 1 on, twenty in a row
        lda #1
        sta INDEX
        ldx #GAMEMAP+$A6
.rows:  stx $2116
        ldy #$0014
.tiles: rep #$20
        lda INDEX
        sta $2118
        inc INDEX
        sep #$20
        dey
        bne .tiles
        rep #$20
        txa
        clc
        adc #$0020
        tax
        sep #$20
        cpx #GAMEMAP+$A6+18*32
        bne .rows

        stz $2121
        ldx #$0000
.greys: lda greys,x
        sta $2122
        inx
        cpx #$0008
        bne .greys
        lda #33
        sta $2121
        lda #$FF
        sta $2122
        lda #$7F
        sta $2122
        stz $2105               ; four layers of four colours
        lda #hi(GAMEMAP)
        sta $2107
        lda #hi(TEXTMAP)
        sta $2108
        lda #$20                ; the second's letters
        sta $210B
        lda #$03
        sta $212C
        lda #$FF                ; each layer is a line late
        sta $210E
        sta $210E
        sta $2110
        sta $2110
        ldx #LOG
        stx LOGAT
        ldx #TEXTMAP+$22
        stx PLACE
        ldx #t_title
        jsr print
        lda $600F
        cmp #$21
        beq .there
        inc WRONG
.there: lda WRONG
        jsr verdict

; ---- the Game Boy starts, and sends its cartridge's header ----
        lda #$FF
        sta $6004
        sta $6005
        sta $6006
        sta $6007
        lda #$01
        sta $6003
        lda #$81
        sta CONTROL
        sta $6003
        ldx #t_header
        jsr print
        stz WRONG
        stz COUNT
.header: jsr message
        lda COUNT               ; F1, F3 and so on to FB
        asl a
        clc
        adc #$F1
        cmp MSG
        beq .number
        inc WRONG
.number: stz SUM
        ldx #$000D
.add:   lda MSG+2,x
        clc
        adc SUM
        sta SUM
        dex
        bpl .add
        lda SUM
        cmp MSG+1
        beq .sum
        inc WRONG
.sum:   lda COUNT
        cmp #3                  ; the title's begin
        bne .other
        ldx #$0000
.title: lda MSG+8,x
        phx
        jsr letter
        plx
        inx
        cpx #$0008
        bne .title
.other: inc COUNT
        lda COUNT
        cmp #6
        bne .header
        lda WRONG
        jsr verdict
        lda #$0F
        sta $2100
        lda #$01                ; the controllers are read by themselves
        sta $4200
        lda $6000
        and #3
        sta ROW

; ---- for ever: the picture's rows, the game's messages, and in the blank what there is to show ----
again:  lda $6000
        sta NOW
        and #3
        cmp ROW
        beq .none
        sec                     ; how many rows ago the next one was
        sbc ROW
        and #3
        sta INDEX
        lda NOW
        lsr a
        lsr a
        lsr a
        sec
        sbc INDEX
        bcs .inside             ; the last picture's
        clc
        adc #18
.inside: cmp #18
        bcs .skip
        rep #$20
        and #$00FF
        asl a
        tax
        lda places,x
        sta $2181
        sep #$20
        lda #$01
        sta $2183
        lda ROW
        sta $6001
        ldx #$8008              ; from one place to the RAM's port
        stx $4300
        ldx #$7800
        stx $4302
        stz $4304
        ldx #$0140
        stx $4305
        lda #$01
        sta $420B
.skip:  lda ROW
        inc a
        and #3
        sta ROW
        bra again
.none:  lda $6002
        beq .quiet
        jsr take
        jsr obey
.quiet: lda $4212
        bmi .blank
        stz BLANKED
        bra again
.blank: lda BLANKED
        bne again
        inc BLANKED
        inc TURN
        lda TURN
        and #3
        cmp #2
        bcs .text
; half of the picture
        rep #$20
        and #$0001
        asl a
        tax
        lda halves,x
        sta $4302
        lda targets,x
        sta $2116
        sep #$20
        lda #$7F
        sta $4304
        ldx #$1801
        stx $4300
        ldx #$0B40
        stx $4305
        lda #$80
        sta $2115
        lda #$01
        sta $420B
        jmp again
.text:  bne .pads
        lda FRESH
        beq .pads
        stz FRESH
        jsr answer
.pads:  lda $4212
        lsr a
        bcs .pads
        ldx $4218
        ldy #$6004
        jsr give
        ldx $421A
        ldy #$6005
        jsr give
        jmp again

; the buttons in X, as the Game Boy has them and 0 for a pressed one, to the register in Y
give:   rep #$20
        txa
        sta PADAT
        sep #$20
        lda #$00
        ldx #$0000
.each:  rep #$20
        pha
        lda PADAT
        and buttons,x
        beq .up
        pla
        sec
        bra .in
.up:    pla
        clc
.in:    sep #$20
        rol a
        inx
        inx
        cpx #$0010
        bne .each
        eor #$FF
        sta $0000,y
        rts

message: lda $6002
        beq message
take:   ldx #$000F
.byte:  lda $7000,x
        sta MSG,x
        dex
        bpl .byte
        rts

; 89h: with how many players; A1h: the game's answers
obey:   lda MSG
        cmp #$89
        bne .other
        lda MSG+1
        and #3
        asl a
        asl a
        asl a
        asl a
        ora #$81
        sta CONTROL
        sta $6003
.done:  rts
.other: cmp #$A1
        bne .done
        lda #1
        sta FRESH
        rts

answer: ldx #ANSWER
        stx LOGAT
        ldx #TEXTMAP+$302
        stx PLACE
        ldx #t_players
        jsr print
        lda MSG+1
        jsr hex
        ldx #t_buttons
        jsr print
        lda MSG+2
        jsr hex
        lda #' '
        jsr letter
        lda MSG+3
        jsr hex
        lda #' '
        jsr letter
        lda MSG+4
        jmp hex

print:  lda $0000,x
        beq .done
        inx
        cmp #10
        beq .line
        phx
        jsr letter
        plx
        bra print
.line:  rep #$20
        lda PLACE
        and #$FFE0
        clc
        adc #$0022
        sta PLACE
        sep #$20
        bra print
.done:  rts
letter: ldy LOGAT
        sta $0000,y
        iny
        sty LOGAT
        ldy PLACE
        sty $2116
        sta $2118
        stz $2119
        iny
        sty PLACE
        rts
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr digit
        pla
digit:  and #$0F
        cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
        bra letter
verdict: ldx #t_good
        cmp #$00
        beq .good
        ldx #t_bad
.good:  jmp print
none:   rti

greys:  dw $7FFF,$56B5,$294A,$0000
halves: dw $2000,$2B40
targets: dw $0008,$05A8
places: dw $2000,$2140,$2280,$23C0,$2500,$2640,$2780,$28C0,$2A00
        dw $2B40,$2C80,$2DC0,$2F00,$3040,$3180,$32C0,$3400,$3540
; start, select, B, A, down, up, left, right: the first goes to the highest bit
buttons: dw $1000,$2000,$8000,$0080,$0400,$0800,$0200,$0100
t_title: db "VITRINE SUPER GAME BOY  ",0
t_header: db 10,"HEADER  ",0
t_players: db "PLAYERS ",0
t_buttons: db 10,"BUTTONS ",0
t_good: db " GOOD",0
t_bad:  db " BAD",0
letters: font 8

        org $FFB0
        db "VI","VITR",0,0,0,0,0,0,0,0,0,0
        db "VITRINE SGB TEST     "
        db $20,$E3,$05,$00,$01,$33,$00
        dw $FFFF,$0000
        dw 0,0,none,none,none,none,none,none
        dw 0,0,none,none,none,none,start,none
