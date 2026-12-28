; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Super Nintendo: 32K in the lower map, without RAM. It says:
;   RAM, VIDEO, COLOURS, OBJECTS  what it wrote is there again, in each of the console's memories
;   SUMS        199 times 165, 51234 over 199 and what is left, and -1234 times 77 by the picture chip
;   DMA         256 bytes by way of the RAM's port and the picture's memory and back
;   LOOPS       between two pictures, from the slow bank and from the fast one
;   IRQ         in eight pictures, and the line and dot where the last one came
;   SOUND       what the sound unit's program answers: its RAM, and its timer's ticks in 32 pictures
;   PADS        the buttons of both controllers that have been held, until each one was
; The picture has the text in the third layer, waves in the first (a copy for each line), objects as they are and turned,
; a fall of colour behind, and below them the turned layer of mode 7. The sound unit goes on playing.
        cpu 65816
TICKS   equ $10                 ; the blank's interrupts
IRQS    equ $12
HPOS    equ $14
VPOS    equ $16
PLACE   equ $18                 ; in the picture's memory, where text goes
LOGAT   equ $1A
WRONG   equ $1C
COUNT   equ $1E
SEEN1   equ $20
SEEN2   equ $22
KEEP    equ $24
BADS    equ $26                 ; the four memories'
LOG     equ $1000               ; what is said, for the tests
COPY    equ $3000
WAVES   equ $3400
MODE    equ $3800               ; the lines' modes, and behind it the waves' table
TEXTMAP equ $5800
WAVEMAP equ $5C00
SOUNDAT equ $0500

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

; the RAM: every word but the first 8K's
        rep #$20
        stz WRONG
        ldx #$0000
.fill7F: txa
        eor #$A55A
        sta long:$7F0000,x
        inx
        inx
        bne .fill7F
        ldx #$2000
.fill7E: txa
        sta long:$7E0000,x
        inx
        inx
        bne .fill7E
.read7F: txa
        eor #$A55A
        cmp long:$7F0000,x
        beq .same7F
        inc WRONG
.same7F: inx
        inx
        bne .read7F
        ldx #$2000
.read7E: txa
        cmp long:$7E0000,x
        beq .same7E
        inc WRONG
.same7E: inx
        inx
        bne .read7E
        lda WRONG
        pha
; and it is empty again
        lda #$0000
.empty: sta long:$7E0000,x
        inx
        inx
        cpx #$1F00
        bne .empty
        ldx #$2000
.empty2: sta long:$7E0000,x
        inx
        inx
        bne .empty2
        pla
        beq .good
        lda #$0001
.good:  sta BADS
        lda #LOG
        sta LOGAT
        lda #TEXTMAP+$22
        sta PLACE

; the picture's memory: a number in each word
        stz WRONG
        sep #$20
        lda #$80
        sta $2115
        ldx #$0000
        stx $2116
.vfill: stx $2118
        inx
        cpx #$8000
        bne .vfill
        ldx #$0000
        stx $2116
        ldy $2139               ; the first read only fetches
.vread: cpx $2139
        beq .vsame
        jsr wrong
.vsame: inx
        cpx #$8000
        bne .vread
        lda WRONG
        sta BADS+1
; empty: 64K at once, which takes longer than a picture
        ldx #$0000
        stx $2116
        ldx #zero
        ldy #$0000
        lda #$09                ; two registers, from one place
        jsr to_video
; the colours
        stz WRONG
        stz $2121
        ldx #$0000
.cfill: txa
        eor #$5A
        sta $2122
        lsr a
        sta $2122
        inx
        cpx #$0100
        bne .cfill
        stz $2121
        ldx #$0000
.cread: txa
        eor #$5A
        cmp $213B
        beq .csame
        jsr wrong
.csame: lsr a
        sta COUNT
        lda $213B
        and #$7F
        cmp COUNT
        beq .csame2
        jsr wrong
.csame2: inx
        cpx #$0100
        bne .cread
        lda WRONG
        sta BADS+2
