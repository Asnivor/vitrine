; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test ROM for the Acorn Atom: 16K from $C000, for BASIC, the floating-point ROM, the disk pack's ROM and
; the kernel, in that order. All of it but three marks is in the kernel's place. The rows of the screen:
;   0      the title
;   2-4    the RAM: the 1K at 0, what there is from $2800 and from $8000 on, and the disk pack's own at $2000,
;          to the page given
;   5      the ROMs at $D000 and $E000
;   6      the 6522: a latch read back, and the loops until its timer interrupts, 50000 cycles later
;   7      the loops between two fields, by the 6847's signal at port C
;   8      the 8271 of the disk pack, and the loops counted while it seeks, which ends on the next row
;   9      three tones by the loudspeaker's bit
;   10-13  every byte: letters, inverse letters and the 6847's small blocks
;   14-15  the keyboard's ten columns and the REPT key's port
; Before the text comes a picture in each of the eight graphics modes, in both sets of colours.
        cpu 6502
VARS    equ $E0
COUNT   equ $F0
NMIS    equ $F2
RESULT  equ $F3
IRQS    equ $F4
IDLE    equ $C0
SEEN    equ $D0
COPY    equ $0200
SCREEN  equ $8000
PPI     equ $B000
VIA     equ $B800
DISK    equ $0A00
RAM_SKIP equ 0
LINES   equ 11
PER_ROW equ 10
KEYROW  equ 14

        org $C000
        db "BASIC'S CHIP",0
        org $D000
float:  db "FLOAT ROM",0
        org $E000
dos:    db "DISK ROM",0

        org $F000
start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #$8A                ; the 8255: port A and half of C go out
        sta PPI+3
        lda #0
        sta PPI
        sta PPI+2
        sta COPYTO+1
        lda #2
        ldx #4
        jsr region
        sta IRQS
        pla
        ora IRQS
        pha
        lda #$80                ; the picture's RAM, and then the modes with it
        ldx #$B0
        jsr extent
        pha
        tax
        lda #$80
        jsr region
        pha
        jsr modes
        jsr clear
        lda #hi(COPY)
        sta COPYTO+1
        lda #0
        sta COPYTO

        jsr say
        db 0,0,"VITRINE TEST ROM - ATOM",0
        jsr say
        db 16,3," 8000 TO ",0
        pla
        sta RESULT
        pla
        jsr hex
        jsr then
        db " ",0
        lda RESULT
        jsr verdict
        jsr say
        db 0,2,"RAM 0000 TO 04 ",0
        pla
        jsr verdict
        jsr say
        db 0,3,"2800 TO ",0
        lda #$28
        ldx #$80
        jsr memory
        jsr say
        db 0,4,"2000 TO ",0
        lda #$20
        ldx #$28
        jsr memory
        jsr say
        db 0,5,"D000 ",0
        ldx #lo(float)
        ldy #hi(float)
        lda float
        jsr mark
        jsr say
        db 16,5," E000 ",0
        ldx #lo(dos)
        ldy #hi(dos)
        lda dos
        jsr mark

        jsr say
        db 0,6,"VIA ",0
        lda #$5A
        sta VIA+6
        lda VIA+6
        eor #$5A
        jsr verdict
        lda #$40                ; timer 1 over and over, with an interrupt
        sta VIA+11
        lda #$C0
        sta VIA+14
        jsr zero
        lda #lo(50000-2)
        sta VIA+4
        lda #hi(50000-2)
        sta VIA+5
        cli
.timer: inc COUNT
        bne .low
        inc COUNT+1
        beq .timed
.low:   lda IRQS
        beq .timer
.timed: sei
        jsr then
        db " LOOPS ",0
        jsr count
        jsr then
        db " IRQ ",0
        lda IRQS
        jsr hex

        jsr say
        db 0,7,"FIELD: LOOPS ",0
        jsr zero
        jsr field
.field: inc COUNT               ; the signal is low during the field's end
        bne .high
        inc COUNT+1
.high:  bit PPI+2
        bpl .field
.fall:  inc COUNT
        bne .deep
        inc COUNT+1
.deep:  bit PPI+2
        bmi .fall
        jsr count

        jsr say
        db 0,8,"8271 ",0
        lda dos
        cmp #'D'
        bne .no_disk
        jsr disk
        jmp .tones
.no_disk: jsr then
        db "NONE",0

.tones: jsr say
        db 6,9,"SOUND: THREE TONES",0
        lda #200
        jsr tone
        lda #100
        jsr tone
        lda #50
        jsr tone

        ldx #0
.bytes: txa
        sta SCREEN+10*32,x
        inx
        bpl .bytes
        jsr say
        db 25,9," DONE",0
        jmp keys

between: rts
scan:   cpx #10
        beq .rept
        stx PPI
        lda PPI+1
        rts
.rept:  lda PPI+2
        and #$40
        rts

; the RAM from page A to X at most: where it ends, and whether it is good
memory: pha
        jsr extent
        sta RESULT
        jsr hex
        jsr then
        db " ",0
        pla
        cmp RESULT
        beq nothing
        ldx RESULT
        jsr region
        jmp verdict
nothing: jsr then
        db "NONE",0
        rts
; the text of a ROM, if A, its first byte, isn't that of nothing
mark:   cmp #$FF
        beq nothing
        jmp print

zero:   lda #0
        sta COUNT
        sta COUNT+1
        sta IRQS
        rts
count:  lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

; waits for the end of a field, and of its signal
field:  bit PPI+2
        bpl field
.end:   bit PPI+2
        bmi .end
        rts

; 100 waves, with half a wave of about A x 5 cycles
tone:   sta RESULT
        ldy #200
        lda #0
.half:  eor #4
        sta PPI+2
        ldx RESULT
.wait:  dex
        bne .wait
        dey
        bne .half
        rts

; every graphics mode for two fields, with either set of colours
modes:  ldy #0
        sty PTR
        lda #hi(SCREEN)
        sta PTR+1
        ldx #24
.fill:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .fill
        inc PTR+1
        dex
        bne .fill
        lda #$10
.mode:  sta PPI
        ldx #0
        stx PPI+2
        jsr field
        jsr field
        ldx #8
        stx PPI+2
        jsr field
        jsr field
        clc
        adc #$20
        bcc .mode
        lda #0
        sta PPI
        sta PPI+2
        rts

clear:  lda #' '
        ldx #0
.next:  sta SCREEN,x
        sta SCREEN+$100,x
        inx
        bne .next
        rts

glyph:  and #$3F                ; the 6847's own letters; capitals come first
        pha
        lda ROW
        asl a
        asl a
        asl a
        asl a
        asl a
        ora COLUMN
        tax
        lda ROW
        lsr a
        lsr a
        lsr a
        tay
        pla
        cpy #0
        bne .lower
        sta SCREEN,x
        rts
.lower: sta SCREEN+$100,x
        rts

nmi:    jmp diskend
irq:    pha
        lda VIA+4               ; which ends it
        inc IRQS
        pla
        rti

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
        include "../acornsys/disk.asm"

        org $FFFA
        dw nmi
        dw start
        dw irq
