; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the Agats' test ROMs share. The rows of the screen:
;   0      the title
;   1-5    the memory
;   6      the interrupts: the loops between two frames', and how often the lines' came in the time of a frame
;   7      the tones on the loudspeaker and the tape
;   8-9    the controllers of the two kinds of drive, their boot ROMs, and what they say with no disk in
;   10     where the tests end
;   11-13  128 characters
;   15     the four paddles, the two buttons and the keyboard's case
;   17     the keyboard's last codes
; Before the last text the picture's modes are shown.
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
FRAMES  equ $F4
KEEP    equ $F5
SPOT    equ $F6
NOW     equ $F8                 ; the card test's
WRITE   equ $F9
BAD     equ $FA
TYPED   equ $FB
CARD    equ $FC
MARK    equ $FE
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0C00
MOVED   equ $0300
RAM_SKIP equ 0
LINES   equ 7
PER_ROW equ 7
KEYROW  equ 15

start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1
        sta TYPED
        lda #2
        ldx #TOP
        jsr region
        sta KEEP
        pla
        ora KEEP
        pha
        jsr early
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO
        jsr say
        db 0,0,"VITRINE TEST ROM - ",0
        ldx #lo(title)
        ldy #hi(title)
        jsr print
        jsr say
        db 0,1,"RAM 0000 TO ",0
        lda #TOP
        jsr hex
        jsr then
        db " ",0
        pla
        jsr verdict
        jsr memories
        jsr modes

        jsr say
        db 0,6,"LOOPS A FRAME ",0
        sei
        bit $C040
        jsr frame
        jsr count
        jsr then
        db " LINES' ",0
        lda #0
        sta IRQS
        sta IRQS+1
        jsr frame
        cli
        jsr frame
        sei
        lda IRQS+1
        jsr hex
        lda IRQS
        jsr hex
        bit $C020               ; off on the Agat-9
        bit $C05F               ; and on the 7

        jsr say
        db 0,7,"SOUND ",0
        ldx #0
.tone:  bit $C030
        bit $C020
        txa
        lsr a
        lsr a
        ora #$40
        tay
.half:  dey
        bne .half
        inx
        bne .tone
        jsr then
        db "DONE",0

        jsr say
        db 0,8,"140K ROM ",0
        lda SMALL_ROM
        eor #$5A
        jsr there
        lda SMALL+1             ; a phase, and the write protection
        lda SMALL
        lda SMALL+13
        lda SMALL+14
        pha
        jsr then
        db " ",0
        pla
        jsr hex
        lda SMALL+12
        jsr say
        db 0,9,"840K ROM ",0
        lda $C500
        eor #$A5
        jsr there
        lda #$80
        sta $C0D3
        lda #$C5
        sta $C0D0
        cmp $C0D0
        bne .no_8255
        jsr then
        db " 8255 GOOD ",0
        lda #4                  ; two tracks in, and two out again
        jsr steps
        lda #0
        jsr steps
        jmp .drives_done
.no_8255:
        jsr then
        db " 8255 NONE",0
.drives_done:
        lda #0
        sta COPYTO+1
        ldx #0
        stx COLUMN
        lda #11
        sta ROW
.letters: txa
        jsr putc
        lda COLUMN
        cmp #32
        bne .same
        lda #0
        sta COLUMN
        inc ROW
.same:  inx
        bpl .letters
        lda #hi(COPY)+3
        sta COPYTO+1
        jsr say
        db 0,10,"DONE",0
        jmp keys

there:  beq .good
        jsr then
        db "NONE",0
        rts
.good:  jmp verdict

steps:  sta $C0D2
        sta $C0D9
        nop
        sta $C0D9
        lda $C0D1
        jmp hex

; until the next frame's interrupt
frame:  lda FRAMES
.wait:  cmp FRAMES
        beq .wait
        rts

; the loops until the one after, on the screen
count:  ldx #0
        ldy #0
        lda FRAMES
.loop:  inx
        bne .low
        iny
.low:   cmp FRAMES
        beq .loop
        stx COUNT
        tya
        jsr hex
        lda COUNT
        jmp hex

nmi:    inc FRAMES
        rti
irq:    inc IRQS
        bne .low
        inc IRQS+1
.low:   rti

; the controls: each paddle's time, over 8, then the buttons and the case
scan:   cpx #4
        bcs .buttons
.busy:  lda $C064
        ora $C065
        ora $C066
        ora $C067
        bmi .busy
        ldy #0
        lda $C070
.time:  lda $C064,x
        bpl .over
        iny
        bne .time
        dey
.over:  tya
        lsr a
        lsr a
        lsr a
        rts
.buttons: lda $C061-4,x
        and #$80
        rts

between: lda $C000
        bpl .none
        ldx $C010
        and #$7F
        sta KEEP
        lda #17
        sta ROW
        lda TYPED
        sta COLUMN
        clc
        adc #1
        and #31
        sta TYPED
        lda KEEP
        jmp putc
.none:  rts

; the memory above D000, in each of the ways that `controls` lists: all are written first, each with bytes of its own.
; This part runs in the RAM, as the ROM goes away.
upper:  ldx #cards_end-cards
.move:  lda cards-1,x
        sta MOVED-1,x
        dex
        bne .move
        stx BAD
        lda #$FF
        sta WRITE
        jsr .all
        inc WRITE
        jsr .all
        lda BAD
        jmp verdict
.all:   ldy #0
.next:  ldx controls,y
        bmi .out
        sty KEEP
        lda WRITE
        bmi .writes
        txa
        ora #READS
        tax
.writes: jsr MOVED
        ldy KEEP
        iny
        bne .next
.out:   rts

cards:  sta UPPER,x             ; written on an Agat; read twice on an Apple
        lda UPPER,x
        lda UPPER,x
        txa
        and #$49
        sta NOW
        ldy #0
        sty PTR
        lda #$D0
.page:  sta PTR+1
        cmp #$E0
        bne .cell
        lda NOW
        and #1
        sta NOW
.cell:  tya
        eor PTR+1
        eor NOW
        bit WRITE
        bpl .look
        sta (PTR),y
        bmi .right
.look:  cmp (PTR),y
        beq .right
        lda #1
        sta BAD
.right: iny
        bne .cell
        lda PTR+1
        clc
        adc #1
        bne .page
        sta ROM_BACK
        lda ROM_BACK
        rts
cards_end:

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
