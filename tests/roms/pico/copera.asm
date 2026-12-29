; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Vitrine's own test book for Yamaha's Copera, 8K. It asks the FM chip's and the sample chip's timers, sends bytes by
; MIDI, records what the microphone hears, turns the echo on, plays a tone on each chip and shows the MIDI keyboard's
; last three bytes, for ever.
        cpu 68000
DATA    equ $C00000
CTRL    equ $C00004
TONES   equ $C00011
IO      equ $800000
MMA     equ $BFF800
FM      equ $BFF820
ECHO    equ $BFF840
VARS    equ $FF8000
TICKS   equ VARS
PLACE   equ VARS+4
ASKED   equ VARS+6              ; the sample chip's interrupts
REFILLS equ VARS+8              ; those that brought its queue more
NOTE    equ VARS+10             ; what the keyboard sent, the last at the end
LOG     equ $FF9000
STACK   equ $FFFF00
PLANE   equ $C000

        org 0
        dwbe STACK>>16,STACK&$FFFF
        dwbe 0,start
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,none,0,none,0,sample,0,fault,0,none,0,none,0,blank,0,none
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        dwbe 0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault,0,fault
        org $100
        db "SEGA PICO       "
        db "(C)VITR 2026.DEC"
        db "VITRINE TEST COPERA                             "
        db "VITRINE TEST COPERA                             "
        db "GM 00000000-01"
        dwbe 0
        db "                "
        dwbe 0,0,0,$1FFF,$FF,0,$FF,$FFFF
        ds 64,32
        db "J               "

start:  move.w #$2700,sr
        lea STACK,sp
        lea $FF8000,a0
        move.w #$FF,d0
.zero:  clr.w (a0)+
        dbra d0,.zero
        move.b #$9F,TONES
        move.b #$BF,TONES
        move.b #$DF,TONES
        move.b #$FF,TONES
        lea text_mode,a0
        bsr registers
        bsr clear_vram
        move.l #$C0000000,CTRL
        move.w #$000,DATA
        move.w #$EEE,DATA
        move.l #$40000010,CTRL
        move.l #0,DATA
        bsr load_font
        move.w #$2000,sr
        lea t_title,a0
        bsr print

; ---- the FM chip: its first timer, 80 microseconds long ----
        moveq #1,d7
        move.w #$0460,d0        ; both timers held
        bsr fm
        move.w #$0480,d0        ; and what they have reported taken back
        bsr fm
        move.b FM,d1
        and.b #$E0,d1
        bne .fm
        move.w #$02FF,d0
        bsr fm
        move.w #$0421,d0
        bsr fm
        move.w #300,d0
.ring:  dbra d0,.ring
        move.b FM,d1
        and.b #$E0,d1
        cmp.b #$C0,d1
        bne .fm
        moveq #0,d7
.fm:    move.w #$0460,d0
        bsr fm
        move.w #$0480,d0
        bsr fm
        lea t_fm,a0
        bsr verdict

; ---- the sample chip ----
        move.w #$0D3F,d0        ; the MIDI port rests
        bsr mma
        move.w #$0204,d0        ; timer 0: 0204h ticks of 1.89 microseconds, a little under a thousandth of a second
        bsr mma
        move.w #$0302,d0
        bsr mma
        move.w #$0861,d0        ; it runs, and may interrupt
        bsr mma
        move.w TICKS,d1
.next:  cmp.w TICKS,d1
        beq .next
        clr.w ASKED
        add.w #7,d1             ; six pictures
.wait:  cmp.w TICKS,d1
        bne .wait
        move.w ASKED,d6
        move.w #$0870,d0
        bsr mma
        lea t_timer,a0
        bsr print
        move.w d6,d0
        bsr hex4

        move.w #$0D35,d0        ; three bytes go out by MIDI
        bsr mma
        move.w #$0EFE,d0
        bsr mma
        bsr mma
        bsr mma
        moveq #1,d7
        move.b MMA+1,d1
        btst #3,d1
        bne .midi
        move.w #2000,d0
.gone:  dbra d0,.gone
        move.b MMA+1,d1
        btst #3,d1
        beq .midi
        moveq #0,d7
.midi:  lea t_midi,a0
        bsr verdict

        move.w #$0C06,d0        ; the second channel records: twelve bits, a report at 96 bytes that doesn't interrupt
        bsr second
        move.w #$0980,d0
        bsr second
        move.w #$0905,d0        ; eight bits at 44.1 kHz
        bsr second
        move.w #0,d2
.hears: addq.w #1,d2
        move.b MMA+1,d1
        btst #1,d1
        beq .hears
        move.w #$0900,d0
        bsr second
        move.b #$0B,MMA+5
        moveq #0,d7
        moveq #95,d1
.quiet: move.b MMA+7,d0
        beq .same
        moveq #1,d7
.same:  dbra d1,.quiet
        lea t_hears,a0
        bsr verdict

; ---- sounds: the FM chip through its echo, and samples ----
        lea echo_table,a1
        moveq #0,d2
