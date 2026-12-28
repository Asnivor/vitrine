; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; Programs of our own in place of the Game.com's two ROMs: the processor's sums, a timer against the display's lines,
; the clock's seconds, rectangles moved to the picture and back, a cartridge by its window, two waves and noise, every
; key and the pen.
; python tools/testrom/asm.py tests/roms/gamecom/gamecom.asm tests/roms/gamecom/gamecom.bin --size 0x2000

        cpu sm8500

BUFFER equ $20                          ; under the registers, for the eight rows of a letter
TICKS equ $80                           ; words that the interrupts count
FRAMES equ $82
SECONDS equ $84
SEEN equ $86                            ; keys: the first eight, two more, the two without a column, the pen
LOG equ $0200                           ; the text again
PICTURE equ $A000
CARTRIDGE equ $4000

; ---- the chip's own ROM ----
        org $1000
        dwbe nothing, tick, nothing, nothing, nothing, nothing, nothing, frame
        dwbe nothing, nothing, nothing, second, nothing, nothing, nothing, nothing

start:
        di
        mov $19, #$40                   ; a stack of sixteen bits
        movw $1C, #$03F0
        mov $1A, #$A3                   ; 5.5 MHz
        stop
        mov $25, #0                     ; the console's ROM at 2000h
        mov $26, #$20                   ; a cartridge at 4000h
        mov $23, #$AA
        mov $17, #$7F                   ; the first slot
        mov $30, #$B0
        mov $31, #$07
        mov $32, #$27
        movw rr12, #LOG
        movw rr8, #title
        movw rr10, #PICTURE+40*8+2
        call print

; ---- the processor ----
        clr $88                         ; faults
        mov r0, #$7F
        add r0, #1
        br ov, .past1
        call fault
.past1:
        br mi, .past2
        call fault
.past2:
        mov r0, #$38
        add r0, #$45
        da r0
        cmp r0, #$83
        br z, .past3
        call fault
.past3:
        mov r0, #$12
        sub r0, #$34
        br c, .past4
        call fault
.past4:
        da r0
        cmp r0, #$78
        br z, .past5
        call fault
.past5:
        mov r5, #200
        mult rr4, #100
        cmpw rr4, #20000
        br z, .past6
        call fault
.past6:
        movw rr4, #1000
        div rr4, #7
        cmpw rr4, #142
        br z, .past7
        call fault
.past7:
        movw rr4, #$8001
        pushw rr4
        popw rr6
        cmpw rr6, #$8001
        br z, .past8
        call fault
.past8:
        mov r1, #$90
        mov @r1, #$10
        bset $90, #0
        bbc $90, #0, .bits
        bclr $90, #4
        cmp $90, #1
        br z, .bits_right
.bits:  call fault
.bits_right:
        movw rr8, #processor_ok
        movw rr10, #PICTURE+40*8+6
        cmp $88, #0
        br z, .past9
        call failed
.past9:
        call print

; ---- a timer, 1024 clocks by 10, against 16 pictures of 132480 ----
        movw TICKS, #0
        movw FRAMES, #0
        movw SECONDS, #0
        mov $51, #10
        mov $50, #$81
        mov $54, #$80
        mov $10, #$41
        mov $11, #$10
        clr $12                         ; what was asked for before
        clr $13
        ei
.first: cmp FRAMES+1, #0
        br z, .first
        movw TICKS, #0
.sixteen:
        cmp FRAMES+1, #17
        br nz, .sixteen
        mov r0, TICKS+1
        clr $88
        cmp r0, #206
        br nc, .past10
        call fault
.past10:
        cmp r0, #209
        br c, .past11
        call fault
.past11:
        movw rr8, #timer_ok
        movw rr10, #PICTURE+40*8+10
        cmp $88, #0
        br z, .past12
        call failed
.past12:
        call print

