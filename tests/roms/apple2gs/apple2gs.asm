; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Our own ROM for the Apple IIGS of the three kinds: 8K, over and over. It tests the memory, 128K of it whole, the Mega II's
; 128K and every seventeenth word of the rest; shows each way of the picture, the Super Hi-Res one with a line's interrupt,
; its fill mode and its 640 dots; counts loops at both speeds, and the interrupts; reads the clock and writes its battery
; RAM; asks the disk and serial controllers and the keyboard's microcontroller; and plays the speaker and the Ensoniq.
; Then it shows the keys, the mouse, the buttons and the paddles.
        cpu 65816
ticks   equ $10
lines   equ $12
seconds equ $14
quarters equ $16
log_next equ $18
column  equ $1A
row     equ $1B
line_at equ $1C
text_at equ $1E
first   equ $20                 ; for `banks`: a bank, the one after the last, the step and the end
last    equ $22
step    equ $24
limit   equ $26
wrong   equ $28
salt    equ $2A
number  equ $2C
low_ram equ $30                 ; the first 128K's verdict
mouse_x equ $32
mouse_y equ $33
control equ $34
log_start equ $0C00
stack   equ $01FF
last_row equ 21

        org $E000
start:  sei
        cld
        clc
        xce
        jml $FF0000+native
native: rep #$38
        lda #stack
        tcs
        lda #0
        tcd
        sep #$20
        lda #$7F                ; banks 0 and 1 are nothing but RAM
        sta long:$00C035
        rep #$20

; ---- the first 128K, without using it ----
        ldy #$5AA5
.pass:  tya
        ldx #0
.fill0: sta long:$000000,x
        sec
        adc #$0102
        inx
        inx
        bne .fill0
.fill1: sta long:$010000,x
        sec
        adc #$0102
        inx
        inx
        bne .fill1
        tya
.check0:
        cmp long:$000000,x
        bne .fault
        adc #$0102
        inx
        inx
        bne .check0
.check1:
        cmp long:$010000,x
        bne .fault
        adc #$0102
        inx
        inx
        bne .check1
        tya
        eor #$FFFF
        tay
        bmi .pass
        lda #0
.clear: sta long:$000000,x
        sta long:$010000,x
        inx
        inx
        bne .clear
.fault: sta low_ram             ; 0 if it is good
        lda #log_start
        sta log_next
        sep #$20
        lda #$08                ; now with the displays' copies, but for the Super Hi-Res one
        sta long:$E0C035
        phk
        plb
        lda #0
        pha
        plb
        lda #1
        sta $C029
        lda #$F6                ; white on blue
        sta $C022
        lda #$02
        sta $C034

; ---- the pictures ----
        jsr start_ticks
        jsr pictures
        jsr clear_text
        ldy #title_text
        jsr print
        ldy #ram_text
        jsr print
        rep #$20
        lda low_ram
        sep #$20
        jsr verdict
        jsr more_memory
        jsr mega2_memory
        jsr card
        jsr speeds
        jsr interrupts
        jsr clock
        jsr disk
        jsr serial
        jsr microcontroller
        jsr sounds
        ldy #done_text
        jsr print
        jmp keys

; ---- interrupts: the vertical blanking's, a line's, and the second's ----
start_ticks:
        lda #$18
        sta $C041
        sta $C047
        lda #$06
        sta $C023
        lda #$00
        sta $C032
        cli
        rts
interrupt:
        rep #$30
        pha
        phx
        phb
        phk
        plb
        sep #$20
        lda $C046
        and #$18
        beq .lines
        sta $C047
        bit #$10
        beq .field
        inc quarters
.field: bit #$08
        beq .lines
        rep #$20
        inc ticks
        sep #$20
.lines: lda $C023
        bit #$20
        beq .second
        lda #$DF
        sta $C032
        inc lines
.second:
        lda $C023
        bit #$40
        beq .end
        lda #$BF
        sta $C032
        inc seconds
.end:   rep #$30
        plb
        plx
        pla
        rti
        sep #$20

; Waits for X interrupts of the picture
wait_ticks:
        rep #$20
.next:  lda ticks
.wait:  cmp ticks
        beq .wait
        dex
        bne .next
        sep #$20
        rts

; ---- memory ----
; The banks from `first` on: every word, or fewer by the step, up to an address. Z is set if they are good
banks:  rep #$20
        stz wrong
        stz salt
