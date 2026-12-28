; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own IPL ROM for the X68000, SUPER, XVI and X68030: these 8K, over and over in the last 128K. It finds and tests the
; memory and the picture's, shows 65536 colours with sprites and a background over them and then the text in its sixteen
; colours, times a loop by the field, plays the YM2151 and a sample that the DMA controller sends to the MSM6258, asks the
; clock, the disk controllers and the serial chip, sends a note through a MIDI card and times its timer, and shows the
; keyboard's codes and the joysticks. The words are in ASCII from $1000 on, 96 to a row.
        cpu 68000
GRAPHIC equ $C00000
TEXT    equ $E00000             ; four planes, 128 bytes to a line
CRTC    equ $E80000
COLOURS equ $E82000             ; the graphics', and at $200 on the text's and the sprites'
MODE    equ $E82400
ORDER   equ $E82500
SHOWN   equ $E82600
DMA     equ $E840C0             ; its fourth channel
AREA    equ $E86001
MFP     equ $E88001
CLOCK   equ $E8A001
SYSTEM  equ $E8E001
FM      equ $E90001
SAMPLE  equ $E92001
FDC     equ $E94001
SASI    equ $E96003
SCSI    equ $E96021
SCC     equ $E98001
PORTS   equ $E9A001
MIDI    equ $EAFA01
SPRITES equ $EB0000
SHAPES  equ $EB8000
SRAM    equ $ED3F00
LETTERS equ $F3A800
SCSIROM equ $FC0000
VARS    equ $800
CURSOR  equ VARS
FIELDS  equ VARS+4
TICKS   equ VARS+6
SAVED   equ VARS+8
RESUME  equ VARS+12
SIZE    equ VARS+16
LATEST  equ VARS+20
MIDIS   equ VARS+36
WORDS   equ $1000
COLUMNS equ 96
WAVE    equ $4000
STACK   equ $8000

        org $FF0000
        dwbe 0,STACK,start>>16,start&$FFFF
start:  move.w #$2700,sr
        lea STACK,sp
        move.b #0,AREA
        move.l #bus_error,8
        lea $100000,a0          ; the memory ends where there is a bus error
.more:  bsr probe
        tst.w d0
        bne .end
        adda.l #$100000,a0
        cmpa.l #$C00000,a0
        bne .more
.end:   movea.l a0,a3
        movea.l a0,a1
        lea 0,a0
        moveq #0,d7
        move.l #1028,d4
        lea .tested,a6
        bra ramtest
.tested: move.w d7,d5
        moveq #0,d7
        lea $E80028,a0
        move.w #$0315,(a0)      ; a word to each of 512 by 512 dots
        move.w #3,MODE
        lea GRAPHIC,a0
        lea GRAPHIC+$80000,a1
        move.l #132,d4
        lea .graphic,a6
        bra ramtest
.graphic: lea TEXT,a0
        lea TEXT+$80000,a1
        lea .text,a6
        bra ramtest
.text:  lea VARS,a0
.clear: clr.l (a0)+
        cmpa.l #WORDS,a0
        bne .clear
.blank: move.l #$20202020,(a0)+
        cmpa.l #WORDS+32*COLUMNS,a0
        bne .blank
        move.l a3,SIZE
        move.w d7,-(sp)
        move.w d5,-(sp)
        moveq #0,d7

; ---- the 68901: timer A counts the fields, C is at 200 Hz, B makes the keyboard's clock ----
        lea 8,a0
.vector: move.l #unexpected,(a0)+
        cmpa.l #$400,a0
        bne .vector
        move.l #bus_error,8
        move.l #field,$134
        move.l #tick,$114
        move.b #0,MFP+6
        move.b #0,MFP+8
        move.b #$40,MFP+$16
        move.b #1,MFP+$1E
        move.b #8,MFP+$18
        move.b #100,MFP+$22
        move.b #$70,MFP+$1C
        move.b #13,MFP+$20
        move.b #1,MFP+$1A
        move.b #$88,MFP+$28
        move.b #1,MFP+$2A
        move.b #1,MFP+$2C
        move.b #$20,MFP+6
        move.b #$20,MFP+$12
        move.b #$20,MFP+8
        move.b #$20,MFP+$14
        move.b #$08,SYSTEM+6    ; the keyboard may send
        move.b #$0F,SYSTEM
        move.w #$2000,sr