; the objects
        stz WRONG
        ldx #$0000
        stx $2102
.ofill: txa
        eor #$C3
        sta $2104
        inx
        cpx #$0220
        bne .ofill
        ldx #$0000
        stx $2102
.oread: txa
        eor #$C3
        cmp $2138
        beq .osame
        jsr wrong
.osame: inx
        cpx #$0220
        bne .oread
        lda WRONG
        sta BADS+3

; the letters, two bits a dot with one of them on
        ldx #$4100
        stx $2116
        ldx #$0000
.font:  lda letters,x
        sta $2118
        stz $2119
        inx
        cpx #$0200
        bne .font
; the map's spaces
        ldx #TEXTMAP
        stx $2116
        ldy #$2020
        ldx #$0400
.space: sty $2118
        dex
        bne .space

        ldx #t_title
        jsr print
        ldx #t_ram
        jsr print
        lda BADS
        jsr verdict
        ldx #t_video
        jsr print
        lda BADS+1
        jsr verdict
        ldx #t_colors
        jsr print
        lda BADS+2
        jsr verdict
        ldx #t_objects
        jsr print
        lda BADS+3
        jsr verdict
        ldx #t_sums
        jsr print

; sums
        lda #199
        sta $4202
        lda #165
        sta $4203
        nop
        nop
        nop
        nop
        lda $4217
        jsr hex
        lda $4216
        jsr hex
        jsr gap
        ldx #51234
        stx $4204
        lda #199
        sta $4206
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        lda $4215
        jsr hex
        lda $4214
        jsr hex
        jsr gap
        lda $4216
        jsr hex
        jsr gap
        lda #$2E                ; -1234 is FB2E
        sta $211B
        lda #$FB
        sta $211B
        lda #77
        sta $211C
        lda $2136
        jsr hex
        lda $2135
        jsr hex
        lda $2134
        jsr hex

; copies: the ROM to the RAM's port, from there to the picture's memory, and back
        ldx #t_dma
        jsr print
        ldx #COPY
        stx $2181
        stz $2183
        stz $4300
        lda #$80
        sta $4301
        ldx #$8000
        stx $4302
        stz $4304
        ldx #$0100
        stx $4305
        lda #$01
        sta $420B
        ldx #$7000
        stx $2116
        ldx #COPY
        ldy #$0100
        lda #$01
        jsr to_video
        ldx #$7000
        stx $2116
        ldy $2139
        lda #$81                ; the other way
        sta $4300
        lda #$39
        sta $4301
        ldx #COPY+$200
        stx $4302
        ldx #$0100
        stx $4305
        lda #$01
        sta $420B
        stz WRONG
        ldx #$0000
.dread: lda $8000,x
        cmp COPY+$200,x
        beq .dsame
        jsr wrong
.dsame: inx
        cpx #$0100
        bne .dread
        lda WRONG
        jsr verdict

; time
        ldx #t_loops
        jsr print
        lda $4210
        lda #$80
        sta $4200
        jsr loops
        jsr gap
        lda #$01
        sta $420D
        jsl loops_fast+$800000
        stz $420D
        lda #lo(100)
        sta $4207
        sta $4209
        stz $4208
        stz $420A
        ldx #$0000
        stx IRQS
        lda #$B0
        sta $4200
        cli
        ldy #8
.eight: jsr frame
        dey
        bne .eight
        sei
        lda #$80
        sta $4200
        ldx #t_irq
        jsr print
        lda IRQS
        jsr hex
        jsr gap
        lda VPOS
        jsr hex
        jsr gap
        lda HPOS
        jsr hex

; the sound unit: its own program takes ours
        ldx #t_sound
        jsr print
        ldx #$BBAA
.ready: cpx $2140
        bne .ready
        ldx #SOUNDAT
        stx $2142
        lda #$01
        sta $2141
        lda #$CC
        sta $2140
.begun: cmp $2140
        bne .begun
        ldx #$0000
