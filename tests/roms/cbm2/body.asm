; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; What the CBM-IIs' test ROMs share. A program runs in the 6509's bank 15, with the ROMs, the chips and 2K or 4K of RAM; the
; other banks are reached by LDA and STA through a pointer, in the bank whose number is in the byte 1. The rows of the screen:
;   0      the title
;   1      the RAM of bank 15
;   2      the banks 0 to 4 that have RAM, all but their first page, and that no two are the same
;   3      the two BASIC ROMs, R if they are this one again
;   4      the picture's chip and its memory
;   5      the loops between two ticks of the 6525, 50 or 60 a second, and those until the 6526's timer interrupts
;   6      the SID, and the 6551
;   8-14   every character
;   15     where the tests end
;   16-17  the keyboard's sixteen rows, the sticks and their buttons
SCREEN  equ $D000
SID     equ $DA00
CIA     equ $DC00
ACIA    equ $DD00
TPI1    equ $DE00
TPI2    equ $DF00
YBANK   equ $01
VARS    equ $E0
COUNT   equ $F0
IRQS    equ $F2
TICKS   equ $F3
TRIES   equ $F4
SPOT    equ $F6
KEEP    equ $F8
CHIP    equ $FA
BANK    equ $FC
IDLE    equ $A0
SEEN    equ $C0
RAM_SKIP equ 2
LINES   equ 18
PER_ROW equ 13
KEYROW  equ 16

        org $E000
start:  sei
        cld
        include "../common/ram6502.asm"
        pha
        lda #0
        sta COPYTO+1            ; the test reads the screen itself
        jsr video
        jsr say
        db 0,0,"VITRINE TEST ROM - ",0
        ldx #lo(title)
        ldy #hi(title)
        jsr print
        jsr say
        db 0,1,"RAM 0002 ",0
        lda #2
        ldx #8
        jsr region
        sta KEEP
        pla
        ora KEEP
        jsr verdict
        jsr then
        db " 0800 ",0
        lda #8
        ldx #16
        jsr memory

        jsr say
        db 0,2,"BANKS",0
        lda #0
        sta BANK
.bank:  sta YBANK
        lda #0                  ; is there any?
        sta PTR
        tay
        lda #2
        sta PTR+1
        lda #$5A
        sta (PTR),y
        iny
        lda #$A5
        sta (PTR),y
        dey
        lda (PTR),y
        cmp #$5A
        bne .none
        jsr whole
        pha
        lda #15
        sta YBANK
        jsr then
        db " ",0
        lda BANK
        jsr digit
        lda #' '
        jsr putc
        pla
        jsr verdict
.none:  inc BANK
        lda BANK
        cmp #5
        bne .bank
        ldx #0                  ; are they all different?
.write: stx YBANK
        txa
        jsr mark
        inx
        cpx #5
        bne .write
        ldx #0
        stx KEEP
.look:  stx YBANK
        lda (PTR),y
        cmp #$FF
        beq .same
        stx BANK
        cmp BANK
        beq .same
        inc KEEP
.same:  inx
        cpx #5
        bne .look
        lda #15
        sta YBANK
        jsr then
        db " ALL ",0
        lda KEEP
        jsr verdict

        jsr say
        db 0,3,"ROMS ",0
        lda #$80
        jsr rom
        lda #$A0
        jsr rom

        jsr say
        db 0,4,"VIDEO ",0
        jsr video_test

        lda #$F0                ; the interrupts: the ticks' and the 6526's. The two levels stay high.
        ora #1
        sta TPI1+6
        lda #5
        sta TPI1+5
        lda #$7F
        sta CIA+13
        lda CIA+13
        lda TPI1+7
        cli
        jsr say
        db 0,5,"TICK LOOPS ",0
        ldy #2
        jsr frames
        ldx #0
        stx COUNT+1
        lda TICKS
.loop:  inx
        bne .low
        inc COUNT+1
.low:   cmp TICKS
        beq .loop
        stx COUNT
        jsr counted
        jsr then
        db " TIMER ",0
        lda #lo(10000)
        sta CIA+4
        lda #hi(10000)
        sta CIA+5
        lda #$81
        sta CIA+13
        ldx #0
        stx COUNT+1
        stx IRQS
        lda #$19
        sta CIA+14
.timer: inx
        bne .low2
        inc COUNT+1
        beq .over
.low2:  lda IRQS
        beq .timer
.over:  stx COUNT
        jsr counted

        jsr say
        db 0,6,"SID ",0
        lda #lo(SID)
        sta CHIP
        lda #hi(SID)
        sta CHIP+1
        jsr sid_there
        jsr verdict
        jsr sid_tones
        jsr then
        db " 6551 ",0
        lda #$1E
        sta ACIA+3
        lda #$09
        sta ACIA+2
        lda ACIA+3
        eor #$1E
        sta KEEP
        lda ACIA+2
        eor #$09
        ora KEEP
        jsr verdict
        lda #0
        sta ACIA+2

        jsr characters
        jsr say
        db 0,15,"DONE",0
        lda #$FF
        sta TPI2+3
        sta TPI2+4
        jmp keys

; `region` for a bank: only LDA and STA go there. A is 0 if its pages from 1 on are good
whole:  sty KEEP
        lda #1
.fill:  sta PTR+1
.cell:  tya
        eor PTR+1
        sta (PTR),y
        iny
        bne .cell
        lda PTR+1
        clc
        adc #1
        bne .fill
        lda #1
.check: sta PTR+1
.look:  lda (PTR),y
        sta CHAR
        tya
        eor PTR+1
        cmp CHAR
        bne .bad
        eor #$FF
        sta (PTR),y
        sta CHAR
        lda (PTR),y
        cmp CHAR
        beq .good
.bad:   lda #1
        sta KEEP
.good:  iny
        bne .look
        lda PTR+1
        clc
        adc #1
        bne .check
        lda KEEP
        rts

; A at 2000 in the bank chosen, and PTR stays there
mark:   ldy #lo($2000)
        sty PTR
        ldy #hi($2000)
        sty PTR+1
        ldy #0
        sta (PTR),y
        rts

; R if the ROM at page A starts as this one does
rom:    sta PTR+1
        lda #0
        sta PTR
        ldy #31
.look:  lda (PTR),y
        cmp start,y
        bne .other
        dey
        bpl .look
        lda #'R'
        jmp putc
.other: lda #'.'
        jmp putc

counted: lda COUNT+1
        jsr hex
        lda COUNT
        jmp hex

frames: lda TICKS
.wait:  cmp TICKS
        beq .wait
        dey
        bne frames
        rts

irq:    pha
        lda TPI1+7              ; which also takes them away
        lsr a
        bcc .timer
        inc TICKS
.timer: and #2
        beq .end
        bit CIA+13
        inc IRQS
.end:   pla
nmi:    rti

between: rts
scan:   cpx #16
        bcs .sticks
        ldy #$FF
        sty TPI2
        sty TPI2+1
        cpx #8
        bcs .second
        lda key_masks,x
        sta TPI2
        lda TPI2+2
        rts
.second: lda key_masks-8,x
        sta TPI2+1
        lda TPI2+2
        rts
.sticks: beq .port
        lda CIA
        and #$C0
        rts
.port:  lda CIA+1
        rts
key_masks: db $FE,$FD,$FB,$F7,$EF,$DF,$BF,$7F

        include "../common/say6502.asm"
        include "../common/keys6502.asm"
        include "../common/sid6502.asm"