; ---- 512 by 512 dots in 65536 colours, 16 sprites, and a background of 16 by 16 dots ----
        lea wide_512,a0
        bsr screen
        lea COLOURS,a0          ; in this mode the colours' halves come from here
        moveq #0,d0
        move.w #127,d1
.pairs: move.b d0,(a0)+
        addq.b #1,d0
        move.b d0,(a0)+
        subq.b #1,d0
        move.b d0,(a0)+
        addq.b #1,d0
        move.b d0,(a0)+
        addq.b #1,d0
        dbra d1,.pairs
        lea colours,a0          ; the text's sixteen, and the sprites'
        lea COLOURS+$200,a1
        lea COLOURS+$220,a2
        moveq #15,d1
.colour: move.w (a0),(a1)+
        move.w (a0)+,(a2)+
        dbra d1,.colour
        lea GRAPHIC,a0
        moveq #0,d0
.dots:  move.w d0,(a0)+
        addq.w #1,d0
        cmpa.l #GRAPHIC+$80000,a0
        bne .dots
        lea SPRITES,a0          ; none of the 128 yet
        move.w #511,d0
.none:  clr.w (a0)+
        dbra d0,.none
        lea SHAPES+128,a0       ; two shapes after an empty one: a frame with sixteen colours, and bars
        lea shape,a1
        moveq #63,d0
.shape: move.w (a1)+,(a0)+
        dbra d0,.shape
        moveq #63,d0
.bars:  move.w #$1234,(a0)+
        dbra d0,.bars
        lea SHAPES+$4000,a0     ; the first background's places
        move.w #4095,d0
.place: clr.w (a0)+
        dbra d0,.place
        lea SHAPES+$4000,a0
        moveq #5,d0
.bar:   move.w #$0102,(a0)+
        dbra d0,.bar
        lea SPRITES,a0
        moveq #0,d1
.sprite: move.w d1,d0
        mulu #30,d0
        add.w #20,d0
        move.w d0,(a0)+
        move.w d0,(a0)+
        move.w #$0101,(a0)+
        move.w #3,(a0)+
        addq.w #1,d1
        cmp.w #16,d1
        bne .sprite
        move.w #0,SPRITES+$800
        move.w #0,SPRITES+$802
        move.w #$FF,SPRITES+$80A
        move.w #$15,SPRITES+$80C
        move.w #$28,SPRITES+$80E
        move.w #$15,SPRITES+$810
        move.w #$0201,SPRITES+$808
        move.w #$06E4,ORDER
        move.w #$004F,SHOWN
        moveq #60,d0
        bsr wait
        move.w #0,SPRITES+$808

; ---- 768 by 512 with the text alone ----
        move.w #0,SHOWN
        lea wide_768,a0
        bsr screen
        lea TEXT+448*128,a0     ; sixteen bars: each plane is on in half of them
        moveq #63,d2
.line:  moveq #0,d1
.column: move.w d1,d0
        lsr.w #2,d0
        lsl.w #4,d0
        movea.l a0,a1
        moveq #3,d3
.plane: lsr.w #1,d0
        btst #3,d0
        beq .off
        move.b #$FF,(a1)
.off:   adda.l #$20000,a1
        dbra d3,.plane
        addq.l #1,a0
        addq.w #1,d1
        cmp.w #96,d1
        bne .column
        lea 32(a0),a0
        dbra d2,.line
        move.w #$0020,SHOWN

        lea t_title,a0
        moveq #0,d0
        bsr line
        lea t_ram,a0
        moveq #2,d0
        bsr line
        move.l SIZE,d0
        bsr hex8
        bsr space
        move.w (sp)+,d7
        bsr verdict
        lea t_picture,a0
        bsr print
        move.w (sp)+,d7
        bsr verdict

        lea t_loops,a0
        moveq #3,d0
        bsr line
        bsr count
        move.b SYSTEM+10,d0
        cmp.b #$DC,d0
        bne .ticks
        lea t_caches,a0         ; the X68030's
        bsr print
        move.l #$0808,d0
        dwbe $4E7B,$0002        ; movec d0,cacr
        move.l #$0101,d0
        dwbe $4E7B,$0002
        bsr count
        moveq #0,d0
        dwbe $4E7B,$0002