.send:  lda sound,x
        sta $2141
        txa
        sta $2140
.taken: cmp $2140
        bne .taken
        inx
        cpx #sound_end-sound
        bne .send
        ldx #SOUNDAT
        stx $2142
        stz $2141
        txa
        lda #lo(sound_end-sound+1)
        sta $2140
.runs:  lda $2142               ; G or B
        beq .runs
        cmp #'?'
        bcc .runs
        jsr letter
        jsr gap
        jsr frame
        lda $2143
        sta KEEP
        ldy #32
.wait:  jsr frame
        dey
        bne .wait
        lda $2143
        sec
        sbc KEEP
        jsr hex
        ldx #t_pads
        jsr print

; the picture
        jsr picture
        jsr frame
        lda #$0F
        sta $2100
        lda #$0E                ; three copies for the lines
        sta $420C
        lda #$81
        sta $4200
        ldx PLACE
        stx KEEP
        ldx #$0000
        stx SEEN1
        stx SEEN2
.forever: jsr frame
        ldx KEEP
        stx PLACE
        ldx #LOG+$200
        stx LOGAT
.busy:  lda $4212               ; until all have been read
        and #$01
        bne .busy
        rep #$20
        lda $4218
        ora SEEN1
        sta SEEN1
        lda $421A
        ora SEEN2
        sta SEEN2
        sep #$20
        lda SEEN1+1
        jsr hex
        lda SEEN1
        jsr hex
        jsr gap
        lda SEEN2+1
        jsr hex
        lda SEEN2
        jsr hex
        ldx #$FFF0
        cpx SEEN1
        bne .forever
        cpx SEEN2
        bne .forever
        ldx #t_all
        jsr print
        bra .forever

; ---- in the blank ----
frame:  lda TICKS
.wait:  cmp TICKS
        beq .wait
        rts

blank:  rep #$20
        pha
        sep #$20
        lda $4210
        rep #$20
        inc TICKS
        pla
        rti
        sep #$20

place:  rep #$20
        pha
        sep #$20
        lda $4211
        lda $2137
        lda $213C
        sta HPOS
        lda $213D
        sta VPOS
        lda $213F
        rep #$20
        inc IRQS
        pla
none:   rti
        sep #$20

; the loops between two pictures
loops_fast: jsr loops
        rtl
loops:  jsr frame
        ldx #$0000
        lda TICKS
.loop:  inx
        cmp TICKS
        beq .loop
        stx COUNT
        lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

wrong:  inc WRONG               ; 255 at most
        bne .done
        dec WRONG
.done:  rts

; Y bytes from X to the picture's memory, in the way that A tells
to_video: sta $4300
        lda #$18
        sta $4301
        stx $4302
        stz $4304
        sty $4305
        lda #$01
        sta $420B
        rts

; ---- text ----
print:  lda $0000,x
        beq .done
        inx
        cmp #10
        beq .line
        jsr letter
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
gap:    lda #' '
letter: ldy LOGAT
        sta $0000,y
        iny
        sty LOGAT
        ldy PLACE
        sty $2116
        sta $2118
        lda #$20
        sta $2119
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

; ---- the picture ----
picture:
        ldx #$0000
        stx $2116
        stz $2115               ; the lower bytes are mode 7's map: tiles 0 and 1 in turn
        ldy #$0000
.map7:  tya
        and #$01
        sta KEEP
        rep #$20
        tya
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        sep #$20
        and #$01
        eor KEEP
        sta $2118
        iny
        cpy #$4000
        bne .map7
        ldx #$0000
        stx $2116
        lda #$80
        sta $2115               ; and the upper ones its tiles, a colour for each dot
.tile7: txa
        and #$3F
        ora #$40
        sta $2119
        inx
        cpx #$0040
        bne .tile7
