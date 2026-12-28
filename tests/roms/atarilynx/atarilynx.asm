; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test program for the Atari Lynx, in the form that goes into the memory by itself (BS93), as a card's loader has to be
; in the console's cipher. What it says is on the panel, each letter a sprite, and for the test from LOG on in the RAM, with the high bit set.
;   1  the title, and Mikey's number: 1 or 2
;   2  the RAM
;   3  Suzy's arithmetic: with signs, added up, a division and what is left over, a division by nought
;   4  the lines of a picture, counted by interrupts: 69h
;   5  a timer that counts another's borrows, read after four pictures
;   6  the number that a sprite meets in the collision buffer: 3
;   7  a byte sent on the serial line, which comes back
;   8  the four voices: each on the left, on the right and on both sides
;   9  the buttons that have been held since the start
; Below are a packed sprite, enlarged; the same stretched and tilted; one of four quarters; and one that turns the first's dots over.
        cpu 65c02
SCBNEXT equ $FC10
SPRCTL  equ $FC80
JOYSTICK equ $FCB0
SWITCHES equ $FCB1
SPRSYS  equ $FC92
AUDIO   equ $FD20
MSTEREO equ $FD50
INTRST  equ $FD80
SERCTL  equ $FD8C
SERDAT  equ $FD8D
SDONEACK equ $FD90
CPUSLEEP equ $FD91

SCREEN  equ $A000
HITS    equ $C000
LOG     equ $1000
FIRST   equ $4000               ; of the RAM that is tested
LAST    equ $A0                 ; its end's page

PTR     equ $10
LOGAT   equ $12
TEXT    equ $14
COL     equ $16
ROW     equ $17
LINES   equ $18
PERPIC  equ $19
PICS    equ $1A
SEEN    equ $1B
SEEN2   equ $1C
TMP     equ $1D
COUNT   equ $1E
MIXAT   equ $1F

        org $0200-10
        db $80,$08,hi(start),lo(start),hi(finish-start+10),lo(finish-start+10),'B','S','9','3'
start:  sei
        cld
        ldx #$FF
        txs
        lda #lo(irq)
        sta $FFFE
        lda #hi(irq)
        sta $FFFF
        lda #lo(LOG)
        sta LOGAT
        lda #hi(LOG)
        sta LOGAT+1
        stz COL
        stz ROW
        stz PICS
        stz LINES
        stz SEEN
        stz SEEN2
        ldx #$1F                ; the pens
.pens:  lda pens,x
        sta $FDA0,x
        dex
        bpl .pens
        ldx #$2E
.words: lda words,x             ; Suzy's own
        sta $FC00,x
        inx
        lda words,x
        sta $FC00,x
        dex
        dex
        dex
        bpl .words
        lda #$F3
        sta $FC83
        lda #1
        sta $FC90
        stz SPRSYS
        lda #lo(SCREEN)
        sta $FD94
        lda #hi(SCREEN)
        sta $FD95
        lda #hi(SCREEN)         ; both buffers clear
        ldx #$40
        jsr clear
        lda #$9E                ; 159 lines of 1 us, and 105 of those
        sta $FD00
        lda #$98
        sta $FD01
        lda #$68
        sta $FD08
        lda #$9F
        sta $FD09
        lda #$09
        sta $FD92
        cli

        lda #lo(title)
        ldx #hi(title)
        jsr say
        lda $FD88
        jsr digit
        jsr newline

; ---- the RAM ----
        lda #$55
        jsr fill
        lda #$AA
        jsr fill
        lda #lo(ramgood)
        ldx #hi(ramgood)
        jsr say

; ---- arithmetic ----
        lda #$80                ; -100 x 321 = FFFF829Ch
        sta SPRSYS
        lda #lo(-100)
        ldx #hi(-100)
        sta $FC52
        stx $FC53
        lda #lo(321)
        ldx #hi(321)
        sta $FC54
        stx $FC55
        jsr sums
        ldx #0
        jsr compare
        lda #$40                ; 1000h x 1000h twice, on top of 5
        sta SPRSYS
        lda #5
        sta $FC6C
        stz $FC6E
        lda #2
        sta COUNT
.again: stz $FC52
        lda #$10
        sta $FC53
        stz $FC54
        sta $FC55
        jsr sums
        dec COUNT
        bne .again
        ldx #4
        jsr comparem
        stz SPRSYS
        lda #lo(1000)           ; 123456h / 1000
        ldx #hi(1000)
        sta $FC56
        stx $FC57
        lda #$56
        ldx #$34
        sta $FC60
        stx $FC61
        lda #$12
        sta $FC62
        stz $FC63
        jsr sums
        ldx #8
        jsr compared
        ldx #12
        jsr comparem
        stz $FC56               ; by nought
        stz $FC57
        stz $FC63
        jsr sums
        ldx #16
        jsr compared
        lda SPRSYS
        and #$40
        bne .sums
        jmp fault
.sums:  lda #lo(mathgood)
        ldx #hi(mathgood)
        jsr say

