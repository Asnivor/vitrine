; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own boot ROM for the Atari Jaguar: 8K, which stands in the console's 128K sixteen times. It says:
;   RAM         a long word in every 28 bytes of the 2M
;   GPU, DSP    how many of the instructions' results in checks.asm were wrong
;   BLITTER     a fill and a copy by phrases, and letters' bits made into colours
;   EEPROM      a word written and read back; a cartridge has it
;   CARTRIDGE   the words that one begins with
;   GPU CALLS   the GPU's interrupts to the 68000
;   OBJECT      the object processor's, in 8 fields
;   TIMER       Tom's timer's, in 64 fields
;   SAMPLES     the DSP's interrupts for the converter, in 8 fields
;   LOOPS       of the 68000 in a field, for how much of the bus the others leave it
;   PADS        both controllers' lines: of each row the six of the first and the six of the second
; Below are a picture, the blitter's copy of it stretched, and one that the blitter shaded, mirrored. A turns the colours
; from red, green and blue to the console's own. The DSP plays two ramps. With the CD unit the rest is another: cd.asm.
        cpu 68000
TOM     equ $F00000
BLIT    equ $F02200
JERRY   equ $F10000
WORDS   equ $1000
COLUMNS equ 40
SCREEN  equ $10000
LIST    equ $2800
DRAWN   equ $20000
COPIED  equ $22000
SHADED  equ $24000
SPARE   equ $26000
CURSOR  equ $800
FIELDS  equ $804
CALLS   equ $808
OBJECTS equ $80C
TIMES   equ $810
GPUBAD  equ $814
DSPBAD  equ $818
MODE    equ $81C
COUNTED equ $F1C800             ; the DSP's own count of its interrupts

        org $E00000
        dwbe $0020,$0000
        dwbe (start>>16),(start&$FFFF)
start:  move.w #$1861,TOM               ; the memory: the ROM goes to its own place
        jmp .there
.there: move.w #$35CC,TOM+2
        move.l #$00070007,$F0210C       ; both processors' long words: the upper half first
        move.l #$00070007,$F1A10C
        moveq #0,d7
        suba.l a0,a0
        lea $200000,a1
        moveq #28,d4
        lea .tested,a6
        jmp ramtest
.tested:
        lea $200000,sp
        suba.l a0,a0
        move.w #255,d0
.vector:
        move.l #fault,(a0)+
        dbra d0,.vector
        move.l #irq,$100                ; Tom's own number, 64
        move.w #$6C7,MODE

        lea t_title,a0
        moveq #0,d0
        bsr line
        lea t_ram,a0
        moveq #2,d0
        bsr line
        bsr verdict

; the picture: the television's times
        bsr start_video
        move.w #$1F0F,TOM+$E0           ; none waiting; the field, the GPU, the objects, the timer
        move.w #0,TOM+$E2
        move.w #999,TOM+$50
        move.w #265,TOM+$52
        move.w #$2000,sr

; the GPU
        lea gpu,a0
        lea $F03000,a1
        move.w #(gpu_end-gpu)/4,d0
.gpu:   move.l (a0)+,(a1)+
        dbra d0,.gpu
        move.l #-1,GPUBAD
        move.l #$F03000,$F02110
        move.l #1,$F02114
        lea dsp,a0
        lea $F1B000,a1
        move.w #(dsp_end-dsp)/4,d0
.dsp:   move.l (a0)+,(a1)+
        dbra d0,.dsp
        move.l #-1,DSPBAD
        move.l #$F1B000,$F1A110
        move.l #1,$F1A114
        moveq #2,d0
        bsr wait
        lea t_gpu,a0
        moveq #3,d0
        bsr line
        move.l GPUBAD,d0
        bsr hex8
        lea t_dsp,a0
        moveq #4,d0
        bsr line
        move.l DSPBAD,d0
        bsr hex8

        lea t_blitter,a0
        moveq #5,d0
        bsr line
        bsr test_blitter
        bsr verdict
        lea t_eeprom,a0
        moveq #6,d0
        bsr line
        bsr test_eeprom
        bsr verdict
        lea t_cartridge,a0
        moveq #7,d0
        bsr line
        lea t_none,a0
        cmp.l #$4A414755,$800000        ; the CD unit
        beq cd_test
        cmp.l #$56495452,$800000
        bne .none
        lea $800000,a0
.none:  bsr print

        lea t_calls,a0
        moveq #8,d0
        bsr line
        move.l CALLS,d0
        bsr hex2
        lea t_object,a0
        moveq #9,d0
        bsr line
        moveq #1,d0
        bsr wait
        move.l OBJECTS,d6
        move.l COUNTED,d5
        moveq #8,d0
        bsr wait
        move.l COUNTED,d1
        move.l OBJECTS,d0
        sub.l d6,d0
        bsr hex2
        lea t_samples,a0
        moveq #11,d0
        bsr line
        move.l d1,d0
        sub.l d5,d0
        bsr hex4
        lea t_timer,a0
        moveq #10,d0
        bsr line
        moveq #1,d0
        bsr wait
        move.l TIMES,d6
        moveq #64,d0
        bsr wait
        move.l TIMES,d0
        sub.l d6,d0
        bsr hex2
        lea t_loops,a0
        moveq #12,d0
        bsr line
        moveq #1,d0
        bsr wait
        moveq #0,d1
        move.l FIELDS,d0
.loop:  addq.l #1,d1
        cmp.l FIELDS,d0
        beq .loop
        move.l d1,d0
        bsr hex4

; the controllers, for ever
pads:   moveq #1,d0
        bsr wait
        lea t_pads,a0
        moveq #13,d0
        bsr line
        lea rows,a1
        moveq #3,d5
        move.w #$6C7,d4
.row:   move.w (a1)+,$F14000
        move.w $F14000,d0
        move.w $F14002,d1
        lsr.w #8,d0
        bsr hex2
        move.w d1,d0
        and.w #15,d0
        bsr hex1
        bsr space
        cmp.w #3,d5
        bne .others
        btst #1,d1                      ; A, in the first row
        bne .others
        move.w #$6C1,d4
.others:
        dbra d5,.row
        move.w d4,TOM+$28
        bra pads
rows:   dwbe $817E,$81BD,$81DB,$81E7

fault:  lea t_fault,a0
        moveq #14,d0
        bsr line
.stay:  bra .stay

; D0 fields
wait:   movem.l d0/d1,-(sp)
        add.l FIELDS,d0
.wait:  move.l FIELDS,d1
        cmp.l d0,d1
        bcs .wait
        movem.l (sp)+,d0/d1
        rts

irq:    movem.l d0/d1/a0/a1,-(sp)
        move.w TOM+$E0,d0
        btst #0,d0
        beq .no_field
        addq.l #1,FIELDS
        bsr put_list
.no_field:
        btst #1,d0
        beq .no_gpu
        addq.l #1,CALLS
.no_gpu:
        btst #2,d0
        beq .no_object
        addq.l #1,OBJECTS
.no_object:
        btst #3,d0
        beq .no_timer
        addq.l #1,TIMES
.no_timer:
        lsl.w #8,d0
        or.w #$0F,d0
        move.w d0,TOM+$E0
        move.w #0,TOM+$E2
        movem.l (sp)+,d0/d1/a0/a1
        rte

; The object processor counts in the objects themselves: they have to be new in each field.
put_list:
        lea list,a0
        lea LIST,a1
        moveq #(list_end-list)/4-1,d1
.copy:  move.l (a0)+,(a1)+
        dbra d1,.copy
        rts

; ---- the picture ----
start_video:
        bsr put_list
        lea ntsc,a0
        btst #4,$F14003
        bne .times
        lea pal,a0
.times: move.w (a0)+,d0
        beq .colours
        lea TOM,a1
        adda.w d0,a1
        move.w (a0)+,(a1)
        bra .times
.colours:
        move.w #0,TOM+$400
        move.w #$FFFF,TOM+$402
        move.w #LIST,TOM+$20            ; the lower half comes first
        move.w #0,TOM+$22
        lea DRAWN,a0
        moveq #0,d1
.row:   moveq #0,d0
.dot:   move.w d0,d2                    ; red goes right, blue down, green left
        lsr.w #1,d2
        lsl.w #8,d2
        lsl.w #3,d2
        move.w d1,d3
        lsr.w #1,d3
        lsl.w #6,d3
        or.w d3,d2
        moveq #63,d3
        sub.w d0,d3
        or.w d3,d2
        move.w d2,(a0)+
        addq.w #1,d0
        cmp.w #64,d0
        bne .dot
        addq.w #1,d1
        cmp.w #64,d1
        bne .row
        rts
; registers and their values: the periods, the blanks, where a line of the picture begins and ends, the lines; the colour
; behind, the interrupt's line, the mode
ntsc:   dwbe $2E,844,$30,1713,$32,125,$38,203,$3A,203,$3C,1665,$3E,523,$40,500,$42,24,$46,38,$48,$FFFF
        dwbe $58,$0106,$4E,500,$2A,0,$2C,0,$28,$6C7,0
pal:    dwbe $2E,850,$30,1711,$32,158,$38,203,$3A,203,$3C,1665,$3E,623,$40,600,$42,34,$46,46,$48,$FFFF
        dwbe $58,$0106,$4E,600,$2A,0,$2C,0,$28,$6C7,0

; the letter D0 at column D1 of row D2
show:   sub.w #32,d0
        lsl.w #3,d0
        lea letters,a1
        adda.w d0,a1
        mulu #COLUMNS*8,d2
        add.w d1,d2
        lea SCREEN,a0
        adda.l d2,a0
        moveq #7,d0
.byte:  move.b (a1)+,(a0)
        lea COLUMNS(a0),a0
        dbra d0,.byte
        rts

; ---- the blitter ----
test_blitter:
        lea BLIT,a5
; a fill: 16 rows of 64
        move.l #SPARE,(a5)
        move.l #$3020,4(a5)
        move.l #0,$0C(a5)
        move.l #$0001FFC0,$10(a5)
        move.l #$12345678,$68(a5)
        move.l #$9ABCDEF0,$6C(a5)
        move.l #$00100040,$3C(a5)
        move.l #$00010200,$38(a5)
        bsr .idle
        lea SPARE,a0
        move.w #255,d0
.fill:  cmp.l #$12345678,(a0)+
        beq .fill1
        moveq #1,d7
.fill1: cmp.l #$9ABCDEF0,(a0)+
        beq .fill2
        moveq #1,d7
.fill2: dbra d0,.fill
        tst.l (a0)
        beq .copy
        moveq #1,d7
; a copy of the picture
.copy:  move.l #COPIED,(a5)
        move.l #0,$0C(a5)
        move.l #DRAWN,$24(a5)
        move.l #$3020,$28(a5)
        move.l #0,$30(a5)
        move.l #$0001FFC0,$34(a5)
        move.l #$00400040,$3C(a5)
        move.l #$01800601,$38(a5)
        bsr .idle
        lea DRAWN,a0
        lea COPIED,a1
        move.w #2047,d0
.same:  move.l (a0)+,d1
        cmp.l (a1)+,d1
        beq .same1
        moveq #1,d7
.same1: dbra d0,.same
; a letter: bits into dots of 16
        lea letters+8*('R'-32),a0
        lea SPARE+$1000,a1
        move.l (a0)+,(a1)+
        move.l (a0)+,(a1)+
        move.l #SPARE+$1100,(a5)
        move.l #$00011820,4(a5)
        move.l #0,$0C(a5)
        move.l #$0001FFF8,$10(a5)
        move.l #SPARE+$1000,$24(a5)
        move.l #$00011800,$28(a5)
        move.l #0,$30(a5)
        move.l #$0001FFF8,$34(a5)
        move.l #$00080008,$3C(a5)
        move.l #$04010601,$38(a5)
        bsr .idle
        lea SPARE+$1000,a0
        lea SPARE+$1100,a1
        moveq #7,d2
.line:  move.b (a0)+,d0
        moveq #7,d1
.dot:   moveq #0,d3
        lsl.b #1,d0
        bcc .clear
        move.w #$DEF0,d3
.clear: cmp.w (a1)+,d3
        beq .dot1
        moveq #1,d7
.dot1:  dbra d1,.dot
        dbra d2,.line
; a row shaded from the four intensities, of which the first is the rightmost dot's
        move.l #SPARE+$1200,(a5)
        move.l #$3020,4(a5)
        move.l #0,$0C(a5)
        move.l #$88008800,$68(a5)
        move.l #$88008800,$6C(a5)
        move.l #$00130000,$7C(a5)
        move.l #$00120000,$80(a5)
        move.l #$00110000,$84(a5)
        move.l #$00100000,$88(a5)
        move.l #$00040000,$70(a5)
        move.l #$00010008,$3C(a5)
        move.l #$00011000,$38(a5)
        bsr .idle
        lea SPARE+$1200,a0
        move.w #$8810,d0
        moveq #7,d1
.bright: cmp.w (a0)+,d0
        beq .bright1
        moveq #1,d7
.bright1: addq.w #1,d0
        dbra d1,.bright
; 64 rows of colours, each brighter to the right: by phrases, so that a step is of four dots
        moveq #0,d4
        move.l #SHADED,(a5)
        move.l #$3020,4(a5)
        move.l #$00100000,$70(a5)
        move.l #0,$40(a5)
        move.l #0,$44(a5)
.shade: move.l d4,d0
        swap d0
        move.l d0,$0C(a5)
        move.w d4,d0                    ; the colour, for both halves
        lsl.w #8,d0
        lsl.w #2,d0
        move.w d0,d1
        swap d0
        move.w d1,d0
        add.l #$00000004,d0
        move.l d0,$68(a5)
        add.l #$00080008,d0
        move.l d0,$6C(a5)
        move.l #$00010040,$3C(a5)
        move.l #$00011000,$38(a5)
        bsr .idle
        addq.l #1,d4
        cmp.w #64,d4
        bne .shade
        rts
.idle:  move.l $38(a5),d0
        btst #0,d0
        beq .idle
        rts

; ---- the cartridge's memory ----
test_eeprom:
        move.w #$130,d1                 ; writing on
        moveq #9,d2
        bsr .command
        move.w #$145,d1                 ; word 5
        moveq #9,d2
        bsr .command
        move.w #$C35A,d1
        moveq #16,d2
        bsr .bits
        move.w #$185,d1
        moveq #9,d2
        bsr .command
        moveq #15,d2
        moveq #0,d3
.read:  tst.w $F14800
        move.w $F14000,d0
        and.w #1,d0
        add.w d3,d3
        or.w d0,d3
        dbra d2,.read
        tst.w $F15000
        cmp.w #$C35A,d3
        beq .good
        moveq #1,d7
.good:  rts
.command:
        tst.w $F15000
.bits:  move.w d2,d0                    ; D1's lowest D2 bits, the highest of them first
        subq.w #1,d0
.bit:   move.w d1,d3
        lsr.w d0,d3
        move.w d3,$F14800
        dbra d0,.bit
        rts

t_title:     db "VITRINE JAGUAR TEST",0
t_ram:       db "RAM       ",0
t_gpu:       db "GPU       ",0
t_dsp:       db "DSP       ",0
t_blitter:   db "BLITTER   ",0
t_eeprom:    db "EEPROM    ",0
t_cartridge: db "CARTRIDGE ",0
t_none:      db "NONE",0
t_calls:     db "GPU CALLS ",0
t_object:    db "OBJECT    ",0
t_timer:     db "TIMER     ",0
t_samples:   db "SAMPLES   ",0
t_loops:     db "LOOPS     ",0
t_pads:      db "PADS      ",0
t_fault:     db "EXCEPTION",0
        align 2
        include "../common/ram68000.asm"
        include "../common/text68000.asm"

; ---- the objects, each a phrase or more of 64 bits ----
        align 8
list:
; below the picture: stop
        dwbe $0000,$0005,$0F00,$8FA3
; above it: stop
        dwbe $0000,$0005,$0F00,$41E3
; the words, one bit a dot
        dwbe $0100,$0005,$0432,$01E0
        dwbe $0000,$8000,$5014,$8006
; what the 68000 drew
        dwbe $0200,$0005,$0810,$0A50
        dwbe $0000,$0001,$0040,$C010
        dwbe $0000,$0000,$0000,$0000
        dwbe $0000,$0000,$0000,$0000
; the blitter's copy of it, larger
        dwbe $0220,$0005,$0C10,$0A51
        dwbe $0000,$0001,$0040,$C060
        dwbe $0000,$0000,$0020,$2830
        dwbe $0000,$0000,$0000,$0000
; what the blitter shaded, mirrored
        dwbe $0240,$0005,$0E10,$0A50
        dwbe $0000,$2001,$0040,$C111
; in one line, go to the end with an interrupt
        dwbe $0000,$0005,$1000,$0323
; the end
        dwbe $0000,$0000,$0000,$0004
; the end with an interrupt
        dwbe $0000,$0000,$0000,$000C
list_end:

        align 4
        cpu jrisc
gpu:
        include "checks.asm"
        movei #GPUBAD,r0
        store r30,(r0)
        movei #$F02114,r0               ; stop, and tell the 68000
        moveq #2,r1
        store r1,(r0)
        nop
        nop
.stay:  jr .stay
        nop
        align 4
gpu_end:

DSPRAM  equ $F1B000
dsp:    movei #DSPRAM+dsp_start-dsp,r0
        jump (r0)
        nop
dsp_jump_end:
        ds dsp+16-dsp_jump_end
dsp_strobe:                             ; the second interrupt's place: the converter wants a pair
        movei #DSPRAM+dsp_isr-dsp,r27
        jump (r27)
        nop
dsp_isr:
        movei #$F1A100,r28
        load (r28),r29
        add r21,r20                     ; two ramps, the right one an octave higher
        move r20,r19
        shlq #16,r19
        sharq #18,r19
        store r19,(r22)
        move r20,r19
        shlq #17,r19
        sharq #18,r19
        store r19,(r23)
        addq #1,r24
        store r24,(r25)
        load (r31),r26
        bclr #3,r29
        bset #10,r29
        addqt #2,r26
        addqt #4,r31
        jump (r26)
        store r29,(r28)
dsp_start:
        include "checks.asm"
        movei #DSPBAD,r0
        store r30,(r0)
        movei #$F1C000,r31
        moveq #0,r20
        movei #1388,r21                 ; 440 Hz
        movei #$F1A14C,r22
        movei #$F1A148,r23
        moveq #0,r24
        movei #COUNTED,r25
        movei #$F1A100,r0
        movei #$0420,r1
        store r1,(r0)
        movei #$F1A150,r0
        moveq #19,r1
        store r1,(r0)
        movei #$F1A154,r0
        moveq #$15,r1
        store r1,(r0)
.stay:  jr .stay
        nop
        align 4
dsp_end:
        cpu 68000
        include "cd.asm"
        align 2
letters:
        font 8
