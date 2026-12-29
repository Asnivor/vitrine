; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
; A program of our own in place of the Visual Memory's ROM: sums, calls and pointers, timer 0 against the processor's
; time, the base timer's interrupts, the work RAM, a page of the flash memory, every key; then it starts the game in
; the flash memory, which comes back to $1F0. Each verdict has six letters, on the display and in the work RAM.
; python tools/testrom/asm.py tests/roms/vmu/vmu.asm tests/roms/vmu/vmu.bin --size 0x1000

        cpu lc86k
        include "registers.asm"

        org 0
        jmpf start
        org $1B                         ; the base timer
        clr1 BTCR, 1
        clr1 BTCR, 3
        inc TICKS
        reti
        org $4B                         ; a key
        clr1 P3INT, 1
        reti

        org $1F0                        ; a game is over
        mov #lo(end), TEXTL
        mov #hi(end), TEXTH
        call print
.done:
        br .done

        org $200
start:
        mov #$80, OCR                   ; the quick clock
        mov #0, PSW
        mov #$08, MCR
        mov #$80, VCCR
        mov #0, ROW
        mov #0, FAULT
        mov #0, SEEN
        mov #0, LOGGED
        call clear

; ---- the processor ----
        mov #$12, ACC                   ; $1234 by $56 is $61D78
        mov #$34, C
        mov #$56, B
        mul
        be #$1D, .past1
        inc FAULT
.past1:
        ld B
        be #$06, .past2
        inc FAULT
.past2:
        ld C
        be #$78, .past3
        inc FAULT
.past3:
        mov #$1D, ACC                   ; $1D78 by 6 is 1257, and 2 left
        div
        ld B
        be #2, .past4
        inc FAULT
.past4:
        ld C
        be #$E9, .past5
        inc FAULT
.past5:
        mov #$7F, ACC
        add #1                          ; sets the overflow
        bp PSW, 2, .past6
        inc FAULT
.past6:
        mov #$20, $01                   ; pointers to the RAM and to the registers
        mov #lo(C), $02
        mov #$5A, @r1
        ld $20
        st @r2
        ld C
        be #$5A, .past7
        inc FAULT
.past7:
        callr twice                     ; the stack
        be #$B4, .past8
        inc FAULT
.past8:
        push ACC
        pop COUNT
        ld COUNT
        be #$B4, .past9
        inc FAULT
.past9:
        mov #lo(cpu_ok), TEXTL
        mov #hi(cpu_ok), TEXTH
        call verdict

; ---- timer 0: 256 cycles, against a loop of two cycles ----
        mov #$FF, T0PRR
        mov #0, T0LR
        mov #0, T0CNT
        mov #$40, T0CNT
        mov #100, COUNT
.first:
        dbnz COUNT, .first
        bn T0CNT, 1, .second
        inc FAULT                       ; too early
.second:
        mov #40, COUNT
.third:
        dbnz COUNT, .third
        bp T0CNT, 1, .fourth
        inc FAULT                       ; too late
.fourth:
        mov #0, T0CNT

; ---- the base timer: 1024 interrupts in a second, 143 cycles each ----
        mov #0, TICKS
        mov #$00, BTCR
        mov #$44, BTCR
        mov #$80, IE
        mov #10, C                      ; ten times 256 loops of two cycles: 35
.fifth:
        mov #0, COUNT
.sixth:
        dbnz COUNT, .sixth
        dbnz C, .fifth
        mov #0, IE
        mov #$41, BTCR
        ld TICKS
        sub #33
        bp PSW, 7, .slow
        sub #6
        bp PSW, 7, .right
.slow:
        inc FAULT
.right:
        mov #lo(timers_ok), TEXTL
        mov #hi(timers_ok), TEXTH
        call verdict

; ---- the upper half of the work RAM ----
        mov #$10, VSEL
        mov #0, VRMAD1
        mov #1, VRMAD2
        mov #0, COUNT
.fill:
        ld COUNT
        xor #$A5
        st VTRBF
        dbnz COUNT, .fill               ; and round to the lower half's first byte
        mov #0, VRMAD1
        mov #1, VRMAD2