; ---- a second is 83.5 pictures ----
.second:
        cmp SECONDS+1, #0
        br z, .second
        movw SECONDS, #0
        movw FRAMES, #0
.another:
        cmp SECONDS+1, #0
        br z, .another
        mov r0, FRAMES+1
        clr $88
        cmp r0, #83
        br nc, .past13
        call fault
.past13:
        cmp r0, #85
        br c, .past14
        call fault
.past14:
        movw rr8, #clock_ok
        movw rr10, #PICTURE+40*8+14
        cmp $88, #0
        br z, .past15
        call failed
.past15:
        call print

; ---- rectangles: to the picture, and from there to the RAM with the battery ----
        di
        clr $88
        clr $3C
        clr $3D
        mov $3B, #$E4
        clr $35
        mov $36, #48                    ; the shape's first line
        mov $37, #15
        mov $38, #15
        mov $39, #100
        mov $3A, #150
        mov r0, #$83
        call transfer
        mov $35, #100
        mov $36, #150
        clr $39
        clr $3A
        mov r0, #$87
        call transfer
        movw rr4, #shape
        movw rr6, #$E000
        mov r2, #16
.line:  mov r3, #4
.four:  mov r0, (rr4)+
        mov r1, (rr6)+
        cmp r0, r1
        br z, .past16
        call fault
.past16:
        dbnz r3, .four
        addw rr4, #60
        addw rr6, #60
        dbnz r2, .line
        mov $35, #15                    ; turned round, in other colours, and only where there is something
        mov $36, #48
        mov $39, #130
        mov $3A, #150
        mov $3B, #$1B
        mov r0, #$8A
        call transfer
        movw rr8, #rectangles_ok
        movw rr10, #PICTURE+40*8+18
        cmp $88, #0
        br z, .past17
        call failed
.past17:
        call print

; ---- a cartridge ----
        movw rr8, #no_cartridge
        movw rr10, #PICTURE+40*8+22
        mov r0, @CARTRIDGE
        cmp r0, #$56
        br nz, .none
        mov r0, @CARTRIDGE+1
        cmp r0, #$49
        br nz, .none
        movw rr8, #cartridge_ok
.none:  call print

; ---- sound ----
        mov $60, #$10
        mov $61, #$32
        mov $62, #$54
        mov $63, #$76
        mov $64, #$76
        mov $65, #$54
        mov $66, #$32
        mov $67, #$10
        mov $68, #$F0
        mov $69, #$DE
        mov $6A, #$BC
        mov $6B, #$9A
        mov $6C, #$9A
        mov $6D, #$BC
        mov $6E, #$DE
        mov $6F, #$F0
        mov $70, #$77
        mov $71, #$77
        mov $72, #$77
        mov $73, #$77
        mov $74, #$77
        mov $75, #$77
        mov $76, #$77
        mov $77, #$77
        mov $78, #$99
        mov $79, #$99
        mov $7A, #$99
        mov $7B, #$99
        mov $7C, #$99
        mov $7D, #$99
        mov $7E, #$99
        mov $7F, #$99
        mov $46, #3                     ; 786 clocks for a step: 440 Hz
        mov $47, #$12
        mov $48, #2                     ; 660 Hz
        mov $49, #$0C
        mov $4C, #4
        mov $4D, #0
        mov $42, #16
        mov $44, #8
        mov $4A, #3
        mov $40, #$87

; ---- the keys ----
        mov $20, #$55                   ; ten lines in, fourteen columns out
        mov $21, #$A9
        mov $22, #$AA
        movw SEEN, #0
        movw SEEN+2, #0
        clr $8A                         ; what has been said
        mov $10, #$41
        mov $11, #$10
        ei
.look:  mov $15, #$FF
        mov $16, #$FF
        mov r0, $14
        com r0
        and r0, #3
        or SEEN+2, r0
        mov $16, #$7F                   ; the last column
        mov r0, $14
        com r0
        or SEEN, r0
        mov r0, $15
        com r0
        and r0, #3
        or SEEN+1, r0
        mov $16, #$FE                   ; the seventh of the panel
        mov r0, $14
        com r0
        and r0, #$20
        or SEEN+3, r0
        mov r0, FRAMES+1