.pass:  lda first
        sta number
.fill:  jsr .bank
.word:  txa
        eor number
        eor salt
        sta abs:$0000,x
        txa
        clc
        adc step
        bcs .filled
        tax
        cpx limit
        bcc .word
.filled:
        inc number
        lda number
        cmp last
        bne .fill
        lda first
        sta number
.check: jsr .bank
.same:  txa
        eor number
        eor salt
        cmp abs:$0000,x
        beq .right
        inc wrong
.right: txa
        clc
        adc step
        bcs .checked
        tax
        cpx limit
        bcc .same
.checked:
        inc number
        lda number
        cmp last
        bne .check
        lda salt
        eor #$FFFF
        sta salt
        bne .pass
        sep #$20
        lda #0
        pha
        plb
        rep #$20
        lda wrong
        sep #$20
        rts
        rep #$20
.bank:  sep #$20
        lda number
        pha
        plb
        rep #$20
        ldx #0
        rts
        sep #$20

; How many banks there are: a number goes into each from the top
more_memory:
        ldy #more_text
        jsr print
        lda #$7F
.put:   pha
        pha
        plb
        eor #$5A
        sta abs:$8000
        pla
        dec a
        cmp #1
        bne .put
.get:   inc a
        bmi .counted
        pha
        pha
        plb
        eor #$5A
        cmp abs:$8000
        beq .there
        pla
        bra .counted
.there: pla
        bra .get
.counted:
        sta last
        lda #0
        pha
        plb
        stz last+1
        ldx #2
        stx first
        ldx #34
        stx step
        ldx #$FFFF
        stx limit
        ldx last
        jsr print_number
        ldx last
        cpx #2
        beq .none
        jsr banks
        ora wrong+1
        jmp verdict
.none:  lda #10
        jmp put_char

; The Mega II's, below its I/O
mega2_memory:
        ldy #mega2_text
        jsr print
        ldx #$E0
        stx first
        ldx #$E2
        stx last
        ldx #2
        stx step
        ldx #$C000
        stx limit
        jsr banks
        jsr repeat              ; the text was there
        lda wrong
        ora wrong+1
        jmp verdict

; The language card's 16K in place of the ROM: both banks at D000 and what is above
card:   ldy #card_text
        jsr print
        sei
        lda $C08B
        lda $C08B
        lda #$11
        sta $D123
        lda #$33
        sta $E123
        lda $C083
        lda $C083
        lda #$22
        sta $D123
        eor $D123
        sta wrong
        lda $C08B
        lda $D123
        eor #$11
        ora wrong
        sta wrong
        lda $E123
        eor #$33
        ora wrong
        sta wrong
        lda $C08A               ; the ROM again
        lda $E123
        cmp long:$FFE123
        beq .rom
        inc wrong
.rom:   cli
        lda wrong
        jmp verdict

; ---- pictures ----
pictures:
        ldx #$0400              ; letters in 40 columns: every character
.text:  txa
        sta $0000,x
        eor #$FF
        sta long:$E10000,x
        inx
        cpx #$0800
        bne .text
        ldx #20
        jsr wait_ticks
        sta $C00D               ; and in 80
        sta $C00F
        ldx #20
        jsr wait_ticks
        sta $C050               ; blocks, 80 across and then 40
        sta $C05E
        ldx #20
        jsr wait_ticks
        sta $C00C
        sta $C05F
        ldx #20
        jsr wait_ticks
        rep #$20                ; dots
        ldx #$2000
.dots:  txa
        xba
        lsr a
        lsr a
        and #$7F7F
        sta number
        txa
        eor number
        sta abs:$0000,x
        eor #$5555
        sta long:$E10000,x
        inx
        inx
        cpx #$4000
        bne .dots
        sep #$20
        sta $C057
        sta $C053               ; with four lines of text
        ldx #20
        jsr wait_ticks
        sta $C00D
        sta $C05E
        ldx #20
        jsr wait_ticks
        lda #$21                ; without colours
        sta $C029
        ldx #20
        jsr wait_ticks

        rep #$20                ; Super Hi-Res: bars, squares of 640 dots and slopes that fill themselves
        ldx #0
.line:  ldy #0
.word:  tya
        lsr a
        lsr a
        lsr a
        and #15
        sta number
        cpx #$3E80
        bcc .bars
        eor #15
        sta number
        cpx #$5DC0
        bcc .bars
        lda #0
        cpy #40
        bcs .put
        tya
        bra .put