.compare:
        ld COUNT
        xor #$A5
        st $20
        ld VTRBF
        be $20, .same
        inc FAULT
        br .wrong
.same:
        dbnz COUNT, .compare
.wrong:
        mov #lo(memory_ok), TEXTL
        mov #hi(memory_ok), TEXTH
        call verdict

; ---- a page of the flash memory, in its first half behind the game ----
        mov #2, FPR
        mov #$55, TRL
        mov #$55, TRH
        mov #$AA, ACC
        stf
        mov #$AA, TRL
        mov #$2A, TRH
        mov #$55, ACC
        stf
        mov #$55, TRL
        mov #$55, TRH
        mov #$A0, ACC
        stf
        mov #0, FPR
        mov #$00, TRL
        mov #$70, TRH
        mov #130, COUNT                 ; two more than fit
.write:
        ld COUNT
        stf
        inc TRL
        dbnz COUNT, .write
        mov #$00, TRL
        ldf
        be #130, .past10
        inc FAULT
.past10:
        mov #$7F, TRL
        ldf
        be #3, .past11
        inc FAULT
.past11:
        mov #$80, TRL
        ldf
        bz .past12
        inc FAULT
.past12:
        mov #lo(flash_ok), TEXTL
        mov #hi(flash_ok), TEXTH
        call verdict

; ---- the keys ----
        mov #lo(keys), TEXTL
        mov #hi(keys), TEXTH
        call print
        mov #$05, P3INT                 ; each one wakes the chip
.look:
        ld P3
        xor #$FF
        or SEEN
        st SEEN
        set1 PCON, 1
        ld SEEN
        bne #$FF, .look
        mov #0, P3INT
        mov #lo(keys_ok), TEXTL
        mov #hi(keys_ok), TEXTH
        call print

        mov #$09, EXT                   ; the game
        jmpf 0

; The accumulator and as much again.
twice:
        add ACC
        ret

; ---- text ----
; The six letters at TEXT, or FAILED if there was a fault.
verdict:
        ld FAULT
        bz print
        mov #lo(failed), TEXTL
        mov #hi(failed), TEXTH
        mov #0, FAULT
print:
        mov #$10, VSEL
        ld LOGGED
        st VRMAD1
        mov #0, VRMAD2
        ld ROW                          ; the first of its places
        ror
        and #1
        st XBNK
        ld ROW
        and #1
        rol
        rol
        rol
        rol
        rol
        rol
        or #$80
        st $02
        ld ROW
        inc ACC
        and #3
        st ROW
        mov #6, LEFT
.letter:
        ld TEXTL
        st TRL
        ld TEXTH
        st TRH
        mov #0, ACC
        ldc
        st VTRBF
        inc LOGGED
        inc TEXTL                       ; no text goes over the end of a page
        sub #32
        st C
        mov #0, ACC
        mov #8, B
        mul
        st FONTH
        ld C
        add #lo(font)
        st TRL
        ld FONTH
        addc #hi(font)
        st TRH
        ld $02
        push ACC
        mov #0, LINE
.line:
        ld LINE
        ldc
        st @r2
        ld $02                          ; six places on, or ten to pass the four that show nothing
        add #6
        bn LINE, 0, .even
        add #4
.even:
        st $02
        inc LINE
        ld LINE
        bne #8, .line
        pop ACC
        inc ACC
        st $02
        dbnz LEFT, .letter
        mov #' ', VTRBF
        inc LOGGED
        ret

clear:
        mov #1, XBNK
        call .bank
        mov #0, XBNK
.bank:
        mov #$80, $02
.next:
        mov #0, @r2
        inc $02
        ld $02
        bnz .next
        ret

        align 256
cpu_ok:         db "CPU OK"
timers_ok:      db "TIM OK"
memory_ok:      db "MEM OK"
flash_ok:       db "ROM OK"
failed:         db "FAILED"
keys:           db "KEYS?_"
keys_ok:        db "KEY OK"
end:            db "END OK"
        align 256
        include "../common/font.asm"
