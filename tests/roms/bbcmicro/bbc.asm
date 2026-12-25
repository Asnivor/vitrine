; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the BBC Micros: 16K in the place of the MOS, with models.asm's page for each model at C000 and its
; signs in the sideways sockets. It shows mode 2's sixteen colours for a second (not on a Model A, which hasn't the RAM), then
; writes in mode 7:
;   the model by its page, the processor by an instruction that only the CMOS ones have, and what each of the 16 sockets holds;
;   whether the RAM is good, and what more there is: a B+'s 12K, a Master's shadow screen, its 4K and 8K and its sideways RAM;
;   the loops counted in 10 ms of the system VIA's timer, and the time from one frame to the next;
;   the user VIA and the serial chip;
;   the keyboard's thirteen columns, each with every key that was down.
; Three tones, then silence.
; It writes on the screen, and in RAM from 0400 on as plain text. Nothing is between FC00 and FEFF, where the chips are, and
; all but the model's page is above E000, for a Master puts RAM below that.
        cpu 6502
PTR     equ $00                 ; variables, once page 0 is tested
TEXT    equ $02
CURSOR  equ $04
LOG     equ $06
FAULT   equ $08
END     equ $09                 ; the page after the RAM
LINE    equ $0A                 ; where the line begins
COUNT   equ $0C
SEED    equ $0E
LAST    equ $0F
TICKS   equ $10
STAGE   equ $11
KEY     equ $12
KEEP    equ $13
SEEN    equ $20                 ; thirteen bytes: the keyboard's columns
NOTES   equ $0400

CRTC    equ $FE00
ACIA    equ $FE08
ULA     equ $FE20
ROMSEL  equ $FE30
ACCCON  equ $FE34
VIA     equ $FE40
USER    equ $FE60

MODEL   equ $C000               ; 1 an A or B, 2 a B+, 3 a Master; then its name

        org $E000
start:  sei
        cld
        ldx #0                  ; page 0, and the stack's, with nothing but registers
        ldy #0
.zero:  txa
        eor #$55
        sta $00,x
        cmp $00,x
        bne .bad
        eor #$FF
        sta $00,x
        cmp $00,x
        bne .bad
        sta $0100,x
        cmp $0100,x
        bne .bad
        eor #$FF
        sta $0100,x
        cmp $0100,x
        beq .good
.bad:   ldy #$80
.good:  inx
        bne .zero
        sty FAULT
        lda #$7F
        sta VIA+14
        ldx #$40                ; 16K, which a Model A sees twice, or 32K
        lda #$55
        sta $0100
        lda #$AA
        sta $4100
        cmp $0100
        beq .sized
        ldx #$80
.sized: stx END
        ldx #$FF
        txs
        lda #2
        sta PTR+1
        lda #0
        sta PTR
        sta SEED
        jsr fill
        lda #2
        sta PTR+1
        jsr look

        lda #lo(NOTES)
        sta LOG
        lda #hi(NOTES)
        sta LOG+1
        lda #$FF                ; the slow bus: port A out, the latch's eight lines high (no sound, no keyboard interrupt)
        sta VIA+3
        lda #$0F
        sta VIA+2
        ldx #15
.latch: stx VIA
        dex
        cpx #7
        bne .latch
        lda #$9F
        jsr sound
        lda #$BF
        jsr sound
        lda #$DF
        jsr sound
        lda #$FF
        jsr sound
        lda #$04                ; the frame's beginning, on CA1
        sta VIA+12
        lda END
        bpl .text
        jsr colours
.text:
        ldx #11
.crtc:  stx CRTC
        lda mode7,x
        sta CRTC+1
        dex
        bpl .crtc
        ldx #12
        stx CRTC
        lda #$28
        sta CRTC+1
        inx
        stx CRTC
        lda #0
        sta CRTC+1
        lda #$4B
        sta ULA
        ldx #0
        lda #$20
.clear: sta $7C00,x
        sta $7D00,x
        sta $7E00,x
        sta $7F00,x
        inx
        bne .clear
        lda #0
        sta CURSOR
        sta LINE
        lda #$7C
        sta CURSOR+1
        sta LINE+1

        lda #lo(t_title)
        ldy #hi(t_title)
        jsr write
        lda #lo(MODEL+1)
        ldy #hi(MODEL+1)
        jsr write
        lda #lo(t_cpu)
        ldy #hi(t_cpu)
        jsr write
        lda #1
        db $1A                  ; INC A, which an NMOS 6502 passes by
        cmp #2
        beq .cmos
        lda #lo(t_nmos)
        ldy #hi(t_nmos)
        bne .cpu