.bars:  lda number
        asl a
        asl a
        asl a
        asl a
        ora number
        sta number
        xba
        ora number
.put:   sta long:$012000,x
        inx
        inx
        iny
        iny
        cpy #160
        bne .word
        cpx #$7D00
        bne .line
        sep #$20
        lda #$C1
        sta $C029
        rep #$20
        ldx #0                  ; the palettes, of which each is a little different
.colour:
        txa
        lsr a
        and #15
        tay
        lda .colours,y
        and #$00FF
        sta number
        txa
        and #$01E0
        lsr a
        lsr a
        lsr a
        xba
        and #$0F00
        eor number
        sta number
        tya
        xba
        eor number
        and #$0FFF
        sta long:$E19E00,x
        inx
        inx
        cpx #$0200
        bne .colour
                                ; bank 1's picture isn't copied yet
        ldx #$7CFE
.move:  lda long:$012000,x
        sta long:$E12000,x
        dex
        dex
        bpl .move
        sep #$20
        ldx #0
.control:
        lda #$00
        cpx #100
        bcc .store
        lda #$81
        cpx #150
        bcc .store
        lda #$22
.store: cpx #50
        bne .plain
        ora #$40                ; an interrupt
.plain: sta long:$E19D00,x
        inx
        cpx #200
        bne .control
        ldx #30
        jsr wait_ticks
        lda #$01
        sta $C029
        sta $C00C
        sta $C056
        sta $C052
        sta $C051
        rts
.colours:
        db $00,$3D,$90,$D2,$27,$55,$F2,$FA,$05,$06,$AA,$89,$D1,$F0,$9F,$FF

; ---- speed, and what interrupted ----
speeds: ldy #loops_text
        jsr print
        jsr .count
        lda $C036
        and #$7F
        sta $C036
        ldy #slow_text
        jsr print
        jsr .count
        lda $C036
        ora #$80
        sta $C036
        lda #10
        jmp put_char
.count: ldx #1
        jsr wait_ticks
        rep #$20
        ldx #0
        lda ticks
.loop:  inx
        cmp ticks
        beq .loop
        sep #$20
        jmp print_number
interrupts:
        ldy #interrupts_text
        jsr print
        lda #0
        xba
        lda lines               ; one in each field that had the picture
        tax
        jsr print_number
        lda #' '
        jsr put_char
        lda seconds
        jsr print_byte
        lda #' '
        jsr put_char
        lda quarters
        jsr print_byte
        lda #10
        jmp put_char

; ---- the clock's seconds, and a byte of the battery's RAM ----
clock:  ldy #clock_text
        jsr print
        ldy #4
        lda #$8D
.byte:  pha
        jsr .ask
        jsr print_byte
        pla
        sec
        sbc #4
        dey
        bne .byte
        ldx #$0035              ; it may be written
        jsr .tell
        ldx #$5A41
        jsr .tell
        ldx #$A545
        jsr .tell
        lda #$C1
        jsr .ask
        eor #$5A
        sta wrong
        lda #$C5
        jsr .ask
        eor #$A5
        ora wrong
        jmp verdict
.ask:   sta $C033               ; the command A, and what it answers
        lda #$A2
        jsr .go
        lda #$E2
        jsr .go
        lda #$02
        sta $C034
        lda $C033
        rts
.tell:  rep #$20                ; the command in X's low half, its byte in the high one
        txa
        sep #$20
        sta $C033
        lda #$A2
        jsr .go
        xba
        sta $C033
        lda #$A2
        jsr .go
        lda #$02
        sta $C034
        rts
.go:    sta $C034
.busy:  bit $C034
        bmi .busy
        rts

; ---- the disk controller's mode, and the serial chip's registers ----
disk:   ldy #disk_text
        jsr print
        lda $C0E8               ; the motor is off
        lda $C0ED
        lda #$0F
        sta $C0EF
        lda $C0EE
        sta wrong
        lda $C0EC
        lda wrong
        jsr print_byte
        lda wrong
        and #$1F
        eor #$0F
        jmp verdict
serial: ldy #serial_text
        jsr print
        lda $C038
        jsr print_byte
        ldy #0
