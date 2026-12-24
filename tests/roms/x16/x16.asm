; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Commander X16: 16K in the place of the machine's ROM bank 0. The screen says:
;   line 0      the title
;   line 2      the RAM that is always there, 0000 to 9EFF
;   line 3      how many banks of 8K there are (0 is 256), and the first page of each
;   line 4      VERA's RAM, read back through its other data port
;   line 6      loops in a picture, which is how fast the 65C02 is, and loops until a VIA's timer interrupts after 50000
;   line 7      what the management controller says of itself, and the clock chip's year, month, day, hour and minute
;   line 9      the sixteen colours
;   lines 11-   each key's number from the management controller, until ESC is let go; then DONE
; Between them come a sound of the sixteen voices, one of the converter, one of the YM2151, and pictures: tiles of 16
; colours that scroll and are drawn larger, a bitmap, and sprites. The text is in the RAM too, from 1000.
        cpu 65c02
PTR     equ $02                 ; variables
MARK    equ $04
FAULT   equ $05
COUNT   equ $06                 ; two bytes
FRAMES  equ $08
TICKED  equ $09
CODE    equ $0A
BITS    equ $0B
FROM    equ $0C                 ; a string
COPY    equ $0E                 ; where the text's next character goes in the RAM
BANKS   equ $10
COLOUR  equ $11
TEXT    equ $1000

RAMBANK equ $00
VIA     equ $9F00
PORTA   equ VIA+1
DDRA    equ VIA+3
TIMERL  equ VIA+4
TIMERH  equ VIA+5
ACR     equ VIA+11
VFLAGS  equ VIA+13
VENABLE equ VIA+14
VADDRL  equ $9F20
VADDRM  equ $9F21
VADDRH  equ $9F22
DATA0   equ $9F23
DATA1   equ $9F24
VCTRL   equ $9F25
VIEN    equ $9F26
VISR    equ $9F27
DCVIDEO equ $9F29
HSCALE  equ $9F2A
VSCALE  equ $9F2B
LAYER0  equ $9F2D
LAYER1  equ $9F34
PCMCTRL equ $9F3B
PCMRATE equ $9F3C
PCMDATA equ $9F3D
YMREG   equ $9F40
YMDATA  equ $9F41
SDA     equ 1                   ; the I2C bus, on the first VIA's port A
SCL     equ 2
SMC     equ $42
CLOCK   equ $6F
MAP     equ $B0                 ; the text's place in VERA's RAM is 1B000, a line 256 bytes
ESCUP   equ 110+$80

        org $C000
start:  sei
        cld
        ldx #$FF
        txs

; ---- pages 0 and 1, before anything is kept in them ----
        ldy #0
        ldx #2                  ; 0 and 1 are the bank registers
.fill:  txa
        eor #$55
        sta $00,x
        inx
        bne .fill
.fill1: txa
        eor #$AA
        sta $0100,x
        inx
        bne .fill1
        ldx #2
.check: txa
        eor #$55
        cmp $00,x
        beq .good
        iny
.good:  inx
        bne .check
.next:  txa
        eor #$AA
        cmp $0100,x
        beq .good1
        iny
.good1: inx
        bne .next
        sty FAULT

; ---- the rest up to 9EFF ----
        lda #$02
        ldy #$9F
        jsr ram
        lda FAULT
        pha
        lda #lo(TEXT)
        sta COPY
        lda #hi(TEXT)
        sta COPY+1
        jsr video
        ldx #0
        jsr say
        db "VITRINE X16 TEST ROM",0
        ldx #2
        jsr say
        db "LOW RAM ",0
        pla
        sta FAULT
        jsr verdict

; ---- the banks: those that aren't there keep nothing ----
        stz BANKS
        stz FAULT
        ldx #0                  ; the last first, so that a repeated bank would hold the lowest number
.write: dex
        stx RAMBANK
        stx $A000
        cpx #0
        bne .write
.read:  stx RAMBANK
        txa
        eor #$FF
        sta $A001               ; what the bus held last isn't what was written
        cpx $A000
        bne .none
        phx
        lda #$A0
        ldy #$A1
        jsr ram
        plx
        inc BANKS
        inx
        bne .read
.none:  ldx #3
        jsr say
        db "BANKS ",0
        lda BANKS
        jsr hex
        jsr space
        jsr verdict

