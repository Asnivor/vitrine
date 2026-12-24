; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; What the 6502 single-board computers' test ROMs do alike. Each board gives:
;   INIT          its ports, and its other RAM's test: zero when that is good
;   SHOW          lights the segments in A (a to g from bit 0) of digit X, counted from the left; keeps X
;   HIDE          darkens digit X, where the display has no memory; keeps X
;   SCAN          the keys down of line X, a set bit for each, in A; keeps X
;   TIMERSTART    starts about 50 ms; TIMERDONE's result is negative when they are over
;   CLICK         turns the loudspeaker's line over, if there is one
;   DIGITS, WALK (segments to walk through), LINES (of keys, at most 8)
; What was found is written at $0200 as text, one line of 66 characters. In the end the digits show the loops counted
; (four of them) and how many keys have been seen (two). The digits after the first six stay dark.
PTR     equ $00
SEEN    equ $10                 ; eight bytes: the keys seen, a line each
SHOWN   equ $20                 ; what the digits show, as segments
LOOPS   equ $28
KEYS    equ $2A
DIGIT   equ $2B
SEGMENT equ $2C
LEVEL   equ $2D
TEXT    equ $0200
F_RAM   equ TEXT+4
F_CHIP  equ TEXT+15
F_K     equ TEXT+23
F_LOOPS equ TEXT+33
F_KEYS  equ TEXT+44
F_DONE  equ TEXT+62

; ---- the first 1K, before there is a stack: Y counts the faults
start:  sei
        cld
        ldy #0
        ldx #0
.fill:  txa                     ; each page has a pattern of its own, so that a stuck address line shows
        eor #$55
        sta $0000,x
        eor #$11
        sta $0100,x
        eor #$33
        sta $0200,x
        eor #$77
        sta $0300,x
        inx
        bne .fill
.check: txa
        eor #$55
        cmp $0000,x
        bne .bad
        eor #$11
        cmp $0100,x
        bne .bad
        eor #$33
        cmp $0200,x
        bne .bad
        eor #$77
        cmp $0300,x
        beq .turn
.bad:   iny
        bne .turn
        dey
.turn:  txa                     ; and once more with every bit turned over
        eor #$AA
        sta $0000,x
        cmp $0000,x
        bne .worse
        sta $0100,x
        cmp $0100,x
        bne .worse
        sta $0200,x
        cmp $0200,x
        bne .worse
        sta $0300,x
        cmp $0300,x
        beq .next
.worse: ldy #1
.next:  inx
        bne .check
        dex
        txs
        sty DIGIT

        ldx #65
.text:  lda message,x
        sta TEXT,x
        dex
        bpl .text
        lda #0
        ldx #7
.clear: sta SEEN,x
        sta SHOWN,x
        dex
        bpl .clear
        sta LOOPS
        sta LOOPS+1
        sta KEYS
        sta LEVEL
        lda DIGIT
        beq .ramok
        ldx #0
        jsr bad
.ramok: jsr INIT
        beq .chipok
        ldx #11
        jsr bad
.chipok:

; ---- how many K there are: each page is tried by itself, up to $7F00
        lda #0
        sta PTR
        lda #4
        sta PTR+1
        ldy #0
.page:  lda PTR+1
        eor #$A5
        sta (PTR),y
        cmp (PTR),y
        bne .end
        eor #$FF
        sta (PTR),y
        cmp (PTR),y
        bne .end
        lda $0000               ; a mirror of the first page would have changed the pointer
        bne .end
        inc PTR+1
        bpl .page
.end:   lda PTR+1
        lsr a
        lsr a
        ldx #F_K-TEXT
        jsr hex

; ---- every segment of every digit by itself, 8 ms each
        ldx #0
.digit: stx DIGIT
        lda #1
.walk:  sta SEGMENT
        ldx DIGIT
        jsr SHOW
        lda #8
        jsr wait
        lda SEGMENT
        asl a
        cmp #(1<<WALK)&$FF
        bne .walk
        ldx DIGIT
        lda #0
        jsr SHOW
        inx
        cpx #DIGITS
        bne .digit

; ---- the loudspeaker: about 500 and 1000 Hz, 200 ms each
        ldy #200
.low:   jsr CLICK
        lda #1
        jsr wait
        dey
        bne .low
        ldy #0
.high:  jsr CLICK
        ldx #98
.half:  dex
        bne .half
        dey
        bne .high

; ---- loops while the timer runs
        jsr TIMERSTART
.count: inc LOOPS
        bne .same
        inc LOOPS+1
.same:  jsr TIMERDONE
        bpl .count
        lda LOOPS+1
        ldx #F_LOOPS-TEXT
        jsr hex
        lda LOOPS
        jsr hex
        ldx #3
.done:  lda word_done,x
        sta F_DONE,x
        dex
        bpl .done

; ---- the keys for ever, with the digits shown in between
forever:
        ldx #0
.line:  jsr SCAN
        ora SEEN,x
        sta SEEN,x
        inx
        cpx #LINES
        bne .line
        lda #0
        sta KEYS
        ldx #LINES-1
.tally: lda SEEN,x
.bits:  asl a
        bcc .none
        inc KEYS
.none:  cmp #0
        bne .bits
        dex
        bpl .tally
        lda #0
        sta DIGIT
        ldx #F_KEYS-TEXT
.write: ldy DIGIT
        lda SEEN,y
        jsr hex
        inc DIGIT
        ldy DIGIT
        cpy #LINES
        bne .write
        lda LOOPS+1
        ldx #0
        jsr two
        lda LOOPS
        jsr two
        lda KEYS
        jsr two
        ldx #0
.show:  lda SHOWN,x
        jsr SHOW
        lda #1
        jsr wait
        jsr HIDE
        inx
        cpx #6
        bne .show
        beq forever

; A milliseconds, nearly; keeps X and Y
wait:   sta SEGMENT+3
        txa
        pha
.ms:    ldx #198
.loop:  dex
        bne .loop
        dec SEGMENT+3
        bne .ms
        pla
        tax
        rts

; A as two characters at TEXT+X, which moves on
hex:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .one
        pla
        and #$0F
.one:   tay
        lda figures,y
        sta TEXT,x
        inx
        rts
; A as segments at SHOWN+X, which moves on
two:    pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr .one
        pla
        and #$0F
.one:   tay
        lda shapes,y
        sta SHOWN,x
        inx
        rts
; the word GOOD at X becomes FAIL
bad:    lda word_fail
        sta F_RAM,x
        lda word_fail+1
        sta F_RAM+1,x
        lda word_fail+2
        sta F_RAM+2,x
        lda word_fail+3
        sta F_RAM+3,x
        rts

figures: db "0123456789ABCDEF"
shapes: db $3F,$06,$5B,$4F,$66,$6D,$7D,$07,$7F,$6F,$77,$7C,$39,$5E,$79,$71
word_fail: db "FAIL"
word_done: db "DONE"
message: db "RAM GOOD  CHIP GOOD  K ..  LOOPS ....  KEYS                       "
none:   rti
