; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; Our own ROM for the EXL 100's main processor, 2K at $F800. It tests the memory and the TMS3556's, shows that chip's modes,
; plays a few tones, and has the other processor (io.asm) speak and tell it the keys. The words are in ASCII from $C000 on.
;
; Between the two: port B's bit 0 turns over when there is a byte for the other at MAILBOX; its answers interrupt.

        cpu tms7000
VDP_READ equ $0124
VDP_READY equ $0128             ; a read: what comes next is a register's number
VDP_REG equ $012D
VDP_WRITE equ $012E
MAILBOX equ $0130
UNIT    equ $8000
UNIT_TEST equ $C800
WORDS   equ $C000               ; the text, 40 by 25
VDP_NAMES equ $0000             ; and in the video memory, with its letters
VDP_LETTERS equ $1000
VDP_BARS equ $4000
; Registers. A pair is known by its second.
CURSOR  equ 3
TEXT    equ 5
SOURCE  equ 7
COUNT   equ 9
FAULT   equ 10
TICKS   equ 11
ANSWER  equ 12
ANSWERS equ 13
HERE    equ 14
LINES   equ 15
PORT    equ 16
LEFT    equ 17
STACK   equ 64

        org $F800
start:  dint
        mov %127,b              ; its own registers, but for A and B
.next:  mov %$A5,a
.twice: sta @$0000(b)
        cmpa @$0000(b)
        jne .wrong
        inv a
        jpz .twice
        sub %1,b
        cmp %1,b
        jne .next
        clr r(FAULT)
        jmp .tested
.wrong: mov %1,r(FAULT)
.tested: mov %STACK,b
        ldsp
        movp %$2A,p0
        clr a
        mov a,r(PORT)
        movp a,p6

        movd %WORDS,r(CURSOR)   ; the memory
        movd %$0800,r(COUNT)
        mov %$A5,b
.fill:  mov b,a
        sta *r(CURSOR)
        call @step
        jne .fill
        movd %WORDS,r(CURSOR)
        movd %$0800,r(COUNT)
        mov %$A5,b
.check: lda *r(CURSOR)
        cmp b,a
        jeq .good
        mov %1,r(FAULT)
.good:  mov %' ',a
        sta *r(CURSOR)
        call @step
        jne .check

        mov r(FAULT),a          ; and the picture's: 64K
        push a
        clr r(FAULT)
        clr a
        clr b
        call @vdp_at
        clr r(COUNT)
        clr r(COUNT-1)
        mov %$A5,b
.vfill: mov b,a
        sta @VDP_WRITE
        call @step
        jne .vfill
        clr a
        clr b
        call @vdp_at
        mov %$A5,b
.vcheck: lda @VDP_READ
        cmp b,a
        jeq .vgood
        mov %1,r(FAULT)
.vgood: call @step
        jne .vcheck

        mov %hi(VDP_LETTERS),a
        clr b
        call @vdp_at
        movd %1279,r(COUNT)
        clr a
.clear: sta @VDP_WRITE
        decd r(COUNT)
        jc .clear
        movd %VDP_LETTERS+32,r(TEXT)    ; our letters: a line of all, and then the next, the lowest line first
        movd %font+7,r(SOURCE)
        mov %8,r(LINES)
.row:   mov r(TEXT-1),a
        mov r(TEXT),b
        call @vdp_at
        push r(SOURCE-1)
        push r(SOURCE)
        mov %64,b
.letter: lda *r(SOURCE)
        sta @VDP_WRITE
        add %8,r(SOURCE)
        adc %0,r(SOURCE-1)
        djnz b,.letter
        pop r(SOURCE)
        pop r(SOURCE-1)
        decd r(SOURCE)
        add %128,r(TEXT)
        adc %0,r(TEXT-1)
        djnz r(LINES),.row
        clr a                   ; spaces
        clr b
        call @vdp_at
        movd %999,r(COUNT)
.space: mov %$84,a
        sta @VDP_WRITE
        mov %' ',a
        sta @VDP_WRITE
        decd r(COUNT)
        jc .space

        movd %registers,r(SOURCE)
        call @set_registers
        movd %WORDS,r(CURSOR)
        movd %t_title,r(TEXT)
        call @print
        pop a
        call @verdict
        movd %t_video,r(TEXT)
        call @print
        mov r(FAULT),a
        call @verdict

        movp %95,p2             ; the timer: a hundred interrupts a second
        movp %$9F,p3
        movp %$2F,p0
        clr r(TICKS)
        clr r(ANSWERS)
        eint
        movd %t_loops,r(TEXT)
        call @print
        mov %1,a
        call @pause
        clr r(COUNT)
        clr r(COUNT-1)
        mov r(TICKS),b