; ---- the timers ----
        lda #2
        jsr wait
        lda #lo(lines)
        ldx #hi(lines)
        jsr say
        lda PERPIC
        jsr hex
        jsr newline
        lda #99                 ; timer 1: 100 us; timer 3 counts it
        sta $FD04
        lda #$FF
        sta $FD0C
        sta $FD0E
        lda #$1F
        sta $FD0D
        lda #$18
        sta $FD05
        lda #4
        jsr wait
        lda $FD0E
        pha
        lda #lo(timer)
        ldx #hi(timer)
        jsr say
        pla
        jsr hex
        jsr newline

; ---- collisions ----
        lda #lo(first)
        ldx #hi(first)
        jsr draw
        lda #lo(hits)
        ldx #hi(hits)
        jsr say
        lda second+DEPOT
        jsr digit
        jsr newline

; ---- the serial line ----
        lda #1
        sta $FD10
        lda #$18
        sta $FD11
        lda #$1D
        sta SERCTL
        lda #$A5
        sta SERDAT
        ldx #0
        ldy #0
.come:  bit SERCTL
        bvs .came
        inx
        bne .come
        iny
        bne .come
        jmp fault
.came:  lda SERCTL
        and #$1C                ; its faults
        bne .bad
        lda SERDAT
        cmp #$A5
        beq .good
.bad:   jmp fault
.good:  lda #lo(serial)
        ldx #hi(serial)
        jsr say

; ---- the shapes ----
        lda #lo(shape1)
        ldx #hi(shape1)
        jsr draw

; ---- the voices ----
        ldx #0
.voice: lda #$40
        sta AUDIO,x
        lda #1
        sta AUDIO+1,x
        stz AUDIO+3,x
        stz AUDIO+7,x
        txa
        lsr
        clc
        adc #100
        sta AUDIO+4,x
        lda #$1B
        sta AUDIO+5,x
        ldy #2
.side:  lda sides,y
        sta MSTEREO
        lda #4
        jsr wait
        dey
        bpl .side
        stz AUDIO+5,x
        stz AUDIO+2,x
        txa
        clc
        adc #8
        tax
        cpx #$20
        bne .voice
        lda #lo(voices)
        ldx #hi(voices)
        jsr say

; ---- the buttons ----
keys:   lda #1
        jsr wait
        lda SWITCHES
        and #1
        beq .cross
        and SEEN2
        bne .cross
        inc SEEN2
        lda #'P'
        jsr put
.cross: lda SEEN
        eor #$FF
        and JOYSTICK
        beq .all
        sta TMP
        ora SEEN
        sta SEEN
        ldy #0
.name:  lsr TMP
        bcc .next
        lda names,y
        jsr put
.next:  iny
        cpy #8
        bne .name
.all:   lda SEEN
        cmp #$FF
        bne keys
        lda SEEN2
        beq keys
        jsr newline
        lda #lo(allkeys)
        ldx #hi(allkeys)
        jsr say
.end:   bra .end

fault:  lda #lo(broken)
        ldx #hi(broken)
        jsr say
.end:   bra .end

; ---- what they use ----
irq:    pha
        lda INTRST
        sta INTRST
        lsr
        bcc .frame
        inc LINES
.frame: and #2
        beq .done
        lda LINES
        sta PERPIC
        stz LINES
        inc PICS
.done:  pla
        rti

wait:   clc                     ; for A pictures
        adc PICS
.more:  cmp PICS
        bne .more
        rts

clear:  sta PTR+1               ; X pages from page A on
        stz PTR
        lda #0
        tay
.byte:  sta (PTR),y
        iny
        bne .byte
        inc PTR+1
        dex
        bne .byte
        rts

fill:   sta TMP                 ; the RAM full of A, and read again
        ldx #hi(FIRST)
        stx PTR+1
        stz PTR
        ldy #0
.put:   tya
        eor PTR+1
        eor TMP
        sta (PTR),y
        iny
        bne .put
        inc PTR+1
        ldx PTR+1
        cpx #LAST
        bne .put
        ldx #hi(FIRST)
        stx PTR+1
.get:   tya
        eor PTR+1
        eor TMP
        cmp (PTR),y
        beq .same
        jmp fault
.same:  iny
        bne .get
        inc PTR+1
        ldx PTR+1
        cpx #LAST
        bne .get
        rts

sums:   bit SPRSYS              ; until Suzy has done them
        bmi sums
        rts

compare: ldy #0                 ; E to H with the four bytes at X, the lowest first
.next:  lda $FC60,y
        cmp results,x
        bne wrong
        inx
        iny
        cpy #4
        bne .next
        rts
comparem: ldy #0                ; J to M
.next:  lda $FC6C,y
        cmp results,x
        bne wrong
        inx
        iny
        cpy #4
        bne .next
        rts
compared: ldy #0                ; A to D
.next:  lda $FC52,y
        cmp results,x
        bne wrong
        inx
        iny
        cpy #4
        bne .next
        rts
wrong:  jmp fault

