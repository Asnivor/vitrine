; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own monitor for Thomson's TO computers: 6K at $E800, which is all the TO7 and the TO7/70 have; the others' 8K have
; its first 2K a second time in front. Every machine finds out for itself which it is.

        cpu 6809
VIDEO   equ $4000
WORK    equ $60
IO      equ $E7C0
INK     equ $FC
DISKROM equ $E000
TIMER   equ IO                  ; the MC6846
PIA     equ IO+8

        org $E800
start:  orcc #$50
        lda #$30                ; quiet
        sta TIMER+1
        lda #$75
        sta TIMER+2
        lda #$21
        sta TIMER+3
        jmp begin
        include "shared.asm"

dots:   lda #$21
        sta TIMER+3
        rts
colours: lda #$20
        sta TIMER+3
        rts

; The TO7's keyboard has a wire for each row; its successors' lines B3 to B7 choose the bank.
ports:  clr PIA+2
        clr PIA+3
        clr PIA
        lda #$FF
        ldb GATE                ; nothing answers there on the TO7, and a counter on the others
        incb
        bne .later
        ldb GATE+1
        incb
        bne .later
        ldb #8
        stb KIND
        bra .set
.later: lda #$0F
.set:   sta PIA+1
        lda #$3C
        sta PIA+2
        sta PIA+3
        rts

; the bank A, or the carry
select: ldb KIND
        bitb #8
        bne .only
        bitb #2
        bne .page
        bitb #1
        bne .to9
        cmpa #6
        bra .outputs
.to9:   cmpa #10
.outputs: bcc .none
        ldx #lines
        ldb a,x
        clr PIA+3
        stb PIA+1
        ldb #$3C
        stb PIA+3
        ldb #$21                ; the last four are chosen by the MC6846
        suba #6
        bcs .port
        lsra
        bcc .even
        orb #$04
.even:  lsra
        bcc .port
        orb #$40
.port:  stb TIMER+3
        clra                    ; no carry
        rts
.page:  cmpa #2                 ; 0 is the picture and 1 is here
        bcs .none
        ldb #$10
        stb GATE+3
        sta GATE+1
        clra
        rts
.only:  tsta
        bne .none
        clra
        rts
.none:  orcc #1
        rts

frame:  tst PIA
.wait:  tst PIA+2
        bpl .wait
        rts
count:  bsr frame
        ldx #0
        tst PIA
.loop:  leax 1,x
        tst PIA+2
        bpl .loop
        rts

; the MC6846's timer goes round every 10000 cycles
interrupts: ldd #9999
        std TIMER+6
        lda #$42
        sta TIMER+5
        clr FRAMES
        andcc #$EF
        ldx #6563
.wait:  leax -1,x
        bne .wait
        orcc #$10
        clr TIMER+5
        rts
irq:    lda TIMER
        ldb TIMER+6
        inc FRAMES
none:   rti

; the MC6846's second line; on the later machines it silences the DAC instead
buzzer: lda #60
.tone:  ldx #300
.wave:  ldb #$38
        bsr .half
        ldb #$30
        bsr .half
        leax -1,x
        bne .wave
        suba #20
        bne .tone
        rts
.half:  stb TIMER+1
        pshs a
.wait:  deca
        bne .wait
        puls a,pc

; the four banks of BASIC and, on the TO9, what goes with it
software: lda KIND
        lsra
        bcc .none
        ldb #$25
        bitb KIND
        lda KIND
        bita #2
        bne .port
        ldb #$01                ; the TO9's first socket
.port:  bsr .four
        lda KIND
        bita #2
        bne .end
        ldb #$11
        bsr .four
        ldb #$21
        bsr .four
.end:   ldb #$21
        stb TIMER+3
        rts
.four:  stb TIMER+3
        clra
.bank:  pshs a
        ldx #0
        sta a,x
        lda $1000
        jsr put
        puls a
        inca
        cmpa #4
        bne .bank
        rts
.none:  lda $1000               ; an empty socket
        jmp hex

; ---- the keys ----
keys:   lda KIND
        bita #4
        lbne serial
        bita #2
        lbne pulses
        lda #13
        ldx #t_keys
        jsr line
        clrb
        lda KIND
        bita #8
        bne .to7
.row:   stb PIA+1
        lda PIA
        jsr hex
        incb
        cmpb #8
        bne .row
        bra .rest
.to7:   ldb #$FE
.wire:  stb PIA+1
        lda PIA
        jsr hex
        orcc #1
        rolb
        bcs .wire
.rest:  jsr sticks
        bra keys

; codes that come by the serial port
serial: lda #13
        ldx #t_keys
        jsr line
        lda KEY
        jsr hex
        jsr sticks
        lda IO+$1E
        lsra
        bcc serial
        lda IO+$1F
        sta KEY
        bra serial

; The keyboard with a processor of its own sends nine bits, the highest first: each is a pulse, and long or short is the time
; to the next.
pulses: lda #13
        ldx #t_keys
        jsr line
        lda KEY
        jsr hex
        jsr sticks
        lda TIMER
        bita #2
        beq pulses
        lda #$01                ; yes, send
        sta TIMER+3
        bsr .edge
        bcs .over
        lda #9
        sta THIS
.bit:   bsr .edge
        bcs .over
        cmpx #9
        lda #0
        rol KEY
        cmpx #9
        bcs .short
        inc KEY
.short: dec THIS
        bne .bit
.over:  lda #$21
        sta TIMER+3
        bra pulses
.edge:  ldx #0                  ; X counts to the next falling edge
        lda TIMER
        lda TIMER+3
.wait:  leax 1,x
        cmpx #2000
        beq .late
        lda TIMER
        bita #2
        beq .wait
        lda TIMER+3
        clra
        rts
.late:  orcc #1
        rts

lines:  db $0F,$17,$E7,$67,$A7,$27,$07,$07,$07,$07
t_first: db "TO7/70",0
t_paged: db "TO8",0

        org $FFF0
        dwbe none,none,none,none,irq,none,none,start
