; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 Vitrine contributors
;
; A test ROM for the Poly-88, in place of its monitor (0000-03FF). It writes what it finds on the screen and, as plain
; text, in the board's own RAM from 0D00: how many RAM cards there are and whether the first keeps what is written,
; that the board's RAM answers twice, the cassette's 8251's status, and the mains' interrupt. Then it shows the 64
; block patterns and puts each key that is pressed after "KEYS ". chars.asm stands in for the character generator.
;
;   python tools/testrom/asm.py poly88.asm poly88.bin --size 1024

        cpu 8080

SCREEN  equ $F800               ; 16 lines of 64; bit 7 makes a byte a letter
COLUMNS equ 64
LOG     equ $0D00
AT      equ $0C00               ; where the next letter goes on the screen
LOGAT   equ $0C02
TICKS   equ $0C04
DISKROM equ $0400
STACK   equ $0E00               ; the board's RAM again: its top is 0DFF

        org $0000
        di
        jmp start
        org $0010               ; the disk controller, for the Poly-8813's ROM (disk.asm)
        jmp DISKROM+3
        org $0020               ; the 8251
        jmp irq4
        org $0028               ; the keyboard
        jmp irq5
        org $0030               ; the mains, 60 times a second
        jmp irq6
        org $0038               ; the single step, for the same
        jmp DISKROM+6

start:  lxi sp,STACK
        lda DISKROM             ; a disk system's ROM takes over, as with the real monitor
        inr a
        jnz DISKROM
        lxi h,SCREEN
.clear: mvi m,$A0
        inx h
        mov a,h
        cpi $FC
        jnz .clear
        lxi h,LOG
        shld LOGAT
        xra a
        sta TICKS
        lxi h,SCREEN
        shld AT
        lxi d,t_name
        call print

        lxi h,SCREEN+COLUMNS    ; the cards at 2000, 6000 and A000
        shld AT
        lxi d,t_ram
        call print
        mvi b,0
        lxi h,$2000
        call card
        lxi h,$6000
        call card
        lxi h,$A000
        call card
        mov a,b
        adi '0'
        call put
        lxi h,$2000             ; each cell of the first gets its address's bytes mixed
.fill:  mov a,l
        xra h
        mov m,a
        inx h
        mov a,h
        cpi $60
        jnz .fill
        lxi h,$2000
.check: mov a,l
        xra h
        cmp m
        jnz .bad
        inx h
        mov a,h
        cpi $60
        jnz .check
        lxi d,t_good
        jmp .said
.bad:   lxi d,t_fail
.said:  call print

        lxi h,SCREEN+COLUMNS*2  ; the board's 512 bytes answer at 0C00 and at 0E00
        shld AT
        lxi d,t_board
        call print
        mvi a,$5A
        sta $0C10
        lda $0E10
        lxi d,t_good
        cpi $5A
        jz .twice
        lxi d,t_fail
.twice: call print

        lxi h,SCREEN+COLUMNS*3  ; the 8251: a mode, a command, and its status with nothing to send
        shld AT
        lxi d,t_usart
        call print
        mvi a,$CE
        out 1
        mvi a,$04
        out 1
        in 1
        call hex

        lxi h,SCREEN+COLUMNS*4  ; five of the mains' interrupts
        shld AT
        lxi d,t_tick
        call print
        ei
.wait:  lda TICKS
        cpi 5
        jc .wait
        lxi d,t_good
        call print

        lxi h,SCREEN+COLUMNS*8  ; the 64 patterns of six blocks
        xra a
.block: mov m,a
        inx h
        inr a
        cpi 64
        jnz .block

        lxi h,SCREEN+COLUMNS*6  ; the keys go here as they come
        shld AT
        lxi d,t_keys
        call print
idle:   jmp idle

; Counts a card in B if there is RAM at HL.
card:   mvi a,$A5
        mov m,a
        cmp m
        rnz
        cma
        mov m,a
        cmp m
        rnz
        inr b
        ret

; Writes the text at DE on the screen and in the log.
print:  ldax d
        ora a
        rz
        call put
        inx d
        jmp print

; Writes A as two hexadecimal digits.
hex:    push psw
        rrc
        rrc
        rrc
        rrc
        call digit
        pop psw
digit:  ani $0F
        adi '0'
        cpi '9'+1
        jc put
        adi 7
; Writes the letter in A.
put:    push h
        push psw
        lhld AT
        ori $80
        mov m,a
        inx h
        shld AT
        pop psw
        lhld LOGAT
        mov m,a
        inx h
        shld LOGAT
        pop h
        ret

irq6:   push psw
        lda TICKS
        inr a
        sta TICKS
        out 8
        pop psw
        ei
        ret

irq5:   push psw
        in $F8
        call put
        out 8
        pop psw
        ei
        ret

irq4:   push psw
        in 0
        out 8
        pop psw
        ei
        ret

t_name: db "POLY-88 TEST ROM",0
t_ram:  db "RAM CARDS ",0
t_board: db "BOARD",0
t_usart: db "USART ",0
t_tick: db "TICK",0
t_keys: db "KEYS ",0
t_good: db " GOOD",0
t_fail: db " FAIL",0

        ds $0400-$,$FF