draw:   sta SCBNEXT             ; the sprites from A, X on
        stx SCBNEXT+1
        stz SDONEACK
        lda #1
        sta $FC91
.sleep: stz CPUSLEEP
        lda SPRSYS
        lsr
        bcs .sleep
        stz SDONEACK
        rts

say:    sta TEXT
        stx TEXT+1
.next:  lda (TEXT)
        beq .end
        cmp #10
        bne .letter
        jsr newline
        bra .on
.letter: jsr put
.on:    inc TEXT
        bne .next
        inc TEXT+1
        bra .next
.end:   rts

newline: lda #10
        jsr note
        stz COL
        inc ROW
        rts

hex:    pha
        lsr
        lsr
        lsr
        lsr
        jsr digit
        pla
digit:  and #15
        ora #'0'
        cmp #'9'+1
        bcc put
        adc #6
put:    phx                     ; the letter A
        phy
        jsr note
        sec
        sbc #32
        sta PTR
        stz PTR+1
        asl PTR
        rol PTR+1
        asl PTR
        rol PTR+1
        asl PTR
        rol PTR+1
        lda PTR
        clc
        adc #lo(letters)
        sta PTR
        lda PTR+1
        adc #hi(letters)
        sta PTR+1
        ldy #0
        ldx #1
.row:   lda (PTR),y
        sta cell,x
        inx
        inx
        inx
        iny
        cpy #8
        bne .row
        lda COL
        asl
        asl
        asl
        sta letter+7
        lda ROW
        asl
        asl
        asl
        sta letter+9
        inc COL
        lda #lo(letter)
        ldx #hi(letter)
        jsr draw
        ply
        plx
        rts

note:   pha                     ; into the log, with the high bit to tell it from the words in the program
        ora #$80
        sta (LOGAT)
        pla
        inc LOGAT
        bne .end
        inc LOGAT+1
.end:   rts

title:  db "VITRINE LYNX TEST ",0
ramgood: db "RAM GOOD",10,0
mathgood: db "SUMS GOOD",10,0
lines:  db "LINES ",0
timer:  db "TIMER ",0
hits:   db "HITS ",0
serial: db "SERIAL GOOD",10,0
voices: db "VOICES DONE",10,0
allkeys: db "ALL KEYS SEEN",0
broken: db "FAULT",0
names:  db "AB21RLDU"
sides:  db $00,$F0,$0F
results: db $9C,$82,$FF,$FF
        db $05,$00,$00,$02
        db $A9,$04,$00,$00
        db $2E,$00,$00,$00
        db $FF,$FF,$FF,$FF

pens:   db $0,$0,$0,$0,$F,$F,$F,$8,$8,$4,$A,$0,$C,$6,$B,$F
        db $00,$0F,$F0,$FF,$00,$0F,$F0,$88,$0C,$F4,$0A,$84,$8F,$F8,$4B,$FF
words:  dw 0,0,0,0,SCREEN,HITS,0,0,0,0,0,0,0,0,0,0,0,0,DEPOT,0,0,0,0,0

DEPOT   equ 23                  ; from a sprite's block to what it has met

; ---- the sprites: control, collision, the next, the data, where, how large, (stretch, tilt), the pens ----
letter: db $05,$90,$20
        dw 0,cell,0,0,$100,$100
        db $0F,0,0,0,0,0,0,0
cell:   db 3,0,0,3,0,0,3,0,0,3,0,0,3,0,0,3,0,0,3,0,0,3,0,0,0

first:  db $04,$90,$03
        dw second,block,140,80,$100,$400
        db $02,0,0,0,0,0,0,0
        db 0
second: db $04,$90,$05
        dw 0,block,144,84,$100,$400
        db $03,0,0,0,0,0,0,0
        db 0
block:  db 3,$FF,0,3,$FF,0,0

shape1: db $C4,$10,$01
        dw shape2,packed,4,82,$180,$180
        db $01,$23,$45,$67,$89,$AB,$CD,$EF
        db 0
shape2: db $C5,$30,$02
        dw shape3,packed,44,80,$100,$180,$0008,$0040
        db $01,$23,$45,$67,$89,$AB,$CD,$EF
        db 0
shape3: db $45,$98,$04
        dw shape4,quarters,104,90,$100,$300
shape4: db $06,$90,$20
        dw 0,block,8,82,$200,$500
        db $0C,0,0,0,0,0,0,0

packed: db 7,$19,$CC,$49,$20,$EA,$00    ; four of 3; 1, 2, 4, 8; eight of 5
        db 7,$19,$CC,$49,$20,$EA,$00
        db 7,$19,$CC,$49,$20,$EA,$00
        db 7,$19,$CC,$49,$20,$EA,$00
        db 7,$19,$CC,$49,$20,$EA,$00
        db 7,$19,$CC,$49,$20,$EA,$00
        db 0
quarters: db 3,$1B,$00,3,$6C,$00,1
        db 3,$1B,$00,3,$6C,$00,1
        db 3,$1B,$00,3,$6C,$00,1
        db 3,$1B,$00,3,$6C,$00,0

letters: font 8
finish:
