; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test cartridge for the Mega Drive, 64K with 8K of RAM. It tests the console's RAM, the picture's three
; memories and the cartridge's RAM; does each kind of copy that the video chip can; counts loops in a frame, interrupts
; of the blank and of the lines; tells the console's version and whether TAS writes; has the Z80 count, take interrupts
; and read the cartridge; and shows the lines of both controllers for each step of the TH line. With C held at the start
; it goes on to a picture instead: two planes scrolled by lines and by columns, a window, sprites of all sizes with
; shadows and light, colours changed by the line interrupt, and both sounds.
        cpu 68000
DATA    equ $C00000
CTRL    equ $C00004
COUNTS  equ $C00008
TONES   equ $C00011
VERSION equ $A10001
PADS    equ $A10003
PADS2   equ $A10005
PADDIR  equ $A10009
PADDIR2 equ $A1000B
Z80     equ $A00000
BUSREQ  equ $A11100
ZRESET  equ $A11200
KEPT    equ $200001
RAM     equ $FF0000
VARS    equ $FF8000
TICKS   equ VARS                ; the blank's interrupts
HLINES  equ VARS+2              ; the lines'
PLACE   equ VARS+4              ; in the plane, where text goes
PAGE    equ VARS+6              ; the second one is on
BACK    equ VARS+8
STACK   equ $FFFF00
PLANE   equ $C000
PLANE2  equ $E000

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,none,0,none,0,none,0,none,0,lines,0,none,0,blank,0,none
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        org $100
        db "SEGA MEGA DRIVE "
        db "(C)VITR 2026.DEC"
        db "VITRINE TEST CARTRIDGE                          "
        db "VITRINE TEST CARTRIDGE                          "
        db "GM 00000000-00"
        dwbe 0
        db "J6              "
        dwbe 0,0,0,$FFFF,$FF,0,$FF,$FFFF
        db "RA",$F8,$20
        dwbe $20,1,$20,$3FFF
        db "            "
        db "                                        "
        db "JUE             "

start:  move.w #$2700,sr
        move.b VERSION,d0
        and.b #$0F,d0
        beq .open
        move.l #$53454741,$A14000       ; the maker's name, for the later consoles
.open:  move.w CTRL,d0
; the RAM, without a stack: every word with its own address
        moveq #0,d7
        lea RAM,a0
.fill:  move.w a0,(a0)+
        cmpa.l #$1000000,a0
        bne .fill
        lea RAM,a0
.check: move.w (a0),d0
        cmp.w a0,d0
        beq .same
        moveq #1,d7
.same:  addq.l #2,a0
        cmpa.l #$1000000,a0
        bne .check
        lea STACK,sp
        lea VARS,a0
        moveq #15,d0
.clear: clr.w (a0)+
        dbra d0,.clear
        move.b #$9F,TONES
        move.b #$BF,TONES
        move.b #$DF,TONES
        move.b #$FF,TONES
        move.b #$40,PADDIR
        move.b #$40,PADDIR2
        move.b #$40,PADS
        move.b #$40,PADS2
        lea text_mode,a0
        bsr registers
        bsr clear_vram
        lea colours,a0
        move.l #$C0000000,CTRL
        moveq #63,d0
.pal:   move.w (a0)+,DATA
        dbra d0,.pal
        move.l #$40000010,CTRL
        moveq #39,d0
.vs:    move.w #0,DATA
        dbra d0,.vs
        bsr load_font
        move.w #$2000,sr
        moveq #3,d1             ; the pads settle
.wait:  bsr frame
        dbra d1,.wait
        btst #5,PADS
        beq picture

; ---- the first page ----
        lea t_title,a0
        bsr print
        lea t_ram,a0
        bsr verdict
; the picture's memory: every word its own address, above what is in use
        move.l #$60000000,CTRL
        move.w #$2000,d0
.vfill: move.w d0,DATA
        addq.w #2,d0
        cmp.w #$A000,d0
        bne .vfill
        moveq #0,d7
        move.l #$20000000,CTRL
        move.w #$2000,d0
.vread: move.w DATA,d1
        cmp.w d0,d1
        beq .vsame
        moveq #1,d7