.cmos:  lda #lo(t_cmos)
        ldy #hi(t_cmos)
.cpu:   jsr write
        jsr sockets
        lda #lo(t_ram)
        ldy #hi(t_ram)
        jsr write
        lda END
        lsr a
        lsr a
        jsr number
        lda #'K'
        jsr put
        lda FAULT
        jsr verdict
        jsr more
        jsr timers
        lda #lo(t_user)
        ldy #hi(t_user)
        jsr write
        lda #$FF                ; the user VIA keeps what is written to a direction register
        sta USER+2
        lda #$5A
        sta USER+2
        lda USER+2
        eor #$5A
        jsr there
        lda #0
        sta USER+2
        lda #lo(t_acia)
        ldy #hi(t_acia)
        jsr write
        lda #3                  ; reset, then on: it may send
        sta ACIA
        lda #$15
        sta ACIA
        lda ACIA
        and #$02
        eor #$02
        jsr there
        lda #lo(t_colours)
        ldy #hi(t_colours)
        jsr write
        ldx #$91                ; mode 7's block graphics in its seven colours
.block: txa
        jsr show
        lda #$FF
        jsr show
        jsr show
        jsr show
        inx
        cpx #$98
        bne .block
        lda #lo($7C00+20*40)
        sta LINE
        sta CURSOR
        lda #hi($7C00+20*40)
        sta LINE+1
        sta CURSOR+1
        lda #lo(t_keys)
        ldy #hi(t_keys)
        jsr write
        jsr newline

        ldx #12
        lda #0
.none:  sta SEEN,x
        dex
        bpl .none
        sta TICKS
        lda #$FF
        sta STAGE
        lda #$82
        sta VIA+14
        sta VIA+13
        cli
forever:
        lda TICKS
.wait:  cmp TICKS
        beq .wait
        jsr keys
        lda LINE                ; the columns again in the same places
        sta CURSOR
        lda LINE+1
        sta CURSOR+1
        lda LOG
        pha
        lda LOG+1
        pha
        ldx #0
.show:  lda SEEN,x
        jsr hex
        lda #' '
        jsr put
        inx
        cpx #13
        bne .show
        pla
        sta LOG+1
        pla
        sta LOG
        lda TICKS               ; every 32 frames another tone
        lsr a
        lsr a
        lsr a
        lsr a
        lsr a
        cmp STAGE
        beq forever
        sta STAGE
        cmp #3
        bcs .quiet
        tax
        lda tones,x
        jsr sound
        lda #$10
        jsr sound
        lda #$92
        jsr sound
        jmp forever
.quiet: lda #$9F
        jsr sound
        jmp forever

irq:    pha
        lda #$02
        sta VIA+13
        inc TICKS
        pla
nmi:    rti

; ---- mode 2: 80 cells of 8 bytes by 32, a colour every five cells, for 50 frames
colours:
        ldx #11
.crtc:  stx CRTC
        lda mode2,x
        sta CRTC+1
        dex
        bpl .crtc
        ldx #12
        stx CRTC
        lda #$06
        sta CRTC+1
        inx
        stx CRTC
        lda #0
        sta CRTC+1
        lda #$F4
        sta ULA
        ldx #0                  ; the palette: each colour itself
.pal:   txa
        asl a
        asl a
        asl a
        asl a
        stx KEEP
        ora KEEP
        eor #7
        sta ULA+1
        inx
        cpx #16
        bne .pal
        lda #0
        sta PTR
        lda #$30
        sta PTR+1
.row:   ldx #0
.bar:   lda pixels,x
        ldy #39
.cell:  sta (PTR),y
        dey
        bpl .cell
        lda PTR
        clc
        adc #40
        sta PTR
        bcc .same
        inc PTR+1
.same:  inx
        cpx #16
        bne .bar
        lda PTR+1
        bpl .row
        ldx #50
.frame: lda #2
        sta VIA+13
.sync:  bit VIA+13
        beq .sync
        dex
        bne .frame
        rts
pixels: db $00,$03,$0C,$0F,$30,$33,$3C,$3F,$C0,$C3,$CC,$CF,$F0,$F3,$FC,$FF