.frame: cmp r0, FRAMES+1
        br z, .frame
        bbs $8A, #0, .power
        cmpw SEEN, #$FF03
        br nz, .power
        bset $8A, #0
        movw rr8, #keys_ok
        movw rr10, #PICTURE+40*8+26
        call print
.power: bbs $8A, #1, .pen
        cmp SEEN+2, #3
        br nz, .pen
        bset $8A, #1
        movw rr8, #power_ok
        movw rr10, #PICTURE+40*8+30
        call print
.pen:   bbs $8A, #2, .look
        cmp SEEN+3, #$20
        br nz, .look
        bset $8A, #2
        movw rr8, #pen_ok
        movw rr10, #PICTURE+40*8+34
        call print
        jmp .look

; r0 starts a transfer, which has the processor halted.
transfer:
        di
        mov $10, #$80
        clr $11
        mov $34, r0
        halt
        bclr $12, #7
        ret

fault:  inc $88
        ret
failed: movw rr8, #fail
        ret

; The text at rr8 to the picture at rr10, whose lines stand upright, and to the log at rr12.
print:  mov r0, (rr8)+
        mov (rr12)+, r0
        cmp r0, #0
        br nz, .letter
        ret
.letter:
        sub r0, #32
        clr r4
        mov r5, r0
        addw rr4, rr4
        addw rr4, rr4
        addw rr4, rr4
        addw rr4, #font
        mov r6, #8
        mov r7, #BUFFER
.copy:  mov r0, (rr4)+
        mov (r7)+, r0
        dbnz r6, .copy
        mov r6, #8
.column:
        mov r7, #BUFFER
        mov r1, #8
.row:   addw rr2, rr2
        addw rr2, rr2
        sll @r7
        br nc, .clear
        or r3, #3
.clear: inc r7
        dbnz r1, .row
        movw @rr10, rr2
        addw rr10, #40
        dbnz r6, .column
        jmp print

tick:   incw TICKS
        iret
frame:  incw FRAMES
        iret
second: incw SECONDS
nothing:
        iret

title:  db "GAME.COM TEST", 0
processor_ok: db "PROCESSOR OK", 0
timer_ok: db "TIMER OK", 0
clock_ok: db "CLOCK OK", 0
rectangles_ok: db "RECTANGLES OK", 0
cartridge_ok: db "CARTRIDGE OK", 0
no_cartridge: db "NO CARTRIDGE", 0
keys_ok: db "KEYS OK", 0
power_ok: db "POWER OK", 0
pen_ok: db "PEN OK", 0
fail:   db "FAIL", 0

; ---- the console's ROM, again and again ----
        org $2000
        include "../common/font.asm"
        org $2C00                       ; from line 48 on, 256 dots a line
shape:
        db $55,$55,$55,$55
        ds 60
        db $6A,$AA,$AA,$AA
        ds 60
        db $6F,$FF,$FF,$FE
        ds 60
        db $6C,$00,$00,$0E
        ds 60
        db $6C,$15,$00,$0E
        ds 60
        db $6C,$6A,$40,$0E
        ds 60
        db $6D,$BF,$90,$0E
        ds 60
        db $6D,$B0,$E4,$0E
        ds 60
        db $6D,$B0,$39,$0E
        ds 60
        db $6D,$B0,$0E,$4E
        ds 60
        db $6C,$6C,$03,$9E
        ds 60
        db $6C,$1B,$00,$EE
        ds 60
        db $6C,$06,$C0,$3E
        ds 60
        db $6C,$00,$00,$0E
        ds 60
        db $6F,$FF,$FF,$FE
        ds 60
        db $6A,$AA,$AA,$A9
        ds 60