.tile71: lda #$05
        sta $2119
        inx
        cpx #$0080
        bne .tile71

        ldx #$5010              ; the waves' tile, the first after an empty one
        jsr shape
        ldx #$6000              ; and the same four times for the objects
        jsr shape
        ldx #$6010
        jsr shape
        ldx #$6100
        jsr shape
        ldx #$6110
        jsr shape
        ldx #WAVEMAP+17*32
        stx $2116
        ldx #96
.wmap:  lda #$01
        sta $2118
        txa
        and #$04
        sta $2119
        dex
        bne .wmap

; the colours: 128 of them from a sum
        stz $2121
        ldx #$0000
.colors: txa
        asl a
        asl a
        asl a
        ora colors,x
        cpx #$0040
        bcc .low
        txa
        asl a
.low:   sta $2122
        txa
        eor #$3F
        lsr a
        sta $2122
        inx
        cpx #$0080
        bne .colors
        stz $2121
        lda #$00
        sta $2122
        sta $2122
        lda #$FF                ; the letters
        sta $2122
        lda #$7F
        sta $2122
        lda #$81
        sta $2121
        ldx #$0000
.ocolors: lda objcolors,x
        sta $2122
        inx
        cpx #14
        bne .ocolors

; objects, and the others away
        ldx #$0000
        stx $2102
.objects: lda objects,x
        sta $2104
        inx
        cpx #objects_end-objects
        bne .objects
.away:  lda #$F0
        sta $2104
        inx
        cpx #$0200
        bne .away
        lda #$A8                ; the second, third and fourth are large ones
        sta $2104
        lda #$02
        sta $2104
        ldx #30
.high:  stz $2104
        dex
        bne .high

; the lines' tables: the modes; the waves with their places elsewhere
        ldx #$0000
.tables: lda tables,x
        sta MODE,x
        inx
        cpx #tables_end-tables
        bne .tables
        ldx #$0000
.wave:  txa
        lsr a
        and #$1F
        cmp #$10
        bcc .rising
        eor #$1F
.rising: sta WAVES,x
        stz WAVES+1,x
        inx
        inx
        cpx #320
        bne .wave

        lda #$09
        sta $2105
        lda #hi(WAVEMAP)
        sta $2107
        lda #hi(TEXTMAP)
        sta $2109
        lda #$05
        sta $210B
        lda #$04
        sta $210C
        lda #$03                ; the objects' tiles from 6000h
        sta $2101
        lda #$15
        sta $212C
        lda #$20                ; the colour behind has another added
        sta $2131
        ldx #$0000
.matrix: lda matrix,x
        sta $211B
        lda matrix+1,x
        sta $211B
        lda matrix+2,x
        sta $211C
        lda matrix+3,x
        sta $211C
        lda matrix+4,x
        sta $211D
        lda matrix+5,x
        sta $211D
        lda matrix+6,x
        sta $211E
        lda matrix+7,x
        sta $211E
        lda #128
        sta $211F
        stz $211F
        lda #192
        sta $2120
        stz $2120
; three of the copies for the lines
        ldx #$0500              ; one byte to 2105h
        stx $4310
        ldx #MODE
        stx $4312
        stz $4314
        ldx #$3200              ; one to 2132h
        stx $4320
        ldx #fall
        stx $4322
        stz $4324
        ldx #$0D42              ; two to 210Dh, by way of a pointer
        stx $4330
        ldx #MODE+waves-tables
        stx $4332
        stz $4334
        stz $4337
        rts

shape:  stx $2116
        ldx #$0000
.shape: lda dots,x
        sta $2118
        lda dots+1,x
        sta $2119
        inx
        inx
        cpx #32
        bne .shape
        rts

t_title: db "VITRINE SUPER NINTENDO TEST",10,10,0
t_ram:  db "RAM     ",0
t_video: db 10,"VIDEO   ",0
t_colors: db 10,"COLOURS ",0
t_objects: db 10,"OBJECTS ",0
t_sums: db 10,"SUMS    ",0
t_dma:  db 10,"DMA     ",0
t_loops: db 10,"LOOPS   ",0
t_irq:  db 10,"IRQ     ",0
t_sound: db 10,"SOUND   ",0
t_pads: db 10,"PADS    ",0
t_all:  db " ALL SEEN",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
zero:   db 0,0