.ticks: lea t_ticks,a0
        bsr print
        move.w TICKS,d3
        moveq #10,d0
        bsr wait
        move.w TICKS,d0
        sub.w d3,d0
        bsr hex2
        lea t_type,a0
        bsr print
        move.b SYSTEM+10,d0
        bsr hex2

; ---- the clock, the switches' memory, the disks' controllers and the serial chip ----
        lea t_clock,a0
        moveq #4,d0
        bsr line
        move.b #$08,CLOCK+$1A
        lea CLOCK+$1A,a0
        moveq #12,d1
.digit: subq.l #2,a0
        move.b (a0),d0
        bsr hex1
        dbra d1,.digit
        lea t_sram,a0
        bsr print
        move.w SRAM,d2
        move.w #$1234,SRAM      ; which has to be allowed first
        cmp.w SRAM,d2
        beq .shut
        addq.w #1,d7
.shut:  move.b #$31,SYSTEM+12
        move.w #$5AC3,SRAM
        cmp.w #$5AC3,SRAM
        beq .kept
        addq.w #1,d7
.kept:  move.w d2,SRAM
        move.b #0,SYSTEM+12
        bsr verdict
        lea t_disk,a0           ; the first drive's state
        moveq #5,d0
        bsr line
        move.b #4,d0
        bsr to_disk
        moveq #0,d0
        bsr to_disk
        move.w #$3FFF,d1
.answer: btst #6,FDC
        dbne d1,.answer
        move.b FDC+2,d0
        bsr hex2
        bsr space
        move.b FDC,d0
        bsr hex2
        lea t_serial,a0
        bsr print
        move.b SCC,d0
        bsr hex2
        lea t_hard,a0
        bsr print
        lea SCSI,a0             ; a SCSI chip keeps its own number
        bsr probe
        tst.w d0
        bne .sasi
        move.b #7,SCSI
        cmp.b #$80,SCSI
        bne .sasi
        lea t_scsi,a0
        bsr print
        lea SCSIROM,a0
        bsr print
        bra .sound
.sasi:  lea t_sasi,a0
        bsr print
        move.b SASI,d0
        bsr hex2

; ---- the YM2151's eight channels, one after the other, and its noise; and then a sample on each side ----
.sound: lea t_sound,a0
        moveq #6,d0
        bsr line
        moveq #0,d3
.channel: lea tone,a1
.next:  move.b (a1)+,d0
        beq .on
        add.b d3,d0
        move.b (a1)+,d1
        bsr to_fm
        bra .next
.on:    moveq #$28,d0
        add.b d3,d0
        move.b d3,d1
        mulu #5,d1
        add.b #$30,d1
        bsr to_fm
        moveq #8,d0
        moveq #$78,d1
        or.b d3,d1
        bsr to_fm
        moveq #6,d0
        bsr wait
        moveq #8,d0
        move.b d3,d1
        bsr to_fm
        addq.b #1,d3
        cmp.b #8,d3
        bne .channel
        moveq #$0F,d0           ; the eighth's last operator as noise
        move.b #$90,d1
        bsr to_fm
        moveq #8,d0
        moveq #$47,d1
        bsr to_fm
        moveq #6,d0
        bsr wait
        moveq #8,d0
        moveq #7,d1
        bsr to_fm
        lea WAVE,a0             ; a rough triangle, four bits a step
        move.w #511,d0
.wave:  move.l #$33333333,(a0)+
        move.l #$BBBBBBBB,(a0)+
        dbra d0,.wave
        move.b #$92,PORTS+6
        moveq #1,d3             ; the sides: bit 0 shuts the left, bit 1 the right
