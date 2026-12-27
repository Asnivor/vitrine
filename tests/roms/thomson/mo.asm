; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own monitor for Thomson's MO computers and Olivetti's PC 128: 4K at $F000. Every machine finds out for itself which
; it is.

        cpu 6809
VIDEO   equ $0000
WORK    equ $20
IO      equ $A7C0
INK     equ $74
DISKROM equ $A000
PIA     equ IO
EXTRA   equ IO+$0B              ; which 16K are at $B000

        org $F000
start:  orcc #$50
        clr PIA+2
        clr PIA+3
        lda #$5F
        sta PIA
        lda #$7F
        sta PIA+1
        lda #$3C
        sta PIA+2
        sta PIA+3
        lda #$09                ; the dots, and a blue border
        sta PIA
        clr PIA+1
        jmp begin
        include "shared.asm"

dots:   lda #$09
        sta PIA
        rts
colours: lda #$08
        sta PIA
ports:  rts

; the bank A, or the carry
select: ldb KIND
        bitb #2
        beq .old
        cmpa #8                 ; 0 is the picture and 1 is here
        bcc .none
        cmpa #2
        bcs .none
        ldb #$10
        stb GATE+3
        sta GATE+1
        clra
        rts
.none:  orcc #1
        rts
.old:   tsta                    ; the MO5's memory goes on for 16K, and that is all here
        bne .none
        clra
        rts

frame:  tst PIA+1
.wait:  tst PIA+3
        bpl .wait
        rts
count:  bsr frame
        ldx #0
        tst PIA+1
.loop:  leax 1,x
        tst PIA+3
        bpl .loop
        rts

; one interrupt a picture
interrupts: clr FRAMES
        tst PIA+1
        lda #$3D
        sta PIA+3
        andcc #$EF
        ldx #11250
.wait:  leax -1,x
        bne .wait
        orcc #$10
        lda #$3C
        sta PIA+3
        rts
irq:    tst PIA+1
        inc FRAMES
none:   rti

buzzer: lda #60
.tone:  ldx #300
.wave:  ldb #1
        bsr .half
        clrb
        bsr .half
        leax -1,x
        bne .wave
        suba #20
        bne .tone
        rts
.half:  stb PIA+1
        pshs a
.wait:  deca
        bne .wait
        puls a,pc

; the MO5's one BASIC and the memory of its extension, or the four banks of the later machines
software: lda KIND
        bita #2
        bne .later
        lda $D000
        jsr put
        ldx #t_extra
        jsr print
        ldy #0
        lda #$0F                ; its four banks at $B000, to be written
.mark:  sta EXTRA
        sta $B000
        deca
        cmpa #$0B
        bne .mark
        lda #$0F
.bank:  sta EXTRA
        cmpa $B000
        beq .right
        leay 1,y
.right: ldx #$F000
        stx LIMIT
        ldx #$B000
        pshs a
        jsr ramtest
        puls a
        deca
        cmpa #$0B
        bne .bank
        clr EXTRA
        jmp verdict
.later: clr PIA+2               ; A5 is half of the choice
        lda #$7F
        sta PIA
        lda #$3C
        sta PIA+2
        clrb
.four:  clra
        bitb #2
        beq .low
        lda #$10
.low:   ora #$24                ; and the border
        sta BORDER
        lda #$09
        bitb #1
        beq .first
        lda #$29
.first: sta PIA
        lda $D000
        jsr put
        incb
        cmpb #4
        bne .four
        lda #4
        sta BORDER
        clr PIA+2
        lda #$5F
        sta PIA
        lda #$3C
        sta PIA+2
        jmp dots

; ---- the keys: eight rows of eight, and the MO6's ninth ----
keys:   lda #13
        ldx #t_keys
        jsr line
        clrb
.row:   lda #1
        sta THIS
.key:   stb PIA+1
        tst PIA+1               ; the bit 7
        bpl .up
        orcc #1
        bra .shift
.up:    andcc #$FE
.shift: rol THIS
        bcs .done
        addb #$10
        bra .key
.done:  lda THIS
        jsr hex
        andb #$0F
        addb #2
        cmpb #$10
        bne .row
        lda KIND
        bita #2
        beq .rest
        lda #$01
        sta PIA
        ldd #$0100
        sta THIS
.key9:  stb PIA+1
        tst PIA+1
        bpl .up9
        orcc #1
        bra .shift9
.up9:   andcc #$FE
.shift9: rol THIS
        bcs .done9
        addb #$10
        bra .key9
.done9: lda #$09
        sta PIA
        lda THIS
        jsr hex
.rest:  jsr sticks
        bra keys

t_first: db "MO5",0
t_paged: db "MO6",0
t_extra: db " 64K AT B000 ",0

        org $FFF0
        dwbe none,none,none,none,irq,none,none,start