.vsame: addq.w #2,d0
        cmp.w #$A000,d0
        bne .vread
        lea t_vram,a0
        bsr verdict
        moveq #0,d7
        move.l #$C0600000,CTRL          ; colours 48 on
        moveq #0,d0
.cfill: move.w d0,DATA
        add.w #$222,d0
        cmp.w #$1110,d0
        bne .cfill
        move.l #$00600020,CTRL
        moveq #0,d0
.cread: move.w DATA,d1
        and.w #$EEE,d1
        cmp.w d0,d1
        beq .csame
        moveq #1,d7
.csame: add.w #$222,d0
        cmp.w #$1110,d0
        bne .cread
        lea t_cram,a0
        bsr verdict
        moveq #0,d7
        move.l #$40020010,CTRL
        move.w #$123,DATA
        move.l #$00020010,CTRL
        move.w DATA,d1
        and.w #$7FF,d1
        cmp.w #$123,d1
        beq .ssame
        moveq #1,d7
.ssame: move.l #$40020010,CTRL
        move.w #0,DATA
        lea t_vsram,a0
        bsr verdict
; the cartridge's RAM, on odd bytes
        moveq #0,d7
        lea KEPT,a0
        move.w #$1FFF,d0
.kfill: move.b d0,(a0)
        addq.l #2,a0
        dbra d0,.kfill
        lea KEPT,a0
        move.w #$1FFF,d0
.kread: move.b (a0),d1
        cmp.b d0,d1
        beq .ksame
        moveq #1,d7
.ksame: addq.l #2,a0
        dbra d0,.kread
        lea t_kept,a0
        bsr verdict

; ---- the copies: from the cartridge, a fill, and within the picture's memory ----
        lea copy_rom,a0
        bsr registers
        move.l #$60000080,CTRL
        move.w #$8F01,CTRL
        lea copy_fill,a0
        bsr registers
        move.l #$61000080,CTRL
        move.w #$5AA5,DATA
        bsr copied
        lea copy_vram,a0
        bsr registers
        move.l #$620000C0,CTRL
        bsr copied
        move.w #$8F02,CTRL
        moveq #0,d7
        move.l #$20000000,CTRL
        lea font+64,a0
        moveq #63,d0
.same1: move.w DATA,d1
        cmp.w (a0)+,d1
        beq .right1
        moveq #1,d7
.right1: dbra d0,.same1
        move.l #$21100000,CTRL
        move.w DATA,d1
        cmp.w #$5A5A,d1
        beq .right2
        moveq #1,d7
.right2: move.l #$22100000,CTRL
        lea font+80,a0
        moveq #7,d0
.same3: move.w DATA,d1
        cmp.w (a0)+,d1
        beq .right3
        moveq #1,d7
.right3: dbra d0,.same3
        lea t_copies,a0
        bsr verdict

; ---- time ----
        lea t_loops,a0
        bsr print
        bsr frame
        moveq #0,d2
        move.w TICKS,d1
.loop:  addq.w #1,d2
        cmp.w TICKS,d1
        beq .loop
        move.w d2,d0
        bsr hex4
        lea t_lines,a0
        bsr print
        clr.w HLINES
        move.w #$8A07,CTRL
        move.w #$8014,CTRL
        bsr frame
        clr.w HLINES
        bsr frame
        move.w HLINES,d0
        move.w #$8004,CTRL
        bsr hex4
        lea t_counts,a0         ; after the blank's interrupt
        bsr print
        bsr frame
        move.w COUNTS,d0
        bsr hex4
        lea t_version,a0
        bsr print
        move.b VERSION,d0
        bsr hex2
        lea t_tas,a0
        bsr print
        clr.w BACK
        lea BACK,a0
        dwbe $4AD0              ; tas (a0)
        move.b BACK,d0
        bsr hex2

; ---- the Z80 ----
        move.w #$0100,BUSREQ
        move.w #$0100,ZRESET
.got:   btst #0,BUSREQ
        bne .got
        lea Z80,a1
        lea sound_code,a0
        move.w #sound_end-sound_code-1,d0