.echo:  move.b (a1)+,d1
        bsr echo
        addq.w #1,d2
        cmp.w #31,d2
        bne .echo
        lea fm_tone,a1
.tone:  move.w (a1)+,d0
        beq .samples
        bsr fm
        bra .tone
.samples:
        move.w #$0C14,d0        ; ADPCM, a report at 32 bytes
        bsr mma
        move.w #$0980,d0
        bsr mma
        move.w #$0A80,d0
        bsr mma
        move.b #$0B,MMA+5
        moveq #63,d1
.fill:  move.b #$78,MMA+3
        dbra d1,.fill
        move.w #$096B,d0        ; 11 kHz, to both sides
        bsr mma
        move.w #$0D34,d0        ; and the MIDI keyboard may interrupt
        bsr mma

.look:  move.w TICKS,d0
.blank: cmp.w TICKS,d0
        beq .blank
        move.w #$684,PLACE
        lea t_note,a0
        bsr print
        move.b NOTE,d0
        bsr hex2
        move.w NOTE+2,d0
        bsr hex4
        lea t_more,a0
        bsr print
        moveq #1,d7
        cmp.w #8,REFILLS
        blt .few
        moveq #0,d7
.few:   lea t_none,a0
        bsr verdict
        move.w #$2700,sr
        move.l #$00000003,CTRL
        lea LOG,a0
        move.w #64*28-1,d0
.log:   move.w DATA,d1
        move.b d1,(a0)+
        dbra d0,.log
        move.w #$2000,sr
        bra .look

; register d0 upper half, value lower half
fm:     move.l d0,-(sp)
        ror.w #8,d0
        move.b d0,FM+4
        nop
        nop
        nop
        nop
        nop
        ror.w #8,d0
        move.b d0,FM+8
        move.l (sp)+,d0
        rts
mma:    move.l d0,-(sp)
        ror.w #8,d0
        move.b d0,MMA+5
        ror.w #8,d0
        move.b d0,MMA+3
        move.l (sp)+,d0
        rts
second: move.l d0,-(sp)
        ror.w #8,d0
        move.b d0,MMA+5
        ror.w #8,d0
        move.b d0,MMA+7
        move.l (sp)+,d0
        rts
; d1 into the first echo's register d2
echo:   movem.l d0-d4,-(sp)
        moveq #0,d4             ; the number: the third line low
        move.b d2,d0
        bsr .byte
        moveq #4,d4             ; the value: high
        move.b d1,d0
        bsr .byte
        move.b #0,ECHO          ; low again: it counts
        movem.l (sp)+,d0-d4
        rts
.byte:  move.b d4,ECHO
        moveq #7,d3
.bit:   move.b d4,-(sp)
        lsl.b #1,d0
        bcc .low
        addq.b #2,d4
.low:   move.b d4,ECHO
        addq.b #1,d4
        move.b d4,ECHO
        move.b (sp)+,d4
        dbra d3,.bit
        rts

sample: movem.l d0-d1/a0,-(sp)
        addq.w #1,ASKED
        move.b MMA+1,d1
        btst #0,d1
        beq .full
        addq.w #1,REFILLS
        move.b #$0B,MMA+5
        moveq #31,d0
.more:  move.b #$78,MMA+3
        dbra d0,.more
.full:  btst #2,d1
        beq .done
        move.b #$0E,MMA+5
        move.b NOTE+2,NOTE
        move.b NOTE+3,NOTE+2
        move.b MMA+3,NOTE+3
.done:  movem.l (sp)+,d0-d1/a0
        rte
blank:  addq.w #1,TICKS
        move.l d0,-(sp)
        move.w CTRL,d0
        move.l (sp)+,d0
        rte
none:   rte
fault:  move.w #$2700,sr
        move.w #$8700,CTRL
        move.l #$C0000000,CTRL
        move.w #$00E,DATA
.stop:  bra .stop

        include "../megadrive/text.asm"

; the direct sound a little lower, and one echo of a tenth of a second that comes back
echo_table:
        db $1C,0,0,0,0,0,0,0, 0,$1C,0,0,0,0,0,0, $1F,$1A,$1F,$1F, $10,$08, $1F,$1F,$10,0,0,0,0,0,0,0
fm_tone:
        dwbe $20A1,$2321,$4010,$4300,$60F0,$63F0,$8077,$8377,$C030,$A041,$B032,0

t_title: db 10,"VITRINE COPERA TEST",0
t_fm:   db 10,10,"FM TIMER       ",0
t_timer: db 10,"TIMER 0        ",0
t_midi: db 10,"MIDI OUT       ",0
t_hears: db 10,"RECORDING      ",0
t_note: db "MIDI IN        ",0
t_more: db 10,"SAMPLES        ",0
t_none: db 0
t_good: db "GOOD",0
t_bad:  db "BAD ",0
        align 2
text_mode:
        dwbe $8004,$8174,$8230,$8300,$8407,$8554,$8700,$8AFF,$8B00,$8C81,$8D2B,$8F02,$9001,$9100,$9200,0
font:   font 8
