; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Vectrex, in the place of its own at E000h. Each refresh it draws five rows of text, whose
; dots the 6522's shift register makes, and under them lines in each direction, at three speeds and three strengths, and
; two dots. The rows:
;   0  the title
;   1  the RAM, and that it is there twice
;   2  the loops until the first timer has ended, and how often the light pen or the 3D Imager's hole has come while it
;      waited for the next refresh
;   3  the buttons, and those that have been pressed
;   4  the four pots
; At the start it plays a tone on the AY-3-8912 and then one through the converter.
        cpu 6809
RAMSTART equ $C800
RAMEND  equ $CC00
VARS    equ $C8
VIA     equ $D0                 ; the direct page while it draws
ORB     equ $00
ORA     equ $01
DDRB    equ $02
DDRA    equ $03
T1L     equ $04
T1H     equ $05
T2L     equ $08
T2H     equ $09
SR      equ $0A
ACR     equ $0B
PCR     equ $0C
IFR     equ $0D
COLUMNS equ 16
ROWS    equ 5
TEXT    equ $C900               ; the rows
SPOT    equ $C880               ; where `put` writes
ROW     equ $C882
LINE    equ $C883
HEIGHT  equ $C884
KEYS    equ $C885
SEEN    equ $C886
PENS    equ $C887
REFRESHES equ $C888
FROM    equ $C889               ; the text row that is drawn, and its letters' dots
DOTS    equ $C88B
POT     equ $C88D
TRIED   equ $C88E
SPEED   equ 73
SCALE   equ $98                 ; the first timer for a move

        org $E000
FONT:   font 128,lines

start:  orcc #$50
        include "../common/ram6809.asm"
        lds #RAMEND
        ldx #TEXT
        lda #' '
.blank: sta ,x+
        cmpx #TEXT+COLUMNS*ROWS
        bne .blank

        lda #VIA
        tfr a,dp
        lda #$FF
        sta DDRA
        lda #$9F
        sta DDRB
        lda #1
        sta ORB
        lda #$98                ; the first timer on PB7, and the shift register out with the clock
        sta ACR
        lda #$CC
        sta PCR
        clr SR

        ldu #t_title
        ldx #TEXT
        lbsr print
        ldu #t_ram
        ldx #TEXT+COLUMNS
        lbsr print
        lbsr verdict
        ldu #t_twice
        lbsr print
        ldy #0
        ldd #$1234
        std $CD00
        cmpd $C900+$400
        bne .differ
        ldd $C900
        cmpd #$1234
        beq .same
.differ: leay 1,y
.same:  ldd #$5645
        std $C900
        ldx SPOT
        lbsr verdict

        ldu #t_timer
        ldx #TEXT+COLUMNS*2
        lbsr print
        lda #$E8
        sta T1L
        ldy #0
        lda #3
        sta T1H
        lda #$40
.loops: leay 1,y
        bita IFR
        beq .loops
        tfr y,d
        lbsr hex
        tfr b,a
        lbsr hex
        ldu #t_pen
        lbsr print
        ldu #t_keys
        ldx #TEXT+COLUMNS*3
        lbsr print
        ldu #t_pots
        ldx #TEXT+COLUMNS*4
        lbsr print
        lda #SCALE
        sta T1L
        lda #$7F
        sta IFR
        sta T2H                 ; the first refresh

; ---- a refresh ----
refresh:
.wait:  lda IFR
        bita #2                 ; CA1, which every byte for port A takes back
        beq .none
        inc PENS
        ldb #2
        stb IFR
.none:  bita #$20
        beq .wait
        ldd #$3075              ; 30000, with the lower byte first
        sta T2L
        stb T2H
        inc REFRESHES
        lbsr sounds
        lbsr buttons
        lda PENS
        ldx #TEXT+COLUMNS*2+14
        lbsr hex
        lda KEYS
        ldx #TEXT+COLUMNS*3+5
        lbsr hex
        lda SEEN
        ldx #TEXT+COLUMNS*3+8
        lbsr hex
        clr ROW
.pots:  lbsr pot
        ldb ROW
        lda #3
        mul
        ldx #TEXT+COLUMNS*4+5
        abx
        lda POT
        lbsr hex
        inc ROW
        lda ROW
        cmpa #4
        bne .pots
        clr ORA                 ; the pots went through the beam's offset too
        lda #2
        sta ORB
        lda #1
        sta ORB

        lda #$5F
        lbsr strength
        lda #124
        sta HEIGHT
        ldx #TEXT
        stx FROM
        clr ROW
.row:   clr LINE
        ldx #FONT
        stx DOTS
.line:  lbsr raster
        dec HEIGHT
        ldd DOTS
        addd #128
        std DOTS
        inc LINE
        lda LINE
        cmpa #7
        bne .line
        dec HEIGHT
        dec HEIGHT
        ldd FROM
        addd #COLUMNS
        std FROM
        inc ROW
        lda ROW
        cmpa #ROWS
        bne .row
        lbsr shapes
        lbra refresh

; a line of a row's dots
raster: lbsr zero
        lda HEIGHT
        ldb #-100
        lbsr move
        lda #$18                ; RAMP by hand
        ldb #$81
        stb ORB
        sta ACR
        clr ORA
        ldb #$80                ; no way up
        stb ORB
        incb
        stb ORB
        lda #SPEED
        sta ORA
        ldy FROM
        ldx DOTS
        ldb #$01
        stb ORB
        nop
        nop
        nop
        nop
        ldu #COLUMNS