; ---- VERA's RAM, 0 to 1AFFF ----
        stz FAULT
        jsr vfill
        stz VADDRL
        stz VADDRM
        lda #$10
        sta VADDRH
        lda #1                  ; read it by the other port
        sta VCTRL
        stz VADDRL
        stz VADDRM
        lda #$10
        sta VADDRH
        ldy #0
        ldx #0
.vread: tya
        eor VADDRM
        cmp DATA1
        beq .vgood
        lda #1
        sta FAULT
.vgood: iny
        bne .vread
        inx
        cpx #MAP
        bne .vread
        stz VCTRL
        ldx #4
        jsr say
        db "VERA RAM ",0
        jsr verdict

; ---- speed: a picture's loops, and a timer's ----
        lda #1
        sta VIEN
        cli
        jsr blank
        stz COUNT
        stz COUNT+1
        lda FRAMES
.loop:  inc COUNT
        bne .low
        inc COUNT+1
.low:   cmp FRAMES
        beq .loop
        ldx #6
        jsr say
        db "LOOPS ",0
        jsr count
        jsr space
        stz TICKED
        stz ACR
        lda #$C0
        sta VENABLE
        stz COUNT
        stz COUNT+1
        lda #lo(50000)
        sta TIMERL
        lda #hi(50000)
        sta TIMERH
.tick:  inc COUNT
        bne .low1
        inc COUNT+1
.low1:  lda TICKED
        beq .tick
        lda #$7F
        sta VENABLE
        jsr count

; ---- the chips on the I2C bus ----
        ldx #7
        jsr say
        db "SMC ",0
        lda #SMC
        ldy #$30
        jsr ask
        jsr hex
        jsr say2
        db " CLOCK ",0
        ldy #6                  ; the year, month, day
.date:  phy
        lda #CLOCK
        jsr ask
        jsr hex
        ply
        dey
        cpy #3
        bne .date
        jsr space
        ldy #2                  ; the hour and minute
        lda #CLOCK
        jsr ask
        jsr hex
        ldy #1
        lda #CLOCK
        jsr ask
        jsr hex

; ---- the colours ----
        ldx #9
        jsr place
        ldx #0
.bar:   txa
        asl a
        asl a
        asl a
        asl a
        sta COLOUR
        jsr space
        jsr space
        inx
        cpx #16
        bne .bar
        lda #$61
        sta COLOUR
        ldx #20
        jsr frames

        jsr sound
        jsr pictures

; ---- the keyboard ----
        ldx #11
        jsr say
        db "KEYS",0
        ldx #12
.row:   phx
        jsr place
        lda #16
        sta CODE
.key:   lda #SMC
        ldy #$07
        jsr ask
        cmp #0
        beq .key
        pha
        jsr hex
        jsr space
        pla
        cmp #ESCUP
        beq .end
        dec CODE
        bne .key
        plx
        inx
        cpx #24
        bne .row
        ldx #12
        bra .row
.end:   plx
        ldx #25
        jsr say
        db "DONE",0
        sei
.stop:  wai
        bra .stop

; ---- sound ----
sound:  ldx #0                  ; the sixteen voices, a chord of every waveform
        lda #$C0
        jsr vset
.voice: txa
        asl a
        asl a
        asl a
        sta DATA0               ; frequency
        txa
        lsr a
        clc
        adc #2
        sta DATA0
        txa
        and #1
        inc a
        asl a
        asl a
        asl a
        asl a
        asl a
        asl a
        ora #$28
        sta DATA0               ; left, then right
        txa
        and #3
        asl a
        asl a
        asl a
        asl a
        asl a
        asl a
        ora #$20
        sta DATA0
        inx
        cpx #16
        bne .voice
        ldx #20
        jsr frames
        lda #$C0
        jsr vset
        ldx #64
.quiet: stz DATA0
        dex
        bne .quiet

        stz PCMRATE             ; the converter: 8 bits, one channel, a rising tone
        lda #$8F
        sta PCMCTRL
        lda #$0F
        sta PCMCTRL
        ldy #0
.fifo:  tya
        asl a
        asl a
        asl a
        sta PCMDATA
        tya
        lsr a
        sta PCMDATA
        iny
        bne .fifo
        lda #64
        sta PCMRATE
        ldx #6
        jsr frames
        stz PCMRATE

        ldx #0                  ; the YM2151: one note, all four operators heard
.ym:    lda notes,x
        cmp #$FF
        beq .play
        jsr ymwait
        lda notes,x
        sta YMREG
        inx
        lda notes,x
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        sta YMDATA
        inx
        bra .ym
.play:  ldx #20
        jsr frames
        jsr ymwait
        lda #$08
        sta YMREG
        ldx #20