.zload: move.b (a0)+,(a1)+
        dbra d0,.zload
        move.w #0,ZRESET
        moveq #20,d0
.held:  dbra d0,.held
        move.w #0,BUSREQ
        move.w #$0100,ZRESET
        moveq #9,d1
.zwait: bsr frame
        dbra d1,.zwait
        move.w #$0100,BUSREQ
.got2:  btst #0,BUSREQ
        bne .got2
        lea t_z80,a0
        bsr print
        move.b Z80+$1000,d0     ; its interrupts in ten frames
        bsr hex2
        moveq #32,d0
        bsr letter
        move.b Z80+$1002,d0     ; and its loops
        bsr hex2
        move.b Z80+$1001,d0
        bsr hex2
        moveq #32,d0
        bsr letter
        moveq #3,d3
        lea Z80+$1003,a2        ; and what it read in the cartridge
.zname: move.b (a2)+,d0
        bsr letter
        dbra d3,.zname

; ---- the controllers, for ever ----
        lea t_pads,a0
        bsr print
.pads:  bsr frame
        move.w #$904,PLACE
        lea PADS,a2
        bsr steps
        move.w #$984,PLACE
        lea PADS2,a2
        bsr steps
        bra .pads

; the lines of a port with TH high and low, four times
steps:  moveq #3,d4
.each:  move.b #$40,(a2)
        nop
        nop
        nop
        move.b (a2),d0
        bsr hex2
        move.b #0,(a2)
        nop
        nop
        nop
        move.b (a2),d0
        bsr hex2
        moveq #32,d0
        bsr letter
        dbra d4,.each
        move.b #$40,(a2)
        rts

; ---- the second page ----
picture:
        lea picture_mode,a0
        bsr registers
; fifteen tiles of one colour, and one with a slope
        move.l #$40200000,CTRL
        moveq #0,d2
        moveq #14,d1
.tile:  add.w #$1111,d2
        moveq #15,d0
.row:   move.w d2,DATA
        dbra d0,.row
        dbra d1,.tile
        lea slope,a0
        moveq #15,d0
.slope: move.w (a0)+,DATA
        dbra d0,.slope
; the far plane: squares of the second palette, every fourth in front
        move.l #$60000003,CTRL
        moveq #0,d2
        move.w #2047,d0
.far:   move.w d2,d1
        lsr.w #6,d1
        add.w d2,d1
        move.w d1,d3
        and.w #7,d1
        or.w #$2000,d1
        and.w #3,d3
        bne .low
        or.w #$8000,d1
.low:   move.w d1,DATA
        addq.w #1,d2
        dbra d0,.far
; the near one: slopes turned each way, with gaps
        move.l #$40000003,CTRL
        moveq #0,d2
        move.w #2047,d0
.near:  move.w d2,d1
        and.w #3,d1
        beq .empty
        move.w d2,d1
        and.w #3,d1
        lsl.w #8,d1
        lsl.w #3,d1
        or.w #$4010,d1
.empty: move.w d1,DATA
        addq.w #1,d2
        dbra d0,.near
; the window
        move.l #$70000002,CTRL
        move.w #2047,d0
.window: move.w #$0009,DATA
        dbra d0,.window
; each line's scroll, and each two columns'
        move.l #$6C000002,CTRL
        moveq #0,d2
        move.w #255,d0
.hs:    move.w d2,DATA
        move.w d2,d1
        lsr.w #1,d1
        neg.w d1
        move.w d1,DATA
        addq.w #1,d2
        dbra d0,.hs
        move.l #$40000010,CTRL
        moveq #0,d2
        moveq #19,d0
.vs:    move.w d2,DATA
        move.w #4,DATA
        addq.w #3,d2
        dbra d0,.vs
; 32 sprites: sixteen sizes twice, the second time with the colours that make shadow and light
        move.l #$68000002,CTRL
        moveq #0,d2
        moveq #31,d0
.sprite: move.w d2,d1
        and.w #$1C,d1
        lsl.w #3,d1
        add.w #$90,d1
        move.w d1,DATA          ; down
        move.w d2,d1
        and.w #15,d1
        lsl.w #8,d1
        add.w d2,d1
        addq.w #1,d1
        cmp.w #31,d2
        bne .link
        and.w #$FF00,d1