.count: add %1,r(COUNT)
        adc %0,r(COUNT-1)
        cmp r(TICKS),b
        jeq .count
        mov r(COUNT-1),a
        call @hex
        mov r(COUNT),a
        call @hex

        call @bars
        movd %t_sound,r(TEXT)
        call @print
        mov %200,r(LEFT)        ; three tones
.tone:  mov %200,r(LINES)
.wave:  xor %8,r(PORT)
        mov r(PORT),a
        movp a,p6
        mov r(LEFT),a
.hold:  djnz a,.hold
        djnz r(LINES),.wave
        sub %60,r(LEFT)
        jc .tone

        movd %t_other,r(TEXT)   ; the other processor: a byte turned round, and then speech
        call @print
        mov %$A5,a
        call @ask
        xor %$5A,a
        call @verdict
        movd %t_speech,r(TEXT)
        call @print
        mov %$01,a
        call @ask
        call @hex

        lda @UNIT               ; and the Exeldisk, if it is there: its ROM (unit.asm) has the test
        cmp %$5A,a
        jne .no_disk
        call @UNIT_TEST
.no_disk:
        lda @UNIT               ; or a program in the Exelmemoire (cram.asm)
        cmp %$AA,a
        jne .no_program
        call @UNIT+1
.no_program:
        movd %t_keys,r(TEXT)
        call @print
        mov r(CURSOR-1),a
        mov a,r(SOURCE-1)
        mov r(CURSOR),a
        mov a,r(SOURCE)
        mov r(ANSWERS),b
keys:   cmp r(ANSWERS),b
        jeq keys
        mov r(ANSWERS),b
        mov r(ANSWER),a
        call @hex
        mov %' ',a
        call @put
        cmp %lo(WORDS+960),r(CURSOR)    ; a row's end
        jl keys
        mov r(SOURCE-1),a
        mov a,r(CURSOR-1)
        mov r(SOURCE),a
        mov a,r(CURSOR)
        jmp keys

; the next address and byte of a test; Z when there are no more
step:   add %1,r(CURSOR)
        adc %0,r(CURSOR-1)
        add %$1D,b
        adc %0,b
        decd r(COUNT)
        mov r(COUNT),a
        or r(COUNT-1),a
        rets

; A to the other processor, and its answer in A
ask:    dint
        clr r(ANSWERS)
        sta @MAILBOX
        xor %1,r(PORT)
        mov r(PORT),a
        movp a,p6
        eint
        clr r(TICKS)
.wait:  mov r(ANSWERS),a
        jne .come
        cmp %200,r(TICKS)
        jne .wait
        clr a
        rets
.come:  mov r(ANSWER),a
        rets

; A times a hundredth of a second
pause:  push b
.next:  mov r(TICKS),b
.wait:  cmp r(TICKS),b
        jeq .wait
        djnz a,.next
        pop b
        rets

; ---- the TMS3556 ----
; its memory from A, B on
vdp_at: push a
        lda @VDP_READY
        mov %$21,a
        sta @VDP_REG
        mov b,a
        sta @VDP_REG
        pop a
        sta @VDP_REG
        rets
; from SOURCE: a register, its number below 8, and its byte; or an address's, and the address less 1 or 2; $FF ends
set_registers:
        call @fetch
        jn .end
        mov a,b
        cmp %8,b
        jhs .address
        lda @VDP_READY
        mov b,a
        sta @VDP_REG
        call @fetch
        sta @VDP_REG
        jmp set_registers
.end:   rets
.address: push b
        call @fetch
        push a
        call @fetch
        mov a,b
        pop a
        call @vdp_at
        lda @VDP_READY
        pop a
        sta @VDP_REG
        sta @VDP_REG
        jmp set_registers
fetch:  lda *r(SOURCE)
        push a
        add %1,r(SOURCE)
        adc %0,r(SOURCE-1)
        pop a
        rets