.letter: lda ,y+
        ldb a,x
        stb SR
        leau -1,u
        cmpu #0
        bne .letter
        clr SR
        ldb #$81
        stb ORB
        lda #$98
        sta ACR
        rts

; the beam back to the middle, in the dark
zero:   clr SR
        lda #$CC
        sta PCR
        ldb #8
.wait:  decb
        bne .wait
        lda #$CE
        sta PCR
        rts
; by A up and B across, times the first timer
move:   bsr aim
        clr T1H
        lda #$40
.wait:  bita IFR
        beq .wait
        rts
draw:   bsr aim
        lda #$FF
        clr T1H
        sta SR
        lda #$40
.wait:  bita IFR
        beq .wait
        nop
        nop
        clr SR
        rts
aim:    sta ORA
        clr ORB
        lda #1
        sta ORB
        stb ORA
        rts
strength: sta ORA
        ldb #4
        stb ORB
        ldb #1
        stb ORB
        rts

; ---- the shapes ----
shapes: ldy #list
.next:  lda ,y+
        beq .end
        cmpa #'Z'
        beq .zero
        cmpa #'S'
        beq .strength
        cmpa #'T'
        beq .time
        cmpa #'P'
        beq .point
        ldb 1,y
        cmpa #'M'
        beq .move
        lda ,y
        leay 2,y
        lbsr draw
        bra .next
.move:  lda ,y
        leay 2,y
        lbsr move
        bra .next
.zero:  lbsr zero
        bra .next
.strength: lda ,y+
        lbsr strength
        bra .next
.time:  lda ,y+
        sta T1L
        bra .next
.point: lda #$FF
        sta SR
        lda ,y+
.wait:  deca
        bne .wait
        clr SR
        bra .next
.end:   rts
list:   db "T",127
        db "Z","M",-127,-120,"S",$7F,"L",100,0,"L",0,120,"L",0,120,"L",-100,0,"L",0,-120,"L",0,-120
        db "S",$3F,"L",100,120,"L",-100,120
        db "Z","M",-10,-100,"S",$7F,"L",0,100,"S",$3F,"L",0,100
        db "Z","M",-15,-100,"S",$1F,"L",0,100,"S",0,"L",0,100
        db "T",40,"S",$3F
        db "Z","M",-127,-127,"M",-10,-127,"L",0,127,"L",0,127
        db "T",200
        db "L",0,60,"L",0,20
        db "T",127
        db "Z","M",-60,-60,"S",$5F,"P",10,"M",0,120,"P",40
        db "T",SCALE
        db "Z","P",10,0         ; where the light pen is

; ---- the controls ----
buttons: ldd #$0738              ; the sound chip's port an input
        lbsr sound
        ldd #$0E19              ; its register 14
        sta ORA
        stb ORB
        ldb #1
        stb ORB
        ldb #$09                ; read
        clr DDRA
        stb ORB
        ldb ORA
        stb KEYS
        lda #1
        sta ORB
        lda #$FF
        sta DDRA
        comb
        orb SEEN
        stb SEEN
        ldd #$0778              ; the port an output for the rest of the refresh, with the 3D Imager's motor on
        lbsr sound
        ldd #$0EBF
        lbsr sound
        lda REFRESHES
        bmi .end
        ldd #$0738
        lbsr sound
.end:   rts
; the pot ROW, by halves
pot:    clr POT
        ldb #$80
.next:  stb TRIED
        orb POT
        eorb #$80
        stb ORA
        lda ROW
        asla
        sta ORB
        ldb ORB
        lda #1
        sta ORB
        bitb #$20
        beq .below
        ldb POT
        orb TRIED
        stb POT
.below: ldb TRIED
        lsrb
        bne .next
        rts

; ---- the sounds ----
; B to the sound chip's register A
sound:  sta ORA
        lda #$19
        sta ORB
        lda #1
        sta ORB
        stb ORA
        lda #$11
        sta ORB
        lda #1
        sta ORB
        rts
sounds: lda REFRESHES
        cmpa #10
        bne .off
        ldd #$00D5
        bsr sound
        ldd #$0100
        bsr sound
        ldd #$080F
        bsr sound
        ldd #$073E
        bra sound
.off:   cmpa #30
        bne .sample
        ldd #$0800
        bra sound
.sample: cmpa #40
        bcs .end
        cmpa #60
        bcc .end
        ldb #6                  ; into the converter's fourth output
        ldx #20
.wave:  lda #$50
        bsr .level
        lda #-$50
        bsr .level
        leax -1,x
        bne .wave
.end:   rts
.level: sta ORA
        stb ORB
        lda #1
        sta ORB
        lda #30
.wait:  deca
        bne .wait
        rts

; ---- text: X is where to ----
print:  lda ,u+
        beq .end
        sta ,x+
        bra print
.end:   stx SPOT
        rts
verdict: ldu #t_good
        cmpy #0
        beq print
        ldu #t_bad
        bra print
hex:    pshs a
        lsra
        lsra
        lsra
        lsra
        bsr .digit
        puls a
        anda #$0F
.digit: adda #'0'
        cmpa #'9'+1
        bcs .put
        adda #7
.put:   sta ,x+
        stx SPOT
        rts
t_title: db "VECTREX TEST",0
t_ram:  db "RAM ",0
t_twice: db " X2 ",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
t_timer: db "TIMER ",0
t_pen:  db " PEN",0
t_keys: db "KEYS",0
t_pots: db "POTS",0

nothing: rti
        org $FFF2
        dwbe nothing,nothing,nothing,nothing,nothing,nothing,start