.pause: dex
        bne .pause
        stz YMDATA
        rts

ymwait: bit YMDATA
        bmi ymwait
        rts

; A tone on channel 0: the volumes, pitch, envelopes, and all operators on.
notes:  db $20,$C7, $28,$4A, $30,$00, $38,$00
        db $40,$01,$48,$02,$50,$01,$58,$04
        db $60,$18,$68,$20,$70,$18,$78,$20
        db $80,$1F,$88,$1F,$90,$1F,$98,$1F
        db $A0,$05,$A8,$05,$B0,$05,$B8,$05
        db $C0,$00,$C8,$00,$D0,$00,$D8,$00
        db $E0,$2F,$E8,$2F,$F0,$2F,$F8,$2F
        db $08,$78,$FF

; ---- pictures ----
pictures:
        jsr vfill               ; the RAM test's values make a map of tiles, tiles, a bitmap and sprites
        lda #$12                ; layer 0: 64 by 32 tiles of 16 colours
        sta LAYER0
        lda #$40                ; the map from 08000
        sta LAYER0+1
        lda #$03                ; tiles of 16 by 16 from 0
        sta LAYER0+2
        lda #$11                ; that layer alone, VGA
        sta DCVIDEO
        ldx #0
.move:  stx LAYER0+3
        stx LAYER0+5
        phx
        ldx #1
        jsr frames
        plx
        inx
        cpx #8
        bne .move
        lda #48                 ; larger, which fractions do
        sta HSCALE
        sta VSCALE
        ldx #4
        jsr frames
        lda #64                 ; twice as large, and a bitmap of 256 colours, 320 wide
        sta HSCALE
        sta VSCALE
        stz LAYER0+3
        stz LAYER0+5
        lda #$07
        sta LAYER0
        stz LAYER0+2
        ldx #4
        jsr frames
        lda #$06                ; and one of 16, with other colours
        sta LAYER0
        lda #2
        sta LAYER0+4
        ldx #4
        jsr frames
        lda #128
        sta HSCALE
        sta VSCALE

        lda #0                  ; sixteen sprites of every size, some turned
        sta VADDRL
        lda #$FC
        sta VADDRM
        lda #$11
        sta VADDRH
        ldx #0
.one:   txa
        asl a
        asl a
        sta DATA0               ; its picture
        txa
        and #1                  ; and depth of colour
        beq .plain
        lda #$80
.plain: sta DATA0
        txa
        asl a
        asl a
        asl a
        asl a
        asl a
        sta DATA0               ; across
        stz DATA0
        txa
        asl a
        asl a
        asl a
        asl a
        clc
        adc #90
        sta DATA0               ; down
        stz DATA0
        txa
        and #3
        ora #$08                ; in front of layer 0, turned as its number says
        sta DATA0
        txa
        asl a
        asl a
        asl a
        asl a
        ora #3
        sta DATA0
        inx
        cpx #16
        bne .one
        lda #$51
        sta DCVIDEO
        ldx #6
        jsr frames
        lda #$52                ; the same for a television, then in black and white
        sta DCVIDEO
        ldx #4
        jsr frames
        lda #$56
        sta DCVIDEO
        ldx #4
        jsr frames
        stz LAYER0+4
        lda #$21                ; and the text again
        sta DCVIDEO
        rts

; ---- subroutines ----
; Tests the RAM from page A to before page Y.
ram:    sta MARK
        sty CODE
        sta PTR+1
        stz PTR
        ldy #0
.fill:  tya
        eor PTR+1
        eor #$55
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        lda PTR+1
        cmp CODE
        bne .fill
        lda MARK
        sta PTR+1
.check: tya
        eor PTR+1
        eor #$55
        cmp (PTR),y
        bne .bad
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .good
.bad:   lda #1
        sta FAULT
.good:  iny
        bne .check
        inc PTR+1
        lda PTR+1
        cmp CODE
        bne .check
        rts

; Fills VERA's RAM up to the text: each byte its address's low byte mixed with the next.
vfill:  stz VCTRL
        stz VADDRL
        stz VADDRM
        lda #$10
        sta VADDRH
        ldx #MAP
        ldy #0
.byte:  tya
        eor VADDRM
        sta DATA0
        iny
        bne .byte
        dex
        bne .byte
        ldx #$B0                ; the bank bit is not in it, so there is a second round, of the rest
.rest:  lda VADDRH
        and #1
        bne .high