; Pictures by the dot: 250 lines, each of 40 cells of blue, green and red, and at its end the margin's colour, which here
; changes with the lines; and then the mode that has both
bars:   mov %hi(VDP_BARS),a
        clr b
        call @vdp_at
        mov %250,r(LINES)
.line:  clr r(HERE)
.cell:  mov %3,r(LEFT)
        mov r(HERE),b
        swap b                  ; five cells to a colour
.plane: clr a
        btjz %$80,b,.dark
        inv a
.dark:  xor r(LINES),a
        sta @VDP_WRITE
        rl b
        djnz r(LEFT),.plane
        add %3,r(HERE)
        cmp %120,r(HERE)
        jne .cell
        clr a
        sta @VDP_WRITE
        mov r(LINES),a
        and %$F0,a
        sta @VDP_WRITE
        djnz r(LINES),.line
        movd %by_dots,r(SOURCE)
        call @set_registers
        mov %50,a
        call @pause
        call @set_registers
        mov %50,a
        call @pause
        movd %registers,r(SOURCE)
        br @set_registers

; ---- the text ----
; the character A at CURSOR, or 10 for a new line; keeps B
put:    push b
        cmp %10,a
        jeq .line
        sta *r(CURSOR)
        push a
        mov r(CURSOR-1),a
        and %7,a
        mov r(CURSOR),b
        clrc
        rlc b
        rlc a
        call @vdp_at
        pop a
        push a
        mov %$E0,b              ; white, and a space, which is a block and has the rest's paper, blue
        cmp %' ',a
        jne .letter
        mov %$84,b
.letter: mov b,a
        sta @VDP_WRITE
        pop a
        sta @VDP_WRITE
        add %1,r(CURSOR)
        adc %0,r(CURSOR-1)
.end:   pop b
        rets
.line:  movd %WORDS,r(HERE)
.next:  add %40,r(HERE)
        adc %0,r(HERE-1)
        cmp r(CURSOR-1),r(HERE-1)
        jl .next
        jne .found
        cmp r(CURSOR),r(HERE)
        jl .next
        jeq .next
.found: mov r(HERE-1),a
        mov a,r(CURSOR-1)
        mov r(HERE),a
        mov a,r(CURSOR)
        jmp .end

print:  lda *r(TEXT)
        jeq .end
        call @put
        add %1,r(TEXT)
        adc %0,r(TEXT-1)
        jmp print
.end:   rets

; A is 0: GOOD, else FAULT
verdict: movd %t_good,r(TEXT)
        cmp %0,a
        jeq print
        movd %t_fault,r(TEXT)
        jmp print

hex:    push a
        swap a
        call @.digit
        pop a
.digit: and %$0F,a
        cmp %10,a
        jl .put
        add %7,a
.put:   add %'0',a
        jmp put

timer:  inc r(TICKS)
        reti
other:  push a
        lda @MAILBOX
        mov a,r(ANSWER)
        inc r(ANSWERS)
        pop a
none:   reti

registers:                      ; the names, the letters four times, the wrap; text on blue
        db 10,hi(VDP_NAMES-1),lo(VDP_NAMES-1)
        db 11,hi(VDP_LETTERS-2),lo(VDP_LETTERS-2), 12,hi(VDP_LETTERS-2),lo(VDP_LETTERS-2)
        db 13,hi(VDP_LETTERS-2),lo(VDP_LETTERS-2), 14,hi(VDP_LETTERS-2),lo(VDP_LETTERS-2)
        db 15,$FF,$FF, 5,0, 7,$80, 6,$40, $FF
by_dots: db 10,hi(VDP_BARS-1),lo(VDP_BARS-1), 6,$80, $FF
        db 6,$C0, $FF
t_title: db "VITRINE TESTS THE EXL 100",10,10,"RAM 2K ",0
t_video: db 10,"VIDEO RAM 64K ",0
t_loops: db 10,"LOOPS A TICK ",0
t_sound: db 10,"TONES",0
t_other: db " DONE",10,"THE OTHER PROCESSOR ",0
t_speech: db 10,"SPEECH ",0
t_keys: db 10,10,"READY",10,"KEYS ",0
t_good: db "GOOD",0
t_fault: db "FAULT",0
        include "../common/font.asm"

        org $FFE8               ; for the Exeldisk's ROM
        br @print
        br @verdict
        org $FFF8
        dwbe none,timer,other,start