.channel:
        lda #12
        jsr .write
        lda #$5A
        jsr .write
        lda #13
        jsr .write
        lda #$C3
        jsr .write
        lda #12
        jsr .write
        lda $C038,y
        eor #$5A
        sta wrong
        lda #13
        jsr .write
        lda $C038,y
        eor #$C3
        ora wrong
        bne .end
        iny
        cpy #2
        bne .channel
        lda #0
.end:   jmp verdict
.write: sta $C038,y
        nop
        nop
        rts

; ---- the keyboard's microcontroller turns a byte round ----
microcontroller:
        ldy #micro_text
        jsr print
        lda #$5A
        sta $C026
        ldx #0
.wait:  lda $C027
        and #$20
        bne .there
        dex
        bne .wait
.there: lda $C026
        eor #$A5
        jmp verdict

; ---- the speaker, and the Ensoniq: its RAM, two voices and an interrupt ----
sounds: ldy #sound_text
        jsr print
        lda #$0F
        sta control
        sta $C03C
        ldx #300
.click: lda $C030
        ldy #200
.pause: dey
        bne .pause
        dex
        bne .click

        lda #$6F                ; its 64K, one byte after another
        jsr .address
        ldx #0
.fill:  rep #$20
        txa
        sep #$20
        sta number
        xba
        eor number
        ora #1
        jsr .put
        inx
        bne .fill
        stz wrong
.check: rep #$20
        txa
        sep #$20
        sta number
        xba
        eor number
        ora #1
        pha
        jsr .busy
        lda #$4F
        sta $C03C
        jsr .place
        lda $C03D
        jsr .busy
        pla
        cmp $C03D
        beq .same
        inc wrong
.same:  rep #$20
        txa
        clc
        adc #251
        tax
        sep #$20
        bcc .check
        lda #$6F                ; a triangle in the first 256
        jsr .address
        ldx #0
.wave:  txa
        bit #$80
        beq .rise
        eor #$FF
.rise:  asl a
        ora #1
        jsr .put
        inx
        cpx #256
        bne .wave
        lda #$0F                ; and its own registers
        jsr .busy
        sta $C03C
        sei                     ; what the voices were is lost while the chip isn't scanning: all of them stop
        lda #$E1
        sta $C03E
        lda #$3E
        jsr .put
        lda #$BF
.silence:
        pha
        jsr .halt
        pla
        dec a
        cmp #$9F
        bne .silence
        ldx #8                  ; and what they had asked for is forgotten
.forget:
        lda #$E0
        sta $C03E
        lda $C03D
        jsr .busy
        dex
        bne .forget
        cli
        ldx #0
.register:
        lda .registers,x
        cmp #$FF
        beq .playing
        sta $C03E
        lda .registers+1,x
        jsr .put
        inx
        inx
        bra .register
.playing:
        ldx #40
        jsr wait_ticks
        sei
        lda #$A2                ; the third voice plays its 256 once and says so
        sta $C03E
        lda #$0A
        jsr .put
        lda #$E0
        sta $C03E
        lda $C03D
        ldx #0
.quiet: jsr .busy               ; each read gives what the one before it fetched
        lda $C03D
        bpl .told
        dex
        bne .quiet
.told:  jsr .busy
        and #$BE
        cmp #$04                ; twice its number
        beq .third
        inc wrong
.third: lda #$A0
        jsr .halt
        lda #$A1
        jsr .halt
        lda #$A2
        jsr .halt
        cli
        lda wrong
        jmp verdict
.halt:  jsr .busy
        sta $C03E
        lda #1
.put:   jsr .busy
        sta $C03D
.busy:  bit $C03C
        bmi .busy
        rts
.address:                       ; the mode A, and the address 0
        jsr .busy
        sta $C03C
        ldx #0
.place: rep #$20
        txa
        sep #$20
        sta $C03E
        xba
        sta $C03F
        rts
.registers:
        db $00,$00,$20,$02,$40,$C0,$80,0,$C0,0
        db $01,$00,$21,$03,$41,$C0,$81,0,$C1,0
        db $02,$00,$22,$01,$42,$00,$82,0,$C2,0
        db $A0,$00,$A1,$10, $FF

; ---- for ever: the keys, the mouse, the buttons and the paddles ----
keys:   lda $C000
        bpl .none
        and #$7F
        jsr print_byte
        lda #' '
        jsr put_char
.none:  ldx #$0750              ; the last line
        lda $C010
        jsr show
        lda $C025
        jsr show
        lda $C027
        bpl .still
        lda $C024
        sta mouse_x
        lda $C024
        sta mouse_y