; ---- the sixteen sockets: a sign's letter from a ROM, R for RAM, - for nothing
sockets:
        lda #lo(t_sockets)
        ldy #hi(t_sockets)
        jsr write
        ldx #0
.next:  stx ROMSEL
        lda #$55                ; (a Master's empty socket reads as what the picture fetched last: two tries)
        sta $8000
        cmp $8000
        bne .rom
        lda #$AA
        sta $8000
        cmp $8000
        bne .rom
        lda #'R'
        bne .put
.rom:   lda $8001               ; (a sign has the same in its next byte)
        cmp $8000
        bne .empty
        cmp #'A'
        bcc .empty
        cmp #'Z'+1
        bcc .put
.empty: lda #'-'
.put:   jsr put
        inx
        cpx #16
        bne .next
        rts

; ---- what a B+ and a Master have more
more:   lda MODEL
        cmp #2
        bcs .has
        rts
.has:   bne .master
        lda #lo(t_plus)         ; the B+'s 12K, at 8000 with bit 7
        ldy #hi(t_plus)
        jsr write
        ldx #$80
        stx ROMSEL
        ldy #$B0
        jsr area
        lda #0
        sta ROMSEL
        rts
.master: lda #lo(t_shadow)      ; 20K under the screen
        ldy #hi(t_shadow)
        jsr write
        lda #$04
        sta ACCCON
        ldx #$30
        ldy #$80
        jsr shadow
        lda #lo(t_andy)         ; 4K over the sideways ROMs
        ldy #hi(t_andy)
        jsr write
        ldx #$80
        stx ROMSEL
        ldy #$90
        jsr area
        lda #0
        sta ROMSEL
        lda #lo(t_hazel)        ; 8K over the MOS
        ldy #hi(t_hazel)
        jsr write
        lda #$08
        sta ACCCON
        ldx #$C0
        ldy #$E0
        jsr shadow
        lda #lo(t_side)         ; 64K in the sockets 4 to 7
        ldy #hi(t_side)
        jsr write
        lda #0
        sta FAULT
        ldx #4
.fill:  jsr .bank
        jsr fill
        ldx SEED
        inx
        cpx #8
        bne .fill
        ldx #4
.look:  jsr .bank
        jsr look
        ldx SEED
        inx
        cpx #8
        bne .look
        lda FAULT
        jmp verdict
.bank:  stx ROMSEL
        stx SEED
        lda #$80
        sta PTR+1
        lda #$C0
        sta END
        rts
; from page X to page Y, tried and judged
area:   lda #0
        sta FAULT
        sty END
        stx PTR+1
        stx KEEP
        jsr fill
        ldx KEEP
        stx PTR+1
        jsr look
        lda FAULT
        jmp verdict
; the same with the RAM behind the screen or the MOS: it must be other RAM than what was there, and go away again
shadow: lda #0
        sta FAULT
        sty END
        stx PTR+1
        stx KEEP
        jsr fill
        ldx KEEP
        stx PTR+1
        jsr look
        lda #0
        sta ACCCON
        lda FAULT
        jmp verdict

; ---- from (PTR) to END, a pattern of its own for every page; then the same looked at, and tried the other way about
fill:   ldy #0
.byte:  tya
        eor PTR+1
        eor SEED
        sta (PTR),y
        iny
        bne .byte
        inc PTR+1
        lda PTR+1
        cmp END
        bne .byte
        rts
look:   ldy #0
.byte:  tya
        eor PTR+1
        eor SEED
        cmp (PTR),y
        beq .right
        inc FAULT
.right: eor #$FF
        sta (PTR),y
        cmp (PTR),y
        beq .good
        inc FAULT
.good:  iny
        bne .byte
        inc PTR+1
        lda PTR+1
        cmp END
        bne .byte
        rts

; ---- the system VIA's timers: loops in 10,000 of its cycles, then the cycles from one frame to the next
timers: lda #lo(t_speed)
        ldy #hi(t_speed)
        jsr write
        lda #0
        sta VIA+11
        sta COUNT
        sta COUNT+1
        lda #lo(9998)
        sta VIA+4
        lda #hi(9998)
        sta VIA+5
.count: inc COUNT
        bne .low
        inc COUNT+1