.link:  move.w d1,DATA          ; the size, and the next
        move.w d2,d1
        lsr.w #4,d1
        beq .plain
        move.w d2,d1
        and.w #1,d1
        add.w #$600E,d1
        bra .named
.plain: move.w #$0010,d1
.named: move.w d1,DATA
        move.w d2,d1
        and.w #3,d1
        mulu #72,d1
        add.w #$90,d1
        move.w d1,DATA          ; across
        addq.w #1,d2
        dbra d0,.sprite
; both sounds: a tone, and a chord's lowest note with four operators side by side
        move.b #$8E,TONES
        move.b #$0F,TONES
        move.b #$94,TONES
        move.w #$0100,BUSREQ
        move.w #$0100,ZRESET
.got:   btst #0,BUSREQ
        bne .got
        lea voice,a0
.fm:    move.b (a0)+,d0
        beq .sounds
.busy:  btst #7,Z80+$4000
        bne .busy
        move.b d0,Z80+$4000
        nop
        nop
        move.b (a0)+,Z80+$4001
        bra .fm
.sounds: move.w #1,PAGE
        move.w #$8AFF,CTRL
        move.w #$8014,CTRL
.on:    bsr frame
        bra .on

; ---- interrupts ----
blank:  addq.w #1,TICKS
        move.l d0,-(sp)
        move.w CTRL,d0
        move.l (sp)+,d0
        tst.w PAGE
        beq .done
        clr.w BACK
        move.l #$C0000000,CTRL
        move.w #0,DATA
        move.w #$8A0F,CTRL
.done:  rte
; the backdrop gets lighter every sixteen lines
lines:  addq.w #1,HLINES
        tst.w PAGE
        beq .done
        add.w #$020,BACK
        move.l #$C0000000,CTRL
        move.w BACK,DATA
.done:  rte
none:   rte
fault:  move.w #$2700,sr
        move.w #$8700,CTRL
        move.l #$C0000000,CTRL
        move.w #$00E,DATA
.stop:  bra .stop

frame:  move.w TICKS,d0
.wait:  cmp.w TICKS,d0
        beq .wait
        rts

copied: move.w CTRL,d0
        btst #1,d0
        bne copied
        rts

; ---- text ----
registers:
        move.w (a0)+,d0
        beq .done
        move.w d0,CTRL
        bra registers
.done:  rts

clear_vram:
        move.l #$40000000,CTRL
        move.w #$3FFF,d0
.clear: move.l #0,DATA
        dbra d0,.clear
        rts

; every dot of a letter in colour 1
load_font:
        lea font,a0
        move.l #$44000000,CTRL
        move.w #95*8+7,d1
.row:   move.b (a0)+,d2
        moveq #0,d3
        moveq #7,d0
.dot:   lsl.l #4,d3
        lsl.b #1,d2
        bcc .off
        addq.l #1,d3
.off:   dbra d0,.dot
        move.l d3,DATA
        dbra d1,.row
        rts

; the letter in d0, at PLACE
letter: movem.l d0-d1,-(sp)
        and.l #$7F,d0
        moveq #0,d1
        move.w PLACE,d1
        add.w #PLANE,d1
        and.w #$3FFF,d1
        swap d1
        or.l #$40000003,d1
        move.l d1,CTRL
        move.w d0,DATA
        addq.w #2,PLACE
        movem.l (sp)+,d0-d1
        rts

; a text: 10 goes to the next line, nought ends it
print:  move.b (a0)+,d0
        beq .done
        cmp.b #10,d0
        bne .letter
        move.w PLACE,d0
        and.w #$FF80,d0
        add.w #$84,d0
        move.w d0,PLACE
        bra print
.letter: bsr letter
        bra print
.done:  rts
verdict:
        bsr print
        lea t_good,a0
        tst.w d7
        beq print
        lea t_bad,a0
        bra print

hex4:   move.w d0,-(sp)
        lsr.w #8,d0
        bsr hex2
        move.w (sp)+,d0
hex2:   move.w d0,-(sp)
        lsr.b #4,d0
        bsr digit
        move.w (sp)+,d0