.side:  move.b d3,d0
        or.b #$08,d0            ; the fastest rate
        move.b d0,PORTS+4
        move.b #$FF,DMA         ; what it was has ended
        move.b #$80,DMA+4
        move.b #$32,DMA+5
        move.b #$04,DMA+6
        move.w #4096,DMA+10
        move.l #WAVE,DMA+12
        move.l #SAMPLE+2,DMA+20
        move.b #$05,DMA+$29
        move.b #$05,DMA+$31
        move.b #$80,DMA+7
        move.b #2,SAMPLE
        move.w FIELDS,d2
.playing: btst #7,DMA
        bne .played
        move.w FIELDS,d0
        sub.w d2,d0
        cmp.w #100,d0
        bcs .playing
        addq.w #1,d7
.played: move.b #1,SAMPLE
        addq.w #1,d3
        cmp.w #3,d3
        bne .side
        lea t_dma,a0
        bsr print
        bsr verdict

; ---- the MIDI card, if there is one: its timer's interrupts in ten fields, and the transmitter before and after a note ----
        lea MIDI,a0
        bsr probe
        tst.w d0
        bne .ready
        lea t_midi,a0
        moveq #7,d0
        bsr line
        move.l #midi_tick,$238
        lea midi_set,a1
        bsr to_midi
        moveq #1,d0
        bsr wait
        move.w MIDIS,d3
        moveq #10,d0
        bsr wait
        move.w MIDIS,d0
        sub.w d3,d0
        bsr hex2
        lea midi_note,a1
        bsr to_midi
        move.b MIDI+8,d3
        lea t_sends,a0
        bsr print
        move.b d3,d0
        bsr hex2
        bsr space
        moveq #2,d0
        bsr wait
        move.b MIDI+8,d0
        bsr hex2
.ready: lea t_ready,a0
        moveq #8,d0
        bsr line

; ---- for ever: the last sixteen codes, and the joysticks ----
keys:   lea t_keys,a0
        moveq #10,d0
        bsr line
        lea LATEST,a0
        moveq #15,d1
.show:  move.b (a0)+,d0
        bsr hex2
        bsr space
        dbra d1,.show
        lea t_sticks,a0
        moveq #11,d0
        bsr line
        move.b #0,PORTS+4       ; a six-button pad answers differently with its line high
        bsr sticks
        move.b #$30,PORTS+4
        bsr sticks
.wait:  btst #7,MFP+$2A
        beq keys
        lea LATEST,a0
        moveq #14,d1
.move:  move.b 1(a0),(a0)+
        dbra d1,.move
        move.b MFP+$2E,(a0)
        bra .wait
sticks: move.b PORTS,d0
        bsr hex2
        move.b PORTS+2,d0
        bsr hex2
        bra space

; ---- parts ----
to_disk: move.b FDC,d1
        and.b #$C0,d1
        cmp.b #$80,d1
        bne to_disk
        move.b d0,FDC+2
        rts
; pairs from A1, a register's place and its value, to one of 1
to_midi: moveq #0,d0
        move.b (a1)+,d0
        cmp.b #1,d0
        beq .done
        lea MIDI,a0
        adda.w d0,a0
        move.b (a1)+,(a0)
        bra to_midi
.done:  rts
to_fm:  tst.b FM+2
        bmi to_fm
        move.b d0,FM
        nop
        move.b d1,FM+2
        rts
count:  moveq #1,d0
        bsr wait
        move.w FIELDS,d1
        moveq #0,d0
.count: addq.l #1,d0
        cmp.w FIELDS,d1
        beq .count
        bra hex4
wait:   move.w FIELDS,d1        ; D0 fields
.same:  cmp.w FIELDS,d1
        beq .same
        subq.w #1,d0
        bne wait
        rts

; The CRTC's first nine registers and its mode, and the colours' mode, from A0
screen: lea CRTC,a1
        moveq #8,d0
.next:  move.w (a0)+,(a1)+
        dbra d0,.next
        move.w (a0)+,CRTC+40
        move.w (a0)+,MODE
        rts