.low:   bit VIA+13
        bvc .count
        lda COUNT+1
        jsr hex
        lda COUNT
        jsr hex
        lda #lo(t_frame)
        ldy #hi(t_frame)
        jsr write
        lda #2
        sta VIA+13
.edge:  bit VIA+13
        beq .edge
        ldx #$FF
        stx VIA+8
        stx VIA+9
        sta VIA+13
.next:  bit VIA+13
        beq .next
.again: lda VIA+9               ; (the high byte must not change between)
        ldx VIA+8
        cmp VIA+9
        bne .again
        eor #$FF
        jsr hex
        txa
        eor #$FF
        and #$F0                ; the loops' own time would show in the last digit
        jmp hex

; ---- the keyboard: a key's number goes out on port A, bit 7 comes back when it is down
keys:   lda #$03
        sta VIA
        lda #$7F
        sta VIA+3
        ldx #12
.column: lda #0
        sta KEEP
        txa
        ora #$70
.row:   sta VIA+15
        sta KEY
        nop
        nop
        lda VIA+15
        asl a
        rol KEEP
        lda KEY
        sec
        sbc #$10
        bcs .row
        lda KEEP
        ora SEEN,x
        sta SEEN,x
        dex
        bpl .column
        lda #$0B
        sta VIA
        lda #$FF
        sta VIA+3
        rts

; ---- a byte for the sound chip: write enable low for 8 microseconds
sound:  sta VIA+15
        lda #$00
        sta VIA
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        nop
        lda #$08
        sta VIA
        rts

; ---- writing: text to 0, a number under 100, two hexadecimal digits, a character. X is kept.
there:  beq .yes
        lda #lo(t_none)
        ldy #hi(t_none)
        jmp write
.yes:   lda #0
verdict:
        beq .good
        lda #lo(t_fault)
        ldy #hi(t_fault)
        jmp write
.good:  lda #lo(t_good)
        ldy #hi(t_good)
write:  sta TEXT
        sty TEXT+1
        ldy #0
.next:  lda (TEXT),y
        beq .done
        cmp #13
        bne .char
        jsr newline
        jmp .on
.char:  jsr put
.on:    iny
        bne .next
.done:  rts
number: ldy #'0'-1
.tens:  iny
        sec
        sbc #10
        bcs .tens
        adc #10+'0'
        pha
        tya
        jsr put
        pla
        jmp put
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .digit
        pla
        and #15
.digit: cmp #10
        bcc .low
        adc #6
.low:   adc #'0'
put:    sty PTR
        ldy #0
        sta (LOG),y
        inc LOG
        bne .page
        inc LOG+1
.page:  ldy PTR
show:   sty PTR                 ; on the screen alone
        ldy #0
        sta (CURSOR),y
        inc CURSOR
        bne .same
        inc CURSOR+1
.same:  ldy PTR
        pha
        lda #0
        sta PTR
        pla
        rts
newline:
        lda #' '
        jsr put
        lda LINE
        clc
        adc #40
        sta LINE
        sta CURSOR
        lda LINE+1
        adc #0
        sta LINE+1
        sta CURSOR+1
        rts

mode7:  db $3F,$28,$33,$24,$1E,$02,$19,$1B,$93,$12,$72,$13
mode2:  db $7F,$50,$62,$28,$26,$00,$20,$22,$01,$07,$67,$08
tones:  db $8D,$8A,$87
t_title: db "VITRINE TEST ROM - ",0
t_cpu:  db 13,"PROCESSOR ",0
t_nmos: db "6502",0
t_cmos: db "65C12",0
t_sockets: db 13,"SOCKETS 0 TO 15 ",0
t_ram:  db 13,"RAM ",0
t_plus: db 13,"12K MORE",0
t_shadow: db 13,"SHADOW 20K",0
t_andy: db 13,"RAM AT 8000 4K",0
t_hazel: db 13,"RAM AT C000 8K",0
t_side: db 13,"SIDEWAYS RAM 64K",0
t_speed: db 13,"LOOPS IN 10 MS ",0
t_frame: db 13,"FRAME ",0
t_user: db 13,"USER VIA",0
t_acia: db 13,"SERIAL CHIP",0
t_colours: db 13,"COLOURS",13,0
t_keys: db "KEYS",0
t_good: db " GOOD",0
t_fault: db " FAULT",0
t_none: db " NONE",0

        ds $FFFA-$,$FF
        dw nmi,start,irq