digit:  and.w #15,d0
        cmp.w #10,d0
        blt .low
        addq.w #7,d0
.low:   add.w #48,d0
        bra letter

t_title: db 10,"VITRINE MEGA DRIVE TEST",0
t_ram:  db 10,10,"RAM 64K        ",0
t_vram: db 10,"PICTURE'S RAM  ",0
t_cram: db 10,"COLOURS        ",0
t_vsram: db 10,"SCROLL         ",0
t_kept: db 10,"CARTRIDGE RAM  ",0
t_copies: db 10,"COPIES         ",0
t_loops: db 10,"LOOPS A FRAME  ",0
t_lines: db 10,"LINE INTERRUPTS",32,0
t_counts: db 10,"COUNTERS       ",0
t_version: db 10,"VERSION        ",0
t_tas:  db 10,"TAS            ",0
t_z80:  db 10,"Z80            ",0
t_pads: db 10,10,"CONTROLLERS",0
t_good: db "GOOD",0
t_bad:  db "BAD",0
        align 2

text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
picture_mode:
        dwbe $8004,$8174,$8230,$832C,$8407,$8554,$8700,$8AFF,$8B07,$8C89,$8D2B,$8F02,$9001,$9190,$9202,0
; 64 words from the font to 2000h
copy_rom:
        dwbe $8F02,$9340,$9400
        dwbe $9500|((font+64)/2&$FF),$9600|((font+64)/512&$FF),$9700,0
; 63 bytes at 2100h
copy_fill:
        dwbe $933F,$9400,$9780,0
; 64 bytes from 2000h to 2200h
copy_vram:
        dwbe $9340,$9400,$9500,$9620,$97C0,0

colours:
        dwbe $000,$EEE,$00E,$0E0,$E00,$0EE,$EE0,$E0E,$888,$444,$26A,$A62,$6A2,$2A6,$A26,$62A
        dwbe $000,$200,$400,$600,$800,$A00,$C00,$E00,$020,$040,$060,$080,$0A0,$0C0,$0E0,$0EE
        dwbe $000,$002,$004,$006,$008,$00A,$00C,$00E,$022,$044,$066,$088,$0AA,$0CC,$0EE,$EEE
        dwbe $000,$222,$444,$666,$888,$AAA,$CCC,$EEE,$202,$404,$606,$808,$A0A,$C0C,$E0E,$EEE
slope:
        dwbe $1000,$0000,$1200,$0000,$1230,$0000,$1234,$0000
        dwbe $1234,$5000,$1234,$5600,$1234,$5670,$1234,$5678

; the YM2612's registers and their values
voice:  db $22,0,$27,0,$28,0,$2B,0
        db $30,$01,$34,$02,$38,$01,$3C,$04      ; the operators' multiples
        db $40,$20,$44,$28,$48,$24,$4C,$30      ; their levels
        db $50,$1F,$54,$1F,$58,$1F,$5C,$1F
        db $60,0,$64,0,$68,0,$6C,0
        db $70,0,$74,0,$78,0,$7C,0
        db $80,$0F,$84,$0F,$88,$0F,$8C,$0F
        db $90,0,$94,0,$98,0,$9C,0
        db $B0,$07,$B4,$C0,$A4,$22,$A0,$69,$28,$F0
        db 0
        align 2

; ---- the Z80's program: it counts its loops and its interrupts, and reads the header by its window ----
        cpu z80
sound_code:
        di
        ld sp,$1F00
        im 1
        ld hl,$1000
        ld b,8
        xor a
sound_clear:
        ld (hl),a
        inc hl
        djnz sound_clear
        ld b,9
sound_bank:
        ld ($6000),a
        djnz sound_bank
        ld hl,$8100
        ld de,$1003
        ld bc,4
        ldir
        ei
        jr sound_go
sound_pad:
        ds sound_code+$38-sound_pad
        push af
        ld a,($1000)
        inc a
        ld ($1000),a
        pop af
        ei
        ret
sound_go:
        ld hl,($1001)
        inc hl
        ld ($1001),hl
        jr sound_go
sound_end:
        align 2

        cpu 68000
font:   font 8