matrix: dw $00C0,$0080,$FF80,$00C0
dots:   db $FF,$00,$81,$7E,$81,$7E,$81,$66,$81,$66,$81,$7E,$81,$7E,$FF,$00
        db $00,$00,$00,$00,$40,$00,$60,$18,$70,$18,$78,$00,$7C,$00,$00,$FF
colors: ds 16
        ds 16,$01
        ds 16,$02
        ds 80,$03
objcolors: dw $001F,$03E0,$7C00,$03FF,$7C1F,$7FE0,$7FFF
; across, down, tile, and how: they lie in front of all
objects:
        db 168,104,0,$30
        db 184,104,0,$30
        db 208,104,0,$70
        db 232,104,0,$B0
        db 168,124,0,$F0
        db 250,124,0,$30
objects_end:
tables: db 127,$09,33,$09,1,$07,0
waves:  db $F0
        dw WAVES
        db $B0
        dw WAVES+224
        db 0
tables_end:
; more and more blue, and then red
fall:   db 16,$80,16,$82,16,$84,16,$86,16,$88,16,$8A,16,$8C,16,$8E,16,$90,16,$92
        db 16,$22,16,$24,16,$26,16,$28,0
letters: font 8

; ---- the sound unit's program: it goes to 0500h, so that only what it reads by a whole address counts from there ----
        align 256
sound:
        cpu spc700
        clrp
        mov $F2,#$6C            ; quiet, no echo
        mov $F3,#$20
; its RAM from 1000h up to 3FFFh
        mov $00,#$00
        mov $01,#$10
        mov y,#0
fill:   mov a,y
        eor a,$01
        mov [$00]+y,a
        inc y
        bne fill
        inc $01
        mov a,$01
        cmp a,#$40
        bne fill
        mov $02,#'G'
        mov $01,#$10
check:  mov a,y
        eor a,$01
        cmp a,[$00]+y
        beq same
        mov $02,#'B'
same:   inc y
        bne check
        inc $01
        mov a,$01
        cmp a,#$40
        bne check
; the voices
        mov x,#0
regs:   mov a,!SOUNDAT+voices-sound+x
        mov $F2,a
        mov a,!SOUNDAT+voices-sound+1+x
        mov $F3,a
        inc x
        inc x
        cmp x,#voices_end-voices
        bne regs
; a hundred ticks a second
        mov $FA,#80
        mov $F1,#$01
        mov $03,#0
        mov a,$02
        mov $F6,a
play:   mov a,$FD
        beq play
        clrc
        adc a,$03
        mov $03,a
        mov $F7,a
        xcn a
        and a,#$03              ; four notes in turn
        asl a
        clrc
        adc a,#$08
        mov $F2,#$03
        mov $F3,a
        bra play
voices: db $0C,$60,$1C,$60,$5D,$06,$3D,$04,$2D,$00,$4D,$00
        db $00,$40,$01,$10,$02,$00,$03,$08,$04,$00,$05,$8F,$06,$E0
        db $10,$10,$11,$40,$12,$00,$13,$0C,$14,$00,$15,$8F,$16,$E0
        db $20,$08,$21,$08,$22,$00,$23,$08,$24,$00,$25,$8F,$26,$F0
        db $5C,$00,$6C,$38,$4C,$07
voices_end:
        align 256
        dw SOUNDAT+sample-sound,SOUNDAT+sample-sound
sample: db $B3,$02,$46,$76,$42,$0E,$CA,$8A,$CE
sound_end:

        cpu 65816
        org $FFB0
        db "VI","VITR",0,0,0,0,0,0,0,0,0,0
        db "VITRINE TEST         "
        db $30,$00,$05,$00,$01,$33,$00
        dw $FFFF,$0000
        dw 0,0,none,none,none,blank,none,place
        dw 0,0,none,none,none,none,start,none