.still: lda mouse_x
        jsr show
        lda mouse_y
        jsr show
        inx
        ldy #0                  ; four buttons
.button:
        lda $C060,y
        and #$80
        asl a
        lda #$B0
        adc #0
        sta long:$E00000,x
        inx
        iny
        cpy #4
        bne .button
        inx
        ldy #0
.paddle:
        phx
        phy
        lda $C070
        ldx #0
.count: lda $C064,y
        bpl .over
        inx
        cpx #$0180
        bne .count
.over:  rep #$20
        txa
        lsr a
        lsr a
        sep #$20
        ply
        plx
        jsr show
        rep #$20                ; all four begin together
        phx
        ldx #1000
.pause: dex
        bne .pause
        plx
        sep #$20
        iny
        cpy #4
        bne .paddle
        jmp keys
; The byte A in hexadecimal at X of the text, and a space
show:   pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
        jsr .digit
        inx
        rts
.digit: cmp #10
        bcc .number
        adc #6
.number:
        adc #$B0
        sta long:$E00000,x
        inx
        rts

; ---- text ----
clear_text:
        ldx #$0400
        lda #$A0
.clear: sta $0000,x
        inx
        cpx #$0800
        bne .clear
        stz column
        stz row
        jmp find_line
; What the log says goes to the screen again
repeat: jsr clear_text
        ldx #log_start
.next:  cpx log_next
        beq .end
        lda abs:$0000,x
        phx
        jsr draw_char
        plx
        inx
        bra .next
.end:   rts
put_char:
        phx
        ldx log_next
        sta abs:$0000,x
        inx
        stx log_next
        plx
draw_char:
        pha
        phx
        phy
        cmp #10
        beq .newline
        ora #$80
        ldy #0
        sta (line_at)
        ldx line_at
        inx
        stx line_at
        inc column
        lda column
        cmp #39
        bcc .end
.newline:
        stz column
        inc row
        lda row
        cmp #last_row+1
        bcc .find
        lda #last_row
        sta row
.find:  jsr find_line
.end:   ply
        plx
        pla
        rts
; The row's place: 400, a page's half for each of eight, and 40 for each eight
find_line:
        lda #0
        xba
        lda row
        and #7
        lsr a
        xba
        ror a
        clc
        rep #$20
        and #$0F80
        sta line_at
        sep #$20
        lda row
        lsr a
        lsr a
        lsr a
        rep #$20
        and #$00FF              ; (Y takes the other half as well)
        tay
        lda line_at
        clc
        adc #$0400
.third: dey
        bmi .set
        clc
        adc #40
        bra .third
.set:   sta line_at
        sep #$20
        rts

; The text at Y up to a 0
print:  lda abs:$0000,y
        beq .end
        jsr put_char
        iny
        bra print
.end:   rts
; GOOD if A is 0
verdict:
        ldy #good_text
        cmp #0
        beq print
        ldy #fault_text
        bra print
print_byte:
        pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .number
        adc #6
.number:
        adc #'0'
        jmp put_char
; X as five decimal digits
print_number:
        stx number
        ldx #0
.digit: lda #'0'
        sta text_at
        rep #$20
.less:  lda number
        cmp .powers,x
        bcc .show
        sbc .powers,x
        sta number
        inc text_at
        bra .less
.show:  sep #$20
        lda text_at
        jsr put_char
        inx
        inx
        cpx #10
        bne .digit
        rts
.powers: dw 10000,1000,100,10,1

title_text: db "VITRINE TESTS THE APPLE IIGS",10,0
ram_text: db "RAM 128K",0
more_text: db "BANKS ",0
mega2_text: db "MEGA II MEMORY",0
card_text: db "LANGUAGE CARD",0
loops_text: db "LOOPS A TICK ",0
slow_text: db " SLOW ",0
interrupts_text: db "INTERRUPTS ",0
clock_text: db "CLOCK ",0
disk_text: db "DISK CONTROLLER ",0
serial_text: db "SERIAL ",0
micro_text: db "KEYBOARD CONTROLLER",0
sound_text: db "SOUND",0
done_text: db "DONE",10,0
good_text: db " GOOD",10,0
fault_text: db " FAULT",10,0

        ds $FFEE-$,$FF
        dw interrupt
        ds $FFFC-$,$FF
        dw start
        dw start