wide_512: dwbe $5B,$09,$11,$51,567,5,40,552,27,$0315,3
wide_768: dwbe $89,$0E,$1C,$7C,567,5,40,552,27,$0016,0

; Is there something at A0? D0 is 0 if so.
probe:  move.l #.none,RESUME
        move.l sp,SAVED
        tst.b (a0)
        moveq #0,d0
        rts
.none:  moveq #1,d0
        rts
bus_error: movea.l SAVED,sp
        move.l RESUME,-(sp)
        rts
unexpected: bra unexpected
field:  addq.w #1,FIELDS
        rte
tick:   addq.w #1,TICKS
        rte
midi_tick: addq.w #1,MIDIS
        move.b #$80,MIDI+6
        rte

; the letter D0 at column D1 of row D2, from the ROM of characters, in all four planes
show:   lsl.w #4,d0
        lea LETTERS,a0
        adda.w d0,a0
        lea TEXT,a1
        mulu #128*16,d2
        adda.l d2,a1
        adda.w d1,a1
        moveq #15,d3
.row:   move.b (a0)+,d0
        movea.l a1,a2
        moveq #3,d1
.plane: move.b d0,(a2)
        adda.l #$20000,a2
        dbra d1,.plane
        lea 128(a1),a1
        dbra d3,.row
        rts

        include "../common/ram68000.asm"
        include "../common/text68000.asm"
; green, red, blue, five bits each, and one more for all three
colours: dwbe $0000,$003E,$07C0,$07FE,$F800,$F83E,$FFC0,$8420,$4210,$0020,$0400,$0420,$8000,$8020,$8400,$FFFE
shape:  dwbe $1111,$1111,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678
        dwbe $1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$1234,$5678,$2222,$2222
        dwbe $3333,$3333,$9ABC,$DEF3,$9ABC,$DEF3,$9ABC,$DEF3,$9ABC,$DEF3,$9ABC,$DEF3,$9ABC,$DEF3,$9ABC,$DEF3
        dwbe $9ABC,$DEF4,$9ABC,$DEF4,$9ABC,$DEF4,$9ABC,$DEF4,$9ABC,$DEF4,$9ABC,$DEF4,$9ABC,$DEF4,$4444,$4444
; the YM2151's registers for a channel: both sides, its four operators and all of them heard
tone:   db $20,$C7, $40,$01,$48,$02,$50,$01,$58,$04, $60,$20,$68,$28,$70,$24,$78,$28
        db $80,$1F,$88,$1F,$90,$1F,$98,$1F, $A0,$08,$A8,$08,$B0,$08,$B8,$08
        db $C0,0,$C8,0,$D0,0,$D8,0, $E0,$2F,$E8,$2F,$F0,$2F,$F8,$2F, 0
; reset; the vectors from $80 and the general timer's interrupt; the timer at a millisecond
midi_set: db 2,$80, 2,0, 8,$80, 12,$80, 2,6, 12,2, 2,8, 8,125, 10,$80, 1
; no more interrupts; 31,250 baud, the transmitter on, a note
midi_note: db 2,0, 12,0, 2,4, 8,8, 2,5, 10,1, 12,$90, 12,$3C, 12,$64, 1
t_title: db "VITRINE TESTS THE SHARP X68000",0
t_ram:  db "RAM TO ",0
t_picture: db "  PICTURE MEMORY ",0
t_loops: db "LOOPS A FIELD ",0
t_caches: db " WITH CACHES ",0
t_ticks: db "  TICKS IN TEN ",0
t_type: db "  TYPE ",0
t_clock: db "CLOCK ",0
t_sram: db "  SRAM ",0
t_disk: db "FLOPPY DRIVE ",0
t_serial: db "  8530 ",0
t_hard: db "  HARD DISK ",0
t_scsi: db "SCSI ",0
t_sasi: db "SASI ",0
t_sound: db "SOUND ",0
t_dma:  db "DMA ",0
t_midi: db "MIDI TIMER ",0
t_sends: db "  SENDS ",0
t_ready: db "READY",0
t_keys: db "KEYS ",0
t_sticks: db "STICKS ",0