.fill:  tya
        eor VADDRM
        sta DATA0
        iny
        bne .fill
        bra .rest
.high:  lda VADDRM
        cmp #MAP
        beq .done
.more:  tya
        eor VADDRM
        sta DATA0
        iny
        bne .more
        bra .high
.done:  rts

; Data port 0 at 1F9xx, where the voices are: xx is A.
vset:   sta VADDRL
        lda #$F9
        sta VADDRM
        lda #$11
        sta VADDRH
        rts

; The text on layer 1, 128 by 64 characters, with our letters.
video:  stz VCTRL
        stz VIEN
        stz VADDRL              ; clear it
        lda #MAP
        sta VADDRM
        lda #$11
        sta VADDRH
        ldx #64
        ldy #0
.line:  lda #' '
        sta DATA0
        lda #$61                ; white on blue
        sta DATA0
        iny
        bpl .line
        ldy #0
        dex
        bne .line
        stz VADDRL              ; the letters from 1F000; ours begin with the 32nd
        lda #$F1
        sta VADDRM
        lda #$11
        sta VADDRH
        lda #lo(font)
        sta PTR
        lda #hi(font)
        sta PTR+1
        ldx #2
        ldy #0
.dots:  lda (PTR),y
        sta DATA0
        iny
        bne .dots
        inc PTR+1
        dex
        bne .dots
        lda #$60                ; 128 by 64, one bit a pixel
        sta LAYER1
        lda #$D8
        sta LAYER1+1
        lda #$F8
        sta LAYER1+2
        stz LAYER1+3
        stz LAYER1+4
        stz LAYER1+5
        stz LAYER1+6
        lda #128
        sta HSCALE
        sta VSCALE
        lda #$21
        sta DCVIDEO
        lda #$61
        sta COLOUR
        rts

; Line X, from its start.
place:  stz VCTRL
        stz VADDRL
        txa
        clc
        adc #MAP
        sta VADDRM
        lda #$11
        sta VADDRH
        rts

; Puts character A on the screen, and into the RAM.
put:    sta DATA0
        sta (COPY)
        inc COPY
        bne .same
        inc COPY+1
.same:  lda COLOUR
        sta DATA0
        rts
space:  lda #' '
        bra put

; The text after the call, on line X or where the last ended.
say:    jsr place
say2:   pla
        sta FROM
        pla
        sta FROM+1
.next:  inc FROM
        bne .same
        inc FROM+1
.same:  lda (FROM)
        beq .end
        jsr put
        bra .next
.end:   lda FROM+1
        pha
        lda FROM
        pha
        rts

verdict:
        lda FAULT
        bne .bad
        jsr say2
        db "GOOD ",0
        rts
.bad:   jsr say2
        db "BAD ",0
        rts

count:  lda COUNT+1
        jsr hex
        lda COUNT
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #$0F
.digit: cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
        jmp put

; Waits for the next picture, or for X of them.
blank:  ldx #1
frames: lda FRAMES
.wait:  wai
        cmp FRAMES
        beq .wait
        dex
        bne frames
        rts

; Register Y of the chip A on the I2C bus, in A. A line is let go by making it an input.
ask:    pha
        stz PORTA
        jsr begin
        pla
        pha
        asl a
        jsr send
        tya
        jsr send
        jsr begin
        pla
        sec
        rol a
        jsr send
        ldx #8
        jsr free
.bit:   jsr high
        lda PORTA
        lsr a
        rol BITS
        jsr low
        dex
        bne .bit
        jsr free                ; no more
        jsr high
        jsr low
        jsr pull
        jsr high
        jsr free
        lda BITS
        rts
begin:  jsr free
        jsr high
        jsr pull
        bra low
send:   sta BITS
        ldx #8
.bit:   asl BITS
        bcs .one
        jsr pull
        bra .clock
.one:   jsr free
.clock: jsr high
        jsr low
        dex
        bne .bit
        jsr free                ; the acknowledgement isn't looked at
        jsr high
        bra low
free:   lda #SDA
        trb DDRA
        rts
pull:   lda #SDA
        tsb DDRA
        rts
low:    lda #SCL
        tsb DDRA
        rts
high:   lda #SCL
        trb DDRA
        rts

irq:    pha
        lda VISR
        and #1
        beq .timer
        sta VISR
        inc FRAMES
.timer: bit VFLAGS
        bvc .end
        lda TIMERL
        inc TICKED
.end:   pla
nmi:    rti

        include ../common/font.asm

        org $FFFA
        dw nmi, start, irq
